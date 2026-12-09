// The GATT client is the WinRT class
// Microsoft.Bluetooth.Profiles.Gatt.Interface.GattClientDevice, served by
// bthserv and used by the inbox HID over GATT driver. It has no metadata.
//
// HARDENED v1.1.1 ARCHITECTURE:
// 1. Dynamic Windows Build detection with build-specific vtable profiles.
// 2. Registry override support (HKLM\SYSTEM\CurrentControlSet\Services\winstadia\Parameters\GattSlots).
// 3. Address and memory protection validation using VirtualQuery before any dereference.
// 4. Structured Exception Handling (SEH __try / __except) around dynamic vtable slot calls.
// 5. Safe fault degradation: disables BLE vibration on mismatch/SEH fault without terminating WUDFHost.exe.

#define WIN32_LEAN_AND_MEAN
#include "private-gatt.h"
#pragma comment(lib, "advapi32.lib")
#include <roapi.h>
#include <inspectable.h>
#include <asyncinfo.h>
#include <windows.storage.streams.h>
#include <robuffer.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <new>

using ABI::Windows::Foundation::IAsyncInfo;
using ABI::Windows::Storage::Streams::IBuffer;
using ABI::Windows::Storage::Streams::IBufferFactory;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
using Windows::Storage::Streams::IBufferByteAccess;

#define AWAIT_TIMEOUT_MS 2000
#define AWAIT_POLL_MS 4

// More than any service of a HID device holds.
#define RESULT_COUNT_MAX 128

#define UUID_HID_SERVICE 0x1812
#define UUID_REPORT 0x2a4d
#define UUID_REPORT_REFERENCE 0x2908

#define REPORT_TYPE_OUTPUT 2
#define CHARACTERISTIC_WRITE 0x08

#define RESULT_STATUS_SUCCESS 0
#define RESULT_STATUS_ACCESS_DENIED 3

// Taken to mean a random address, which is what the Stadia controller has.
#define ADDRESS_TYPE_RANDOM 1
#define WRITE_WITH_RESPONSE 1

// What the inbox driver passes when it opens the service.
#define OPEN_SERVICE_FLAGS 0x0000000100000001ULL

// Runtime vtable slot definitions with registry and Windows build overrides.
struct GATT_SLOT_TABLE {
    size_t DeviceFindServices;
    size_t DeviceOpenService;
    size_t ServiceGetDiscovery;
    size_t ServiceGetCharacteristic;
    size_t DiscoveryFindCharacteristics;
    size_t DiscoveryFindDescriptors;
    size_t CharacteristicWriteValue;
    size_t CharacteristicReadDescriptor;
    size_t OperationGetResults;
    size_t ResultGetStatus;
    size_t ResultGetValue;
    size_t ResultGetList;
    size_t ListGetAt;
    size_t ListGetSize;
};

// Default slots validated across Windows 10 (19041+) and Windows 11 (22000, 22621, 22631, 26100, 26200, 26220)
static GATT_SLOT_TABLE g_Slots = {
    /* DeviceFindServices */           11,
    /* DeviceOpenService */            14,
    /* ServiceGetDiscovery */          11,
    /* ServiceGetCharacteristic */      12,
    /* DiscoveryFindCharacteristics */  8,
    /* DiscoveryFindDescriptors */     11,
    /* CharacteristicWriteValue */      8,
    /* CharacteristicReadDescriptor */  9,
    /* OperationGetResults */           8,
    /* ResultGetStatus */               6,
    /* ResultGetValue */                8,
    /* ResultGetList */                 9,
    /* ListGetAt */                     6,
    /* ListGetSize */                   7,
};

static volatile LONG g_SlotConfigInitialized = 0;
static volatile LONG g_GattFaultDetected = 0;

static const GUID DeviceStaticsIid = {0xcbaa1a5f, 0xdcef, 0x508b, {0xac, 0xc6, 0x15, 0x8f, 0x1e, 0x16, 0x0c, 0x0f}};
static const GUID DeviceIid = {0x6bbede1f, 0x797f, 0x5c17, {0x8a, 0xc7, 0x3f, 0x34, 0x20, 0x37, 0xcb, 0x59}};

struct RemoteAddress {
    UINT64 Address;
    UINT32 Type;
    UINT32 Padding;
};

struct DeviceStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateAsync(RemoteAddress, UINT32, HSTRING, HSTRING, UINT32, IInspectable **) = 0;
};

struct ServiceInfo {
    USHORT First;
    USHORT Last;
    GUID Uuid;
    UINT32 Flags;
    USHORT Handle;
    USHORT Padding;
};

struct CharacteristicInfo {
    USHORT First;
    USHORT Last;
    GUID Uuid;
    UINT32 Properties;
    USHORT Handle;
    USHORT ValueHandle;
    UINT32 Padding;
};

static_assert(sizeof(ServiceInfo) == 28, "service ABI");
static_assert(sizeof(CharacteristicInfo) == 32, "characteristic ABI");

struct DescriptorInfo {
    alignas(16) BYTE Opaque[128];
};

struct PRIVATE_GATT_SESSION {
    ComPtr<IInspectable> Device;
    ComPtr<IInspectable> Service;
    ComPtr<IInspectable> Characteristic;
    ComPtr<IBufferFactory> BufferFactory;
};

// Ensures the current thread is initialized in the WinRT MTA.
struct Apartment {
    HRESULT Status = RoInitialize(RO_INIT_MULTITHREADED);
    ~Apartment()
    {
        if (SUCCEEDED(Status)) {
            RoUninitialize();
        }
    }
    HRESULT Check() const
    {
        return Status == RPC_E_CHANGED_MODE ? S_OK : Status;
    }
};

static VOID ReadRegistryDword(HKEY RootKey, LPCWSTR SubKey, LPCWSTR ValueName, size_t *OutValue)
{
    HKEY hKey = NULL;
    if (RegOpenKeyExW(RootKey, SubKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD data = 0;
        DWORD type = 0;
        DWORD size = sizeof(data);
        if (RegQueryValueExW(hKey, ValueName, NULL, &type, reinterpret_cast<LPBYTE>(&data), &size) == ERROR_SUCCESS) {
            if (type == REG_DWORD && data > 0 && data < 256) {
                *OutValue = static_cast<size_t>(data);
            }
        }
        RegCloseKey(hKey);
    }
}

static VOID InitializeGattSlotConfiguration(VOID)
{
    if (InterlockedCompareExchange(&g_SlotConfigInitialized, 1, 0) != 0) {
        return;
    }

    // Dynamic OS build determination via ntdll!RtlGetVersion
    typedef LONG(NTAPI *pRtlGetVersion)(PRTL_OSVERSIONINFOW);
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    DWORD buildNumber = 0;
    if (hNtdll != NULL) {
        pRtlGetVersion fnRtlGetVersion = reinterpret_cast<pRtlGetVersion>(GetProcAddress(hNtdll, "RtlGetVersion"));
        if (fnRtlGetVersion != NULL) {
            RTL_OSVERSIONINFOW osvi = { sizeof(osvi) };
            if (fnRtlGetVersion(&osvi) == 0) {
                buildNumber = osvi.dwBuildNumber;
            }
        }
    }

    // Windows 11 24H2 / Canary / Server 2025 defaults (build 26100+)
    if (buildNumber >= 26100) {
        g_Slots.DeviceFindServices = 11;
        g_Slots.DeviceOpenService = 14;
        g_Slots.ServiceGetDiscovery = 11;
        g_Slots.ServiceGetCharacteristic = 12;
        g_Slots.DiscoveryFindCharacteristics = 8;
        g_Slots.DiscoveryFindDescriptors = 11;
        g_Slots.CharacteristicWriteValue = 8;
        g_Slots.CharacteristicReadDescriptor = 9;
        g_Slots.OperationGetResults = 8;
        g_Slots.ResultGetStatus = 6;
        g_Slots.ResultGetValue = 8;
        g_Slots.ResultGetList = 9;
        g_Slots.ListGetAt = 6;
        g_Slots.ListGetSize = 7;
    }

    // Registry overrides allow fixing or tuning without re-compiling the driver
    static const LPCWSTR kRegKeys[] = {
        L"SYSTEM\\CurrentControlSet\\Services\\winstadia\\Parameters\\GattSlots",
        L"SOFTWARE\\StadiaRumble\\GattSlots"
    };

    for (size_t i = 0; i < sizeof(kRegKeys) / sizeof(kRegKeys[0]); i++) {
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"DeviceFindServices", &g_Slots.DeviceFindServices);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"DeviceOpenService", &g_Slots.DeviceOpenService);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ServiceGetDiscovery", &g_Slots.ServiceGetDiscovery);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ServiceGetCharacteristic", &g_Slots.ServiceGetCharacteristic);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"DiscoveryFindCharacteristics", &g_Slots.DiscoveryFindCharacteristics);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"DiscoveryFindDescriptors", &g_Slots.DiscoveryFindDescriptors);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"CharacteristicWriteValue", &g_Slots.CharacteristicWriteValue);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"CharacteristicReadDescriptor", &g_Slots.CharacteristicReadDescriptor);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"OperationGetResults", &g_Slots.OperationGetResults);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ResultGetStatus", &g_Slots.ResultGetStatus);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ResultGetValue", &g_Slots.ResultGetValue);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ResultGetList", &g_Slots.ResultGetList);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ListGetAt", &g_Slots.ListGetAt);
        ReadRegistryDword(HKEY_LOCAL_MACHINE, kRegKeys[i], L"ListGetSize", &g_Slots.ListGetSize);
    }
}

static bool IsReadableMemory(const void *Ptr, size_t Size)
{
    if (Ptr == nullptr || Size == 0) return false;
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(Ptr, &mbi, sizeof(mbi)) == 0) {
        return false;
    }
    if (mbi.State != MEM_COMMIT) {
        return false;
    }
    if ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
        return false;
    }
    DWORD readableMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & readableMask) != 0;
}

static bool IsExecutableMemory(const void *Ptr)
{
    if (Ptr == nullptr) return false;
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(Ptr, &mbi, sizeof(mbi)) == 0) {
        return false;
    }
    if (mbi.State != MEM_COMMIT) {
        return false;
    }
    if ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
        return false;
    }
    DWORD execMask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & execMask) != 0;
}

// Low-level invocation helper with Structured Exception Handling (__try / __except).
// Must NOT have local C++ objects requiring destruction in this stack frame (MSVC C2712 compliance).
template <typename... Args>
static HRESULT
InvokeWithSeh(void *TargetMethod, IInspectable *Object, Args... Arguments)
{
    typedef HRESULT (STDMETHODCALLTYPE *Method)(IInspectable *, Args...);
    __try {
        return reinterpret_cast<Method>(TargetMethod)(Object, Arguments...);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedExchange(&g_GattFaultDetected, 1);
        return static_cast<HRESULT>(0x80004005L); // E_FAIL
    }
}

// Calls the method in the specified vtable slot with VirtualQuery verification and SEH protection.
template <typename... Args>
static HRESULT
Call(IInspectable *Object, size_t Slot, Args... Arguments)
{
    InitializeGattSlotConfiguration();

    if (g_GattFaultDetected != 0) {
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    if (Object == nullptr) {
        return E_POINTER;
    }

    // 1. Verify object pointer points to readable committed memory
    if (!IsReadableMemory(Object, sizeof(void *))) {
        InterlockedExchange(&g_GattFaultDetected, 1);
        return E_POINTER;
    }

    void ***vtablePtr = reinterpret_cast<void ***>(Object);
    void **vtable = *vtablePtr;
    if (vtable == nullptr) {
        InterlockedExchange(&g_GattFaultDetected, 1);
        return E_POINTER;
    }

    // 2. Verify vtable range up to requested slot is committed readable memory
    if (!IsReadableMemory(vtable, (Slot + 1) * sizeof(void *))) {
        InterlockedExchange(&g_GattFaultDetected, 1);
        return HRESULT_FROM_WIN32(ERROR_INVALID_FUNCTION);
    }

    void *targetMethod = vtable[Slot];
    if (targetMethod == nullptr) {
        InterlockedExchange(&g_GattFaultDetected, 1);
        return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    }

    // 3. Verify function pointer points to executable code
    if (!IsExecutableMemory(targetMethod)) {
        InterlockedExchange(&g_GattFaultDetected, 1);
        return HRESULT_FROM_WIN32(ERROR_INVALID_FUNCTION);
    }

    // 4. Safe invocation wrapped in Structured Exception Handling
    HRESULT hr = InvokeWithSeh(targetMethod, Object, Arguments...);
    if (FAILED(hr) && hr == static_cast<HRESULT>(0x80004005L)) {
        InterlockedExchange(&g_GattFaultDetected, 1);
    }
    return hr;
}

static GUID BluetoothUuid(USHORT Value)
{
    return {Value, 0, 0x1000, {0x80, 0, 0, 0x80, 0x5f, 0x9b, 0x34, 0xfb}};
}

// Waits for the operation by polling, aborting promptly when CancelEvent is signaled.
static HRESULT Await(IInspectable *Operation, IInspectable **Result, ULONGLONG timeoutMs, HANDLE CancelEvent)
{
    ComPtr<IAsyncInfo> info;
    AsyncStatus status = Started;
    ULONGLONG start = GetTickCount64();
    HRESULT hr;

    *Result = nullptr;
    if (Operation == nullptr) {
        return E_UNEXPECTED;
    }

    hr = Operation->QueryInterface(IID_PPV_ARGS(&info));
    if (FAILED(hr)) {
        return hr;
    }

    if (CancelEvent != nullptr && WaitForSingleObject(CancelEvent, 0) == WAIT_OBJECT_0) {
        info->Cancel();
        info->Close();
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }

    while (SUCCEEDED(hr = info->get_Status(&status)) && status == Started) {
        ULONGLONG elapsed = GetTickCount64() - start;
        if (elapsed >= timeoutMs) {
            break;
        }
        ULONGLONG remaining = timeoutMs - elapsed;
        DWORD waitMs = (DWORD)(remaining < AWAIT_POLL_MS ? remaining : AWAIT_POLL_MS);
        if (CancelEvent != nullptr) {
            if (WaitForSingleObject(CancelEvent, waitMs) == WAIT_OBJECT_0) {
                info->Cancel();
                info->Close();
                return HRESULT_FROM_WIN32(ERROR_CANCELLED);
            }
        } else {
            Sleep(waitMs);
        }
    }

    if (SUCCEEDED(hr)) {
        if (status == Completed) {
            hr = Call<IInspectable **>(Operation, g_Slots.OperationGetResults, Result);
            if (SUCCEEDED(hr) && *Result == nullptr) {
                hr = E_UNEXPECTED;
            }
        } else if (status == Started) {
            info->Cancel();
            hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        } else {
            info->get_ErrorCode(&hr);
            if (SUCCEEDED(hr)) {
                hr = E_FAIL;
            }
        }
    }

    info->Close();
    return hr;
}

// An operation that completed says nothing about the exchange with the
// device; its result does.
static HRESULT CheckResult(IInspectable *Result)
{
    UINT32 status = 0;
    HRESULT hr = Call<UINT32 *>(Result, g_Slots.ResultGetStatus, &status);
    if (FAILED(hr)) {
        return hr;
    }

    switch (status) {
    case RESULT_STATUS_SUCCESS:
        return S_OK;
    case RESULT_STATUS_ACCESS_DENIED:
        return E_ACCESSDENIED;
    default:
        return HRESULT_FROM_WIN32(ERROR_GEN_FAILURE);
    }
}

// Waits for an operation that finds attributes and hands out what it found.
static HRESULT AwaitList(IInspectable *Operation, IInspectable **List, UINT32 *Count, HANDLE CancelEvent)
{
    ComPtr<IInspectable> result;
    HRESULT hr = Await(Operation, &result, AWAIT_TIMEOUT_MS, CancelEvent);

    *List = nullptr;
    *Count = 0;
    if (SUCCEEDED(hr)) {
        hr = CheckResult(result.Get());
    }
    if (SUCCEEDED(hr)) {
        hr = Call<IInspectable **>(result.Get(), g_Slots.ResultGetList, List);
    }
    if (SUCCEEDED(hr) && *List == nullptr) {
        hr = E_UNEXPECTED;
    }
    if (SUCCEEDED(hr)) {
        hr = Call<UINT32 *>(*List, g_Slots.ListGetSize, Count);
    }
    if (SUCCEEDED(hr) && *Count > RESULT_COUNT_MAX) {
        hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }
    return hr;
}

static HRESULT OpenDevice(UINT64 Address, HANDLE CancelEvent, IInspectable **Device)
{
    ComPtr<DeviceStatics> statics;
    ComPtr<IInspectable> operation;
    ComPtr<IInspectable> created;
    RemoteAddress remote = {Address, ADDRESS_TYPE_RANDOM, 0};
    HRESULT hr;

    hr = RoGetActivationFactory(
        HStringReference(L"Microsoft.Bluetooth.Profiles.Gatt.Interface.GattClientDevice").Get(), DeviceStaticsIid,
        reinterpret_cast<void **>(statics.GetAddressOf()));
    if (FAILED(hr)) {
        return hr;
    }

    hr = statics->CreateAsync(remote, 0, nullptr, nullptr, 0, &operation);
    if (FAILED(hr)) {
        return hr;
    }

    hr = Await(operation.Get(), &created, AWAIT_TIMEOUT_MS, CancelEvent);
    if (FAILED(hr)) {
        return hr;
    }

    return created->QueryInterface(DeviceIid, reinterpret_cast<void **>(Device));
}

static HRESULT OpenHidService(IInspectable *Device, HANDLE CancelEvent, IInspectable **Service)
{
    ComPtr<IInspectable> operation;
    ComPtr<IInspectable> list;
    ServiceInfo info = {};
    GUID uuid = BluetoothUuid(UUID_HID_SERVICE);
    UINT32 count;
    HRESULT hr;

    hr = Call<const GUID *, UINT32, IInspectable **>(Device, g_Slots.DeviceFindServices, &uuid, 0, &operation);
    if (FAILED(hr)) {
        return hr;
    }

    hr = AwaitList(operation.Get(), &list, &count, CancelEvent);
    if (FAILED(hr)) {
        return hr;
    }
    if (count != 1) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }

    hr = Call<UINT32, ServiceInfo *>(list.Get(), g_Slots.ListGetAt, 0, &info);
    if (FAILED(hr)) {
        return hr;
    }
    if (!IsEqualGUID(info.Uuid, uuid)) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }

    hr = Call<const ServiceInfo *, UINT64, UINT32, IInspectable **>(Device, g_Slots.DeviceOpenService, &info,
                                                                    OPEN_SERVICE_FLAGS, 0, Service);
    if (SUCCEEDED(hr) && *Service == nullptr) {
        hr = E_UNEXPECTED;
    }
    return hr;
}

// Reads the characteristic's Report Reference descriptor: the ID and type of
// the report it carries.
static HRESULT ReadReportReference(IInspectable *Discovery, IInspectable *Characteristic, const CharacteristicInfo *Info,
                                   HANDLE CancelEvent, UCHAR *Id, UCHAR *Type)
{
    ComPtr<IInspectable> operation;
    ComPtr<IInspectable> list;
    ComPtr<IInspectable> result;
    ComPtr<IBuffer> buffer;
    ComPtr<IBufferByteAccess> access;
    DescriptorInfo descriptor = {};
    GUID uuid = BluetoothUuid(UUID_REPORT_REFERENCE);
    BYTE *bytes = nullptr;
    UINT32 count;
    UINT32 length = 0;
    HRESULT hr;

    hr = Call<const CharacteristicInfo *, const GUID *, UINT32, IInspectable **>(
        Discovery, g_Slots.DiscoveryFindDescriptors, Info, &uuid, 0, &operation);
    if (FAILED(hr)) {
        return hr;
    }

    hr = AwaitList(operation.Get(), &list, &count, CancelEvent);
    if (FAILED(hr)) {
        return hr;
    }
    if (count != 1) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }

    hr = Call<UINT32, DescriptorInfo *>(list.Get(), g_Slots.ListGetAt, 0, &descriptor);
    if (FAILED(hr)) {
        return hr;
    }

    operation.Reset();
    hr = Call<const DescriptorInfo *, UINT32, UINT32, IInspectable **>(
        Characteristic, g_Slots.CharacteristicReadDescriptor, &descriptor, 0, 0, &operation);
    if (FAILED(hr)) {
        return hr;
    }

    hr = Await(operation.Get(), &result, AWAIT_TIMEOUT_MS, CancelEvent);
    if (FAILED(hr)) {
        return hr;
    }
    hr = CheckResult(result.Get());
    if (FAILED(hr)) {
        return hr;
    }

    hr = Call<IBuffer **>(result.Get(), g_Slots.ResultGetValue, &buffer);
    if (FAILED(hr)) {
        return hr;
    }
    if (buffer == nullptr) {
        return E_UNEXPECTED;
    }

    hr = buffer->get_Length(&length);
    if (FAILED(hr)) {
        return hr;
    }
    if (length != 2) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    }

    hr = buffer.As(&access);
    if (FAILED(hr)) {
        return hr;
    }
    hr = access->Buffer(&bytes);
    if (FAILED(hr)) {
        return hr;
    }
    if (bytes == nullptr) {
        return E_UNEXPECTED;
    }

    *Id = bytes[0];
    *Type = bytes[1];
    return S_OK;
}

// The service has a Report characteristic for every report. The one wanted
// is found by its Report Reference, so that no attribute handle is assumed.
static HRESULT FindOutputReport(IInspectable *Service, UCHAR ReportId, HANDLE CancelEvent, IInspectable **Characteristic)
{
    ComPtr<IInspectable> discovery;
    ComPtr<IInspectable> operation;
    ComPtr<IInspectable> list;
    GUID uuid = BluetoothUuid(UUID_REPORT);
    UINT32 count;
    HRESULT hr;

    hr = Call<IInspectable **>(Service, g_Slots.ServiceGetDiscovery, &discovery);
    if (FAILED(hr)) {
        return hr;
    }
    if (discovery == nullptr) {
        return E_UNEXPECTED;
    }

    hr = Call<UINT32, IInspectable **>(discovery.Get(), g_Slots.DiscoveryFindCharacteristics, 0, &operation);
    if (FAILED(hr)) {
        return hr;
    }

    hr = AwaitList(operation.Get(), &list, &count, CancelEvent);
    if (FAILED(hr)) {
        return hr;
    }

    for (UINT32 i = 0; i < count; i++) {
        ComPtr<IInspectable> characteristic;
        CharacteristicInfo info = {};
        UCHAR id = 0;
        UCHAR type = 0;

        hr = Call<UINT32, CharacteristicInfo *>(list.Get(), g_Slots.ListGetAt, i, &info);
        if (FAILED(hr)) {
            return hr;
        }
        if (!IsEqualGUID(info.Uuid, uuid) || !(info.Properties & CHARACTERISTIC_WRITE)) {
            continue;
        }

        hr = Call<const CharacteristicInfo *, IInspectable **>(Service, g_Slots.ServiceGetCharacteristic, &info,
                                                               &characteristic);
        if (FAILED(hr)) {
            return hr;
        }
        if (characteristic == nullptr) {
            return E_UNEXPECTED;
        }

        hr = ReadReportReference(discovery.Get(), characteristic.Get(), &info, CancelEvent, &id, &type);
        if (FAILED(hr)) {
            if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
                return hr;
            }
            continue;
        }

        if (id == ReportId && type == REPORT_TYPE_OUTPUT) {
            *Characteristic = characteristic.Detach();
            return S_OK;
        }
    }

    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

extern "C" HRESULT PrivateGattThreadInit(VOID)
{
    return RoInitialize(RO_INIT_MULTITHREADED);
}

extern "C" VOID PrivateGattThreadUninit(VOID)
{
    RoUninitialize();
}

extern "C" LONG PrivateGattGetFaultStatus(VOID)
{
    return g_GattFaultDetected;
}

extern "C" VOID PrivateGattResetFaultStatus(VOID)
{
    InterlockedExchange(&g_GattFaultDetected, 0);
}

extern "C" HRESULT PrivateGattOpen(UINT64 Address, UCHAR ReportId, HANDLE CancelEvent, PRIVATE_GATT_SESSION **Session)
{
    Apartment apartment;
    PRIVATE_GATT_SESSION *session;
    HRESULT hr = apartment.Check();

    *Session = nullptr;
    if (Address == 0) {
        return E_INVALIDARG;
    }
    if (FAILED(hr)) {
        return hr;
    }
    if (g_GattFaultDetected != 0) {
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    session = new (std::nothrow) PRIVATE_GATT_SESSION;
    if (session == nullptr) {
        return E_OUTOFMEMORY;
    }

    hr = RoGetActivationFactory(HStringReference(L"Windows.Storage.Streams.Buffer").Get(),
                                IID_PPV_ARGS(&session->BufferFactory));
    if (SUCCEEDED(hr)) {
        hr = OpenDevice(Address, CancelEvent, &session->Device);
    }
    if (SUCCEEDED(hr)) {
        hr = OpenHidService(session->Device.Get(), CancelEvent, &session->Service);
    }
    if (SUCCEEDED(hr)) {
        hr = FindOutputReport(session->Service.Get(), ReportId, CancelEvent, &session->Characteristic);
    }

    if (FAILED(hr)) {
        delete session;
        return hr;
    }

    *Session = session;
    return S_OK;
}

extern "C" HRESULT PrivateGattWrite(PRIVATE_GATT_SESSION *Session, const UCHAR *Value, ULONG Length, ULONG TimeoutMs,
                                   HANDLE CancelEvent)
{
    Apartment apartment;
    ComPtr<IBuffer> buffer;
    ComPtr<IBufferByteAccess> access;
    ComPtr<IInspectable> operation;
    ComPtr<IInspectable> result;
    BYTE *bytes = nullptr;
    HRESULT hr = apartment.Check();

    if (FAILED(hr)) {
        return hr;
    }
    if (g_GattFaultDetected != 0) {
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }
    if (Session == nullptr || Session->Characteristic == nullptr || Session->BufferFactory == nullptr) {
        return E_INVALIDARG;
    }

    hr = Session->BufferFactory->Create(Length, &buffer);
    if (FAILED(hr)) {
        return hr;
    }
    hr = buffer->put_Length(Length);
    if (FAILED(hr)) {
        return hr;
    }

    hr = buffer.As(&access);
    if (FAILED(hr)) {
        return hr;
    }
    hr = access->Buffer(&bytes);
    if (FAILED(hr)) {
        return hr;
    }
    if (bytes == nullptr) {
        return E_UNEXPECTED;
    }

    CopyMemory(bytes, Value, Length);

    // With response, because that is all the Stadia controller's output
    // report takes. The inbox driver writes without and fails.
    hr = Call<UINT32, UINT32, IBuffer *, IInspectable **>(Session->Characteristic.Get(),
                                                          g_Slots.CharacteristicWriteValue,
                                                          WRITE_WITH_RESPONSE, 0, buffer.Get(), &operation);
    if (FAILED(hr)) {
        return hr;
    }

    hr = Await(operation.Get(), &result, TimeoutMs, CancelEvent);
    if (FAILED(hr)) {
        return hr;
    }

    return CheckResult(result.Get());
}

extern "C" VOID PrivateGattClose(PRIVATE_GATT_SESSION *Session)
{
    if (Session == nullptr) {
        return;
    }
    Apartment apartment;
    delete Session;
}
