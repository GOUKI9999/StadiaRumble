using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

namespace StadiaRumble
{
    internal static class Program
    {
        [DllImport("user32.dll")]
        private static extern bool SetProcessDPIAware();

        private const string MutexName = "Local\\StadiaRumbleStudioSingleton";
        private const string WakeEventName = "Local\\StadiaRumbleStudioWake";

        [STAThread]
        private static void Main(string[] args)
        {
            // Clean up any legacy --tray startup entry now that macros run inside winstadia.dll
            try
            {
                using (RegistryKey runKey = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run", true))
                {
                    if (runKey != null && runKey.GetValue("StadiaRumble") != null)
                    {
                        runKey.DeleteValue("StadiaRumble", false);
                    }
                }
            }
            catch { }

            bool forceClassic = false;
            int requestedSlot = -1;
            bool resetSlotToAuto = false;
            bool chooseBrowser = false;
            string requestedBrowser = null;

            if (args != null)
            {
                for (int i = 0; i < args.Length; i++)
                {
                    string raw = (args[i] ?? "").Trim();
                    string a = raw.ToLowerInvariant();
                    if (a == "--classic" || a == "/classic" || a == "-classic" || a == "--winforms")
                    {
                        forceClassic = true;
                    }
                    else if (a == "--choose-browser" || a == "--select-browser" || a == "/choose-browser")
                    {
                        chooseBrowser = true;
                    }
                    else if (a == "--slot" || a == "/slot" || a == "-slot")
                    {
                        if (i + 1 < args.Length)
                        {
                            ParseSlotArg(args[++i], ref requestedSlot, ref resetSlotToAuto);
                        }
                    }
                    else if (a.StartsWith("--slot=") || a.StartsWith("/slot:") || a.StartsWith("-slot="))
                    {
                        int sep = raw.IndexOf('=');
                        if (sep < 0) sep = raw.IndexOf(':');
                        if (sep >= 0 && sep + 1 < raw.Length)
                        {
                            ParseSlotArg(raw.Substring(sep + 1), ref requestedSlot, ref resetSlotToAuto);
                        }
                    }
                    else if (a == "--browser" || a == "/browser" || a == "-browser")
                    {
                        if (i + 1 < args.Length)
                        {
                            requestedBrowser = (args[++i] ?? "").Trim().Trim('"');
                        }
                    }
                    else if (a.StartsWith("--browser=") || a.StartsWith("/browser:") || a.StartsWith("-browser="))
                    {
                        int sep = raw.IndexOf('=');
                        if (sep < 0) sep = raw.IndexOf(':');
                        if (sep >= 0 && sep + 1 < raw.Length)
                        {
                            requestedBrowser = raw.Substring(sep + 1).Trim().Trim('"');
                        }
                    }
                }
            }

            if (resetSlotToAuto)
            {
                Native.SavePreferredSlot(-1);
            }
            else if (requestedSlot >= 0)
            {
                Native.SavePreferredSlot(requestedSlot);
            }

            if (!string.IsNullOrEmpty(requestedBrowser))
            {
                LocalWebStudioHost.SavePreferredBrowser(requestedBrowser);
            }

            bool createdNew = false;
            using (Mutex mutex = new Mutex(true, MutexName, out createdNew))
            {
                if (!createdNew)
                {
                    try
                    {
                        using (EventWaitHandle wake = EventWaitHandle.OpenExisting(WakeEventName))
                        {
                            wake.Set();
                        }
                    }
                    catch { }
                    return;
                }

                using (EventWaitHandle wakeEvent = new EventWaitHandle(false, EventResetMode.AutoReset, WakeEventName))
                {
                    try { SetProcessDPIAware(); } catch { }
                    I18n.LoadFromRegistry();

                    if (!forceClassic && chooseBrowser)
                    {
                        Application.EnableVisualStyles();
                        Application.SetCompatibleTextRenderingDefault(false);
                        string chosen = LocalWebStudioHost.ShowBrowserPickerDialog();
                        if (chosen == null)
                        {
                            return;
                        }
                        requestedBrowser = chosen;
                    }

                    if (!forceClassic && LocalWebStudioHost.TryRun(wakeEvent, requestedBrowser))
                    {
                        return;
                    }

                    Application.EnableVisualStyles();
                    Application.SetCompatibleTextRenderingDefault(false);
                    Application.Run(new MainForm(wakeEvent, requestedSlot));
                }
            }
        }

        private static void ParseSlotArg(string value, ref int requestedSlot, ref bool resetSlotToAuto)
        {
            string v = (value ?? "").Trim().ToLowerInvariant();
            if (v == "auto" || v == "0")
            {
                requestedSlot = -1;
                resetSlotToAuto = true;
                return;
            }
            int num;
            if (int.TryParse(v, NumberStyles.Integer, CultureInfo.InvariantCulture, out num) && num >= 1 && num <= 4)
            {
                requestedSlot = num - 1;
                resetSlotToAuto = false;
            }
        }
    }

    internal static class Native
    {
        public const uint ErrorSuccess = 0;
        public const ushort XboxVid = 0x045E;
        public const ushort XboxPid = 0x02FD;
        public const string StadiaSerial = "StadiaRumble";

        public const byte StatusReportId = 0xE1;
        public const int StatusReportLen = 64;
        public const byte SettingsReportId = 0xE2;
        public const int SettingsReportLen = 16;
        public const byte MacroSettingsReportId = 0xE3;
        public const int MacroSettingsReportLen = 16;

        public const uint GenericRead = 0x80000000;
        public const uint GenericWrite = 0x40000000;

        public const ushort BtnDpadUp = 0x0001;
        public const ushort BtnDpadDown = 0x0002;
        public const ushort BtnDpadLeft = 0x0004;
        public const ushort BtnDpadRight = 0x0008;
        public const ushort BtnStart = 0x0010;
        public const ushort BtnBack = 0x0020;
        public const ushort BtnLeftThumb = 0x0040;
        public const ushort BtnRightThumb = 0x0080;
        public const ushort BtnLeftShoulder = 0x0100;
        public const ushort BtnRightShoulder = 0x0200;
        public const ushort BtnGuide = 0x0400;
        public const ushort BtnA = 0x1000;
        public const ushort BtnB = 0x2000;
        public const ushort BtnX = 0x4000;
        public const ushort BtnY = 0x8000;

        [StructLayout(LayoutKind.Sequential)]
        public struct XInputGamepad
        {
            public ushort Buttons;
            public byte LeftTrigger;
            public byte RightTrigger;
            public short LeftThumbX;
            public short LeftThumbY;
            public short RightThumbX;
            public short RightThumbY;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct XInputState
        {
            public uint PacketNumber;
            public XInputGamepad Gamepad;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct XInputVibration
        {
            public ushort LeftMotorSpeed;
            public ushort RightMotorSpeed;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct HidAttributes
        {
            public int Size;
            public ushort VendorId;
            public ushort ProductId;
            public ushort Version;
        }

        [DllImport("xinput1_4.dll", EntryPoint = "#100")]
        private static extern uint XInputGetStateExNative(uint userIndex, out XInputState state);

        [DllImport("xinput1_4.dll", EntryPoint = "XInputGetState")]
        private static extern uint XInputGetStateStdNative(uint userIndex, out XInputState state);

        [DllImport("xinput1_4.dll", EntryPoint = "XInputSetState")]
        public static extern uint XInputSetState(uint userIndex, ref XInputVibration vibration);

        [StructLayout(LayoutKind.Sequential)]
        public struct XInputCapabilities
        {
            public byte Type;
            public byte SubType;
            public ushort Flags;
            public XInputGamepad Gamepad;
            public XInputVibration Vibration;
        }

        [DllImport("xinput1_4.dll", EntryPoint = "XInputGetCapabilities")]
        public static extern uint XInputGetCapabilities(uint userIndex, uint flags, out XInputCapabilities capabilities);

        private const string PrefRegSubKey = @"Software\StadiaRumble";
        private const string PrefSlotValueName = "PreferredSlot";

        public static int LoadPreferredSlot()
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.OpenSubKey(PrefRegSubKey, false))
                {
                    if (key != null)
                    {
                        object val = key.GetValue(PrefSlotValueName);
                        if (val != null)
                        {
                            int slot = Convert.ToInt32(val, CultureInfo.InvariantCulture);
                            if (slot >= 0 && slot <= 3) return slot;
                        }
                    }
                }
            }
            catch { }
            return -1;
        }

        public static void SavePreferredSlot(int slot)
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.CreateSubKey(PrefRegSubKey))
                {
                    if (key == null) return;
                    if (slot >= 0 && slot <= 3)
                    {
                        key.SetValue(PrefSlotValueName, slot, RegistryValueKind.DWord);
                    }
                    else if (key.GetValue(PrefSlotValueName) != null)
                    {
                        key.DeleteValue(PrefSlotValueName, false);
                    }
                }
            }
            catch { }
        }

        public static int ResolveInitialSlot(int cliOverrideSlot)
        {
            if (cliOverrideSlot >= 0 && cliOverrideSlot <= 3)
            {
                return cliOverrideSlot;
            }

            int saved = LoadPreferredSlot();
            if (saved >= 0 && saved <= 3)
            {
                return saved;
            }

            // Auto-detect when no manual slot is pinned: prefer wireless XInput slot
            // (matches Bluetooth Stadia controller when another wired/virtual pad occupies #1).
            const ushort XInputCapsWireless = 0x0002;
            int firstConnected = -1;
            for (uint i = 0; i < 4; i++)
            {
                XInputCapabilities cap;
                if (XInputGetCapabilities(i, 0, out cap) == ErrorSuccess)
                {
                    if (firstConnected < 0) firstConnected = (int)i;
                    if ((cap.Flags & XInputCapsWireless) != 0)
                    {
                        return (int)i;
                    }
                }
            }
            return firstConnected >= 0 ? firstConnected : 0;
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        public static extern IntPtr CreateFileW(string name, uint access, uint share, IntPtr security,
            uint disposition, uint flags, IntPtr template);

        [DllImport("kernel32.dll")]
        public static extern bool CloseHandle(IntPtr handle);

        [DllImport("hid.dll")]
        public static extern void HidD_GetHidGuid(out Guid guid);

        [DllImport("hid.dll")]
        public static extern bool HidD_GetAttributes(IntPtr handle, ref HidAttributes attributes);

        [DllImport("hid.dll", CharSet = CharSet.Unicode)]
        public static extern bool HidD_GetSerialNumberString(IntPtr handle, StringBuilder buffer, int length);

        [DllImport("hid.dll", SetLastError = true)]
        public static extern bool HidD_GetFeature(IntPtr handle, byte[] report, int length);

        [StructLayout(LayoutKind.Sequential)]
        public struct HidpCaps
        {
            public ushort Usage;
            public ushort UsagePage;
            public ushort InputReportByteLength;
            public ushort OutputReportByteLength;
            public ushort FeatureReportByteLength;
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 17)]
            public ushort[] Reserved;
            public ushort NumberLinkCollectionNodes;
            public ushort NumberInputButtonCaps;
            public ushort NumberInputValueCaps;
            public ushort NumberInputDataIndices;
            public ushort NumberOutputButtonCaps;
            public ushort NumberOutputValueCaps;
            public ushort NumberOutputDataIndices;
            public ushort NumberFeatureButtonCaps;
            public ushort NumberFeatureValueCaps;
            public ushort NumberFeatureDataIndices;
        }

        [DllImport("hid.dll", SetLastError = true)]
        public static extern bool HidD_SetFeature(IntPtr handle, byte[] report, int length);

        [DllImport("hid.dll", SetLastError = true)]
        public static extern bool HidD_GetPreparsedData(IntPtr handle, out IntPtr preparsedData);

        [DllImport("hid.dll", SetLastError = true)]
        public static extern bool HidD_FreePreparsedData(IntPtr preparsedData);

        [DllImport("hid.dll")]
        public static extern int HidP_GetCaps(IntPtr preparsedData, out HidpCaps caps);

        [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)]
        public static extern int CM_Get_Device_Interface_List_SizeW(out uint length, ref Guid guid, string id, uint flags);

        [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)]
        public static extern int CM_Get_Device_Interface_ListW(ref Guid guid, string id, char[] buffer, uint length, uint flags);

        [DllImport("winmm.dll")]
        public static extern uint timeBeginPeriod(uint uPeriod);

        [DllImport("winmm.dll")]
        public static extern uint timeEndPeriod(uint uPeriod);

        [StructLayout(LayoutKind.Sequential)]
        public struct ProcessPowerThrottlingState
        {
            public uint Version;
            public uint ControlMask;
            public uint StateMask;
        }

        [DllImport("kernel32.dll")]
        public static extern IntPtr GetCurrentProcess();

        [DllImport("kernel32.dll", SetLastError = true)]
        public static extern bool SetProcessInformation(
            IntPtr hProcess, int processInformationClass,
            ref ProcessPowerThrottlingState processInformation, uint processInformationSize);

        public static void EnableHighResolutionTimer()
        {
            try
            {
                ProcessPowerThrottlingState state = new ProcessPowerThrottlingState();
                state.Version = 1;
                state.ControlMask = 0x4; // PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
                state.StateMask = 0;     // Do NOT ignore timer resolution when minimized/background
                SetProcessInformation(GetCurrentProcess(), 4, ref state,
                    (uint)Marshal.SizeOf(typeof(ProcessPowerThrottlingState)));
            }
            catch { }
            try { timeBeginPeriod(1); } catch { }
        }

        private static bool _useStdGetState = false;

        public static uint GetState(uint userIndex, out XInputState state)
        {
            if (!_useStdGetState)
            {
                try
                {
                    return XInputGetStateExNative(userIndex, out state);
                }
                catch (EntryPointNotFoundException)
                {
                    _useStdGetState = true;
                }
            }
            return XInputGetStateStdNative(userIndex, out state);
        }

        public static uint SetVibration(int slot, int strongPct, int weakPct)
        {
            XInputVibration vib = new XInputVibration();
            vib.LeftMotorSpeed = (ushort)(ClampInt(strongPct, 0, 100) * 65535 / 100);
            vib.RightMotorSpeed = (ushort)(ClampInt(weakPct, 0, 100) * 65535 / 100);
            return XInputSetState((uint)slot, ref vib);
        }

        public static IntPtr OpenStadiaHidHandle(uint desiredAccess)
        {
            Guid guid = Guid.Empty;
            HidD_GetHidGuid(out guid);
            uint len = 0;
            CM_Get_Device_Interface_List_SizeW(out len, ref guid, null, 0);
            if (len == 0)
            {
                return IntPtr.Zero;
            }
            char[] buf = new char[len];
            CM_Get_Device_Interface_ListW(ref guid, null, buf, len, 0);
            string all = new string(buf);
            string[] paths = all.Split(new char[] { '\0' }, StringSplitOptions.RemoveEmptyEntries);
            IntPtr invalid = new IntPtr(-1);

            for (int i = 0; i < paths.Length; i++)
            {
                IntPtr h = CreateFileW(paths[i], desiredAccess, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
                if ((h == invalid || h == IntPtr.Zero) && desiredAccess != 0)
                {
                    h = CreateFileW(paths[i], 0, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
                }
                if (h == invalid || h == IntPtr.Zero)
                {
                    continue;
                }
                HidAttributes attr = new HidAttributes();
                attr.Size = Marshal.SizeOf(typeof(HidAttributes));
                StringBuilder serial = new StringBuilder(64);
                if (HidD_GetAttributes(h, ref attr) &&
                    attr.VendorId == XboxVid &&
                    attr.ProductId == XboxPid &&
                    HidD_GetSerialNumberString(h, serial, serial.Capacity * 2) &&
                    string.Equals(serial.ToString(), StadiaSerial, StringComparison.Ordinal))
                {
                    IntPtr ppd = IntPtr.Zero;
                    bool isGamepadCol = false;
                    try
                    {
                        if (HidD_GetPreparsedData(h, out ppd) && ppd != IntPtr.Zero)
                        {
                            HidpCaps caps;
                            if (HidP_GetCaps(ppd, out caps) >= 0 && caps.UsagePage == 0x01 && caps.Usage == 0x05)
                            {
                                isGamepadCol = true;
                            }
                        }
                    }
                    finally
                    {
                        if (ppd != IntPtr.Zero) HidD_FreePreparsedData(ppd);
                    }
                    if (isGamepadCol)
                    {
                        return h;
                    }
                }
                CloseHandle(h);
            }
            return IntPtr.Zero;
        }

        public static int ClampInt(int value, int min, int max)
        {
            if (value < min) return min;
            if (value > max) return max;
            return value;
        }

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool DestroyIcon(IntPtr hIcon);

        public const ushort VkShift = 0x10;
        public const ushort VkControl = 0x11;
        public const ushort VkMenu = 0x12;
        public const ushort VkSnapshot = 0x2C;
        public const ushort VkLWin = 0x5B;
        public const ushort VkG = 0x47;
        public const ushort VkF11 = 0x7A;
        public const ushort VkF12 = 0x7B;
        public const ushort VkVolumeMute = 0xAD;
        public const ushort VkVolumeDown = 0xAE;
        public const ushort VkVolumeUp = 0xAF;
        public const ushort VkMediaNextTrack = 0xB0;
        public const ushort VkMediaPrevTrack = 0xB1;
        public const ushort VkMediaPlayPause = 0xB3;

        private const uint InputKeyboard = 1;
        private const uint KeyEventfExtendedKey = 0x0001;
        private const uint KeyEventfKeyUp = 0x0002;

        [StructLayout(LayoutKind.Sequential)]
        private struct MOUSEINPUT
        {
            public int dx;
            public int dy;
            public uint mouseData;
            public uint dwFlags;
            public uint time;
            public IntPtr dwExtraInfo;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct KEYBDINPUT
        {
            public ushort wVk;
            public ushort wScan;
            public uint dwFlags;
            public uint time;
            public IntPtr dwExtraInfo;
        }

        [StructLayout(LayoutKind.Explicit)]
        private struct INPUTUNION
        {
            [FieldOffset(0)]
            public MOUSEINPUT mi;
            [FieldOffset(0)]
            public KEYBDINPUT ki;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct INPUT
        {
            public uint type;
            public INPUTUNION u;
        }

        [DllImport("user32.dll", SetLastError = true)]
        private static extern uint SendInput(uint nInputs, INPUT[] pInputs, int cbSize);

        private static bool IsExtendedKey(ushort vk)
        {
            return vk == VkLWin || vk == VkSnapshot ||
                   (vk >= VkVolumeMute && vk <= VkMediaPlayPause) ||
                   (vk >= 0x21 && vk <= 0x2E);
        }

        public static void SendKeyCombo(params ushort[] vks)
        {
            if (vks == null || vks.Length == 0) return;
            INPUT[] inputs = new INPUT[vks.Length * 2];
            int idx = 0;
            for (int i = 0; i < vks.Length; i++)
            {
                inputs[idx].type = InputKeyboard;
                inputs[idx].u.ki.wVk = vks[i];
                inputs[idx].u.ki.dwFlags = IsExtendedKey(vks[i]) ? KeyEventfExtendedKey : 0u;
                idx++;
            }
            for (int i = vks.Length - 1; i >= 0; i--)
            {
                inputs[idx].type = InputKeyboard;
                inputs[idx].u.ki.wVk = vks[i];
                inputs[idx].u.ki.dwFlags = (IsExtendedKey(vks[i]) ? KeyEventfExtendedKey : 0u) | KeyEventfKeyUp;
                idx++;
            }
            SendInput((uint)inputs.Length, inputs, Marshal.SizeOf(typeof(INPUT)));
        }

        public static byte BuildHidModMask(bool ctrl, bool alt, bool shift)
        {
            byte m = 0;
            if (ctrl) m |= 0x01;
            if (shift) m |= 0x02;
            if (alt) m |= 0x04;
            return m;
        }

        public static byte VkToHidUsage(ushort vk)
        {
            if (vk >= 0x41 && vk <= 0x5A) return (byte)(0x04 + (vk - 0x41)); // A-Z
            if (vk >= 0x31 && vk <= 0x39) return (byte)(0x1E + (vk - 0x31)); // 1-9
            if (vk == 0x30) return 0x27; // 0
            if (vk >= 0x70 && vk <= 0x7B) return (byte)(0x3A + (vk - 0x70)); // F1-F12
            if (vk >= 0x7C && vk <= 0x87) return (byte)(0x68 + (vk - 0x7C)); // F13-F24
            if (vk >= 0x61 && vk <= 0x69) return (byte)(0x59 + (vk - 0x61)); // Num1-9
            switch (vk)
            {
                case 0x0D: return 0x28; // Enter
                case 0x1B: return 0x29; // Esc
                case 0x08: return 0x2A; // Backspace
                case 0x09: return 0x2B; // Tab
                case 0x20: return 0x2C; // Space
                case 0xBD: return 0x2D; // -
                case 0xBB: return 0x2E; // =
                case 0xDB: return 0x2F; // [
                case 0xDD: return 0x30; // ]
                case 0xDC: return 0x31; // backslash
                case 0xBA: return 0x33; // ;
                case 0xDE: return 0x34; // '
                case 0xC0: return 0x35; // `
                case 0xBC: return 0x36; // ,
                case 0xBE: return 0x37; // .
                case 0xBF: return 0x38; // /
                case 0x14: return 0x39; // CapsLock
                case 0x2C: return 0x46; // PrintScreen
                case 0x91: return 0x47; // ScrollLock
                case 0x13: return 0x48; // Pause
                case 0x2D: return 0x49; // Insert
                case 0x24: return 0x4A; // Home
                case 0x21: return 0x4B; // PageUp
                case 0x2E: return 0x4C; // Delete
                case 0x23: return 0x4D; // End
                case 0x22: return 0x4E; // PageDown
                case 0x27: return 0x4F; // Right
                case 0x25: return 0x50; // Left
                case 0x28: return 0x51; // Down
                case 0x26: return 0x52; // Up
                case 0x90: return 0x53; // NumLock
                case 0x60: return 0x62; // Num0
                case 0x6F: return 0x54; // Num/
                case 0x6A: return 0x55; // Num*
                case 0x6D: return 0x56; // Num-
                case 0x6B: return 0x57; // Num+
                case 0x6E: return 0x63; // Num.
                case 0x5D: return 0x65; // Apps / ContextMenu
                default: return 0x00;   // Unsupported special key
            }
        }

        public static ushort HidUsageToVk(byte usage)
        {
            if (usage >= 0x04 && usage <= 0x1D) return (ushort)(0x41 + (usage - 0x04)); // A-Z
            if (usage >= 0x1E && usage <= 0x26) return (ushort)(0x31 + (usage - 0x1E)); // 1-9
            if (usage == 0x27) return 0x30; // 0
            if (usage >= 0x3A && usage <= 0x45) return (ushort)(0x70 + (usage - 0x3A)); // F1-F12
            if (usage >= 0x68 && usage <= 0x73) return (ushort)(0x7C + (usage - 0x68)); // F13-F24
            if (usage >= 0x59 && usage <= 0x61) return (ushort)(0x61 + (usage - 0x59)); // Num1-9
            switch (usage)
            {
                case 0x28: return 0x0D; // Enter
                case 0x29: return 0x1B; // Esc
                case 0x2A: return 0x08; // Backspace
                case 0x2B: return 0x09; // Tab
                case 0x2C: return 0x20; // Space
                case 0x2D: return 0xBD; // -
                case 0x2E: return 0xBB; // =
                case 0x2F: return 0xDB; // [
                case 0x30: return 0xDD; // ]
                case 0x31: return 0xDC; // backslash
                case 0x33: return 0xBA; // ;
                case 0x34: return 0xDE; // '
                case 0x35: return 0xC0; // `
                case 0x36: return 0xBC; // ,
                case 0x37: return 0xBE; // .
                case 0x38: return 0xBF; // /
                case 0x39: return 0x14; // CapsLock
                case 0x46: return 0x2C; // PrintScreen
                case 0x47: return 0x91; // ScrollLock
                case 0x48: return 0x13; // Pause
                case 0x49: return 0x2D; // Insert
                case 0x4A: return 0x24; // Home
                case 0x4B: return 0x21; // PageUp
                case 0x4C: return 0x2E; // Delete
                case 0x4D: return 0x23; // End
                case 0x4E: return 0x22; // PageDown
                case 0x4F: return 0x27; // Right
                case 0x50: return 0x25; // Left
                case 0x51: return 0x28; // Down
                case 0x52: return 0x26; // Up
                case 0x53: return 0x90; // NumLock
                case 0x62: return 0x60; // Num0
                case 0x54: return 0x6F; // Num/
                case 0x55: return 0x6A; // Num*
                case 0x56: return 0x6D; // Num-
                case 0x57: return 0x6B; // Num+
                case 0x63: return 0x6E; // Num.
                case 0x65: return 0x5D; // Apps
                default: return VkF11;
            }
        }

        public static string FormatVkKeyName(ushort vk)
        {
            if (vk >= 0x30 && vk <= 0x39) return ((char)vk).ToString();
            if (vk >= 0x41 && vk <= 0x5A) return ((char)vk).ToString();
            if (vk >= 0x60 && vk <= 0x69) return "Num " + (vk - 0x60);
            if (vk >= 0x70 && vk <= 0x87) return "F" + (vk - 0x70 + 1);
            switch (vk)
            {
                case 0x0D: return "Enter";
                case 0x1B: return "Esc";
                case 0x08: return "Backspace";
                case 0x09: return "Tab";
                case 0x20: return "Space";
                case 0xBD: return "-";
                case 0xBB: return "=";
                case 0xDB: return "[";
                case 0xDD: return "]";
                case 0xDC: return "\\";
                case 0xBA: return ";";
                case 0xDE: return "'";
                case 0xC0: return "~";
                case 0xBC: return ",";
                case 0xBE: return ".";
                case 0xBF: return "/";
                case 0x14: return "CapsLock";
                case 0x2C: return "PrtSc";
                case 0x91: return "ScrollLock";
                case 0x13: return "Pause";
                case 0x2D: return "Insert";
                case 0x24: return "Home";
                case 0x21: return "PgUp";
                case 0x2E: return "Delete";
                case 0x23: return "End";
                case 0x22: return "PgDn";
                case 0x27: return "Right";
                case 0x25: return "Left";
                case 0x28: return "Down";
                case 0x26: return "Up";
                case 0x90: return "NumLock";
                case 0x6F: return "Num /";
                case 0x6A: return "Num *";
                case 0x6D: return "Num -";
                case 0x6B: return "Num +";
                case 0x6E: return "Num .";
                case 0x5D: return "Menu";
                default:
                    try
                    {
                        Keys k = (Keys)vk;
                        return k.ToString();
                    }
                    catch
                    {
                        return string.Format("0x{0:X2}", vk);
                    }
            }
        }

        public static string FormatHotkeyLabel(ushort vk, bool ctrl, bool alt, bool shift)
        {
            StringBuilder sb = new StringBuilder();
            if (ctrl) sb.Append("Ctrl+");
            if (alt) sb.Append("Alt+");
            if (shift) sb.Append("Shift+");
            sb.Append(FormatVkKeyName(vk));
            return sb.ToString();
        }
    }

    internal enum MacroAction
    {
        None = 0,
        PlayPause = 1,
        WinScreenshot = 2,
        SteamF12 = 3,
        GameBarOverlay = 4,
        GameBarClip = 5,
        NextTrack = 6,
        VolumeMute = 7,
        CustomHotkey = 8
    }

    internal sealed class AppMacroSettings
    {
        private const string RegSubKey = @"Software\StadiaRumble";

        public bool MacrosEnabled =