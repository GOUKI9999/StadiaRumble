# Stadia Rumble (`v1.2.6`)

[![版本](https://img.shields.io/badge/版本-v1.2.6-FF5238?style=flat-square)](https://github.com/wizardwiener/StadiaRumble/releases)
[![平台](https://img.shields.io/badge/平台-Windows%2010%2F11%20x64-0078D4?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![连接方式](https://img.shields.io/badge/连接方式-Bluetooth%20LE%20%7C%20USB-0082FC?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![许可证: GPL-3.0](https://img.shields.io/badge/许可证-GPL--3.0-2EA44F?style=flat-square)](./LICENSE)

> **语言:** [English](./README.md) | [Українська](./README.uk.md) | [Deutsch](./README.de.md) | [Русский](./README.ru.md) | 简体中文

![Stadia Rumble Studio — Controller Tab](docs/controller-tab-en-v126.png)

适用于 Windows 10/11 x64 的 **UMDF2 HID 微型驱动**与配套控制工具（**Stadia Rumble Studio**），支持通过 **Bluetooth LE** 和 **USB** 连接 **Google Stadia 手柄**。可将手柄作为标准 **Xbox Wireless Controller (XInput)** 呈现给游戏，提供完整的双马达震动、SEH 加固的 BLE GATT 传输、驱动级持久化配置（`0xE2`）、独立驱动宏（`0xE3`）、客厅鼠标模式（`0x07`）以及实时遥测（`0xE1`）。

*这是一个独立开源项目，与 Google 或 Microsoft 无关。驱动核心（`driver/`）基于 GNU **GPL-3.0** 协议衍生自 [`aisk/WinStadia`](https://github.com/aisk/WinStadia) — 详见 [`LICENSE`](./LICENSE)、[`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md) 与 [`UPSTREAM_REVISION.txt`](./UPSTREAM_REVISION.txt)。*

---

## `v1.2.6` 主要更新

- **SEH 与 `VirtualQuery` GATT 防护（`driver/private-gatt.cpp`）：** 调用 `bthserv` WinRT 接口前验证 COM 对象/虚表指针并以 `__try / __except` 隔离异常（上报 `0xE1[46]`），避免 Windows 更新导致 `WUDFHost.exe` 崩溃。
- **动态系统版本检测与注册表槽位覆盖：** 通过 `RtlGetVersion` 适配 Windows 10/11 Builds `19041–26300+`，并支持在 `HKLM\SYSTEM\CurrentControlSet\Services\winstadia\Parameters\GattSlots` 中免重编覆盖虚表槽位。
- **干净的意外断开处理（`driver/stadia.c`）：** USB 拔出或蓝牙断连时立即终止定时器与震动线程，并清空按住的按键状态。
- **本地 Web-Bridge 加固与浏览器选择器：** 强制校验 `Host`（`127.0.0.1:<port>`）与 `X-Stadia-Token`，内置 **浏览器** 选择器，使用 `/codepage:65001` 编译。
- **灵活的 Windows 10 托盘与即时自启动：** 默认使用计划任务 `AtLogOn`（0 秒延迟，可切换注册表 `Run` 或禁用），支持启动延迟、通知模式与常驻托盘图标。
- **客厅鼠标高分辨率滚轮与侧键（`X` / `Y`）：** 提供亚刻度平滑滚动、`L2` 精细慢速模式、安全锁 `Alt+F4`（仅鼠标模式下生效），以及后退/前进侧键（Win10 走 `SendInput`，Win11 走原生 5 键 HID 鼠标报告 `0x07`）。

---

## 快速开始 / 升级

1. 前往 [**GitHub Releases**](https://github.com/wizardwiener/StadiaRumble/releases) 下载 `StadiaRumble-v1.2.6-win-x64.zip` 并解压（Windows 10 使用托盘宏时建议解压到 `C:\StadiaRumble\`）。
2. *（从旧版本升级）* 可先以管理员身份运行 **`clean-uninstall.bat`** 清理旧包与过滤器。
3. 右键 **`install.bat`** -> **以管理员身份运行**。
4. 运行 **`StadiaRumble.bat`** 测试震动、配置 `0xE2`/`0xE3` 与客厅鼠标模式。

> **完整说明：** 完整技术细节、基准数据与 `BTHUSB` 蓝牙重置指南请参考 [English README](./README.md)。
