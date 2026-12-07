# Stadia Rumble (`v1.0.15`)

[![版本](https://img.shields.io/badge/版本-v1.0.15-FF5238?style=flat-square)](https://github.com/wizardwiener/StadiaRumble/releases)
[![平台](https://img.shields.io/badge/平台-Windows%2010%2F11%20x64-0078D4?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![连接方式](https://img.shields.io/badge/连接方式-Bluetooth%20LE%20%7C%20USB-0082FC?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![许可证: GPL-3.0](https://img.shields.io/badge/许可证-GPL--3.0-2EA44F?style=flat-square)](./LICENSE)

> **语言:** [English](./README.md) | [Українська](./README.uk.md) | [Русский](./README.ru.md) | 简体中文
<img width="1115" height="690" alt="image" src="https://github.com/user-attachments/assets/0ab38d30-ba78-4ba6-9c2b-e5e254c328ae" />

适用于 Windows 10/11 x64 的 **UMDF2 HID 微型驱动**与配套控制工具（**Stadia Rumble Studio**），支持通过 **Bluetooth LE** 和 **USB** 连接 **Google Stadia 手柄**。它可将手柄作为标准 **Xbox Wireless Controller (XInput)** 呈现给游戏，提供完整的双马达震动支持、驱动级持久化配置（`0xE2`）、独立驱动宏（`0xE3`）以及实时 BLE/震动遥测（`0xE1`）。

*这是一个独立开源项目，与 Google 或 Microsoft 无关。驱动核心（`driver/`）基于 GNU **GPL-3.0** 协议衍生自 [`aisk/WinStadia`](https://github.com/aisk/WinStadia) — 详见 [`LICENSE`](./LICENSE)、[`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md) 与 [`UPSTREAM_REVISION.txt`](./UPSTREAM_REVISION.txt)。*

---

## 实测稳定性与基准数据

已在 **Windows 11 / 10 Pro 26H2 (Build 26300.9974)** 以及 **Builds 26200 & 26220** 的真实硬件上通过 Bluetooth LE 验证：

| 指标 | 实测结果 |
| :--- | :--- |
| **BLE 输入连接间隔** | `7.5 ms`（约 133 Hz 量化步进） |
| **BLE 震动带响应写入 ACK** | `16 ms`（`WriteLatencyMs`） |
| **持续震动压力测试** | `1048 / 1048` 次写入成功（`0` 失败） |
| **驱动 / GATT 错误** | `0x00000000`（`DriverError` 与 `RumbleError`） |
| **电量遥测** | 通过 Windows BLE GATT 电池服务（`0x180F`）+ `0xE1` 实时获取电量百分比 |

---

## 核心特性

### 1. UMDF2 HID 微型驱动（`driver/`）
- **USB 与 Bluetooth LE 双模传输：** 通过 `xinputhid` 无缝映射为 Xbox Wireless Controller（`VID_045E / PID_02FD`），无需修改系统文件，也无需开启测试签名模式。
- **独立合并震动线程：** 将 `IOCTL_HID_READ_REPORT` 输入队列与 BLE GATT 震动写入（`bthserv`）隔离，避免输入卡顿与震动卡死；具备立即 `(0, 0)` 停震优先机制与有界指数退避。
- **HID 特征报告 `0xE1`（遥测）：** 暴露实时传输方式、马达状态、写入成功/失败计数、最近一次 BLE ACK 延迟（`ms`）、驱动/震动 `NTSTATUS`、当前硬件连发状态，以及原始 Stadia 输入报告（包含 `Assistant` 与 `Capture` 键）。
- **HID 特征报告 `0xE2`（运行时配置与注册表持久化）：**
  - 左马达（`Strong` 强震）与右马达（`Weak` 弱震）增益调节（`0–100%`）
  - 摇杆死区（`0–25%`）、扳机死区（`0–20%`）、快速扳机上限（Hair-Trigger，`50–100%`）
  - 左右摇杆互换与左/右摇杆 Y 轴反转开关
  - BLE 节流参数（`IntervalMs`、`PostAckGapMs`、`MinDelta`），避免蓝牙适配器拥塞
  - **硬件连发（`Assistant + 按键`）：** 驱动内 `WdfTimer` 高频连发（`5–25 Hz`，支持**切换**或**按住**模式），覆盖 `A/B/X/Y/L1/R1/L2/R2/LS/RS`，通过 `0xE2` 持久化保存
- **HID 特征报告 `0xE3` + 原生键盘（`0x05`）与媒体控制（`0x06`）集合：**
  - `winstadia.dll` 在 Xbox 游戏手柄（`Col01`）之外同时暴露原生 Windows HID 键盘（`UsagePage 0x01 / Usage 0x06`）与消费类控制（`UsagePage 0x0C / Usage 0x01`）顶级集合。
  - `Assistant`、`Capture`、`Assistant + 方向键`（音量 +/- 与上一曲/下一曲，并完整屏蔽 XInput 方向键及斜向误触）和自定义快捷键全部在驱动内原生执行，并持久化保存在 PnP 设备注册表（`StadiaMacroSettings`）中。
  - 零延迟优先宏上报（`KeyboardChanged`/`ConsumerChanged` 优先于 Gamepad/Guide 报告分发，支持快速双击恢复、`30 ms` 脉冲窗口、`D0Exit` 干净释放修饰键）以及无损 `HidUsageToVk` 自定义快捷键同步。

### 2. Stadia Rumble Studio（`app/` + `app/web/`）
- **1:1 桌面 Web Studio 界面（60 Hz）：** 运行 `StadiaRumble.bat`（或 `StadiaRumble.exe`）后，将在独立的 Chromium 应用窗口中以 **60 Hz** 打开完整的 Stadia Rumble Studio，由高速本地 `127.0.0.1` 原生驱动桥接提供支持（XInput + `0xE1`/`0xE2`/`0xE3` + Windows BLE 电量 + 事件日志转储），并支持按浏览器隔离的 `WebAppProfile-<browser>` 目录、应用内**浏览器**选择（`--browser` / `--choose-browser`），以及自动回退或 `--classic` 命令行启动轻量 WinForms 界面。
- **6 个功能选项卡：** *Gamepad*（60 Hz 交互式 Stadia 手柄监视器、支持**自动**无线优先 / 固定 XInput 槽位 `#1–#4` 切换与 `--slot` 参数、直接马达测试）、*BLE Monitor*（实时延迟、RSSI 与写入/失败图表）、*Power*（`0xE1` + Windows BLE 电量历史曲线）、*Macros & Turbo*（驱动级独立 `0xE3` 宏、支持 `Esc` 取消的自定义快捷键录制与预设、`0xE2` 硬件连发 `5–25 Hz`）、*WebUSB / `0xE2` Configurator*（增益、死区、快速扳机、摇杆互换/反转与 BLE 节流 + `.bin`/`.reg` 导出）以及 *Dump Analyzer*（实时 Windows WUDF/bthserv 扫描与 `.txt` 日志分析）。
- **零常驻独立运行模式：** 点击 `[X]` 关闭窗口后 `StadiaRumble.exe` 会彻底退出，无后台残留进程；宏（`0xE3`）与硬件连发（`0xE2`）均在 `winstadia.dll` 驱动内独立运行，跨游戏与重启持续生效。
- **多语言界面（`UK / EN / DE / RU / ZH`）：** 支持多语言即时切换并持久化保存在 Windows 注册表中（原生桌面端与 `/api/lang` 已支持简体中文 `zh`）。
- **零 SDK 自动编译：** `StadiaRumble.bat` 使用 Windows 内置的 `.NET Framework 4.x`（`csc.exe`）自动编译 `StadiaRumble.exe`，带 SHA-256 变更检测并提供 Stadia 专属任务栏图标。

---

## 系统要求

- **操作系统：** Windows 10/11 **x64**（Build 22000 或更高版本；已验证至 Build **26300**）。
- **手柄：** 已切换至 **Bluetooth LE 模式**的 Google Stadia 手柄（或通过 USB-C 有线连接）。
- **权限：** 仅在安装或卸载驱动时需要管理员权限（UAC）。
- **前置依赖：** **无需提前安装任何开发工具。** 无需 Visual Studio 或 WDK —— 从源码构建时 `driver/build.ps1` 会自动下载微软官方便携版 MSVC + Windows SDK + WDK，并在 `install.bat` / `manage.bat` 执行完毕后自动清理。

---

## 快速开始（普通用户）

1. 前往 [**GitHub Releases**](https://github.com/wizardwiener/StadiaRumble/releases) 下载最新压缩包（`StadiaRumble-1.0.15-win-x64.zip`）并解压到任意目录。
2. 右键 **`install.bat`**（或 **`manage.bat`**）-> **以管理员身份运行**。
   - 脚本会按需构建最新的 `winstadia.dll`，生成一次性的本机签名证书（签名后立即删除私钥），通过 `pnputil` 安装驱动包，并编译 `StadiaRumble.exe`。
3. 通过 Bluetooth LE 或 USB 连接你的 **Google Stadia 手柄**。
4. 运行 **`StadiaRumble.bat`** 测试震动马达、查看实时 BLE 延迟/电量曲线，并将 `0xE2` / `0xE3` 配置写入驱动 —— 设置完成后随时关闭 `[X]` 即可。

如需卸载并恢复 Windows 默认 HID 驱动，请以管理员身份运行 **`uninstall.bat`**（或执行 `.\driver\install.ps1 -Uninstall`）。

---

## 从源码构建（开发者）

```powershell
# 克隆仓库
git clone https://github.com/wizardwiener/StadiaRumble.git
cd StadiaRumble

# 1. 构建 UMDF2 驱动包（输出至 driver\out\pkg）
Set-ExecutionPolicy -Scope Process Bypass
.\driver\build.ps1

# 2. 安装驱动（会弹出 UAC 提示）
.\driver\install.ps1

# 3. 在 PowerShell 中查看驱动实时状态
.\driver\status.ps1

# 4. 编译并启动 Stadia Rumble Studio
.\StadiaRumble.bat
```

---

## 架构说明与已知限制

- **私有 WinRT GATT 接口（`private-gatt.cpp`）：** Windows 自带 `HidOverGatt` 协议栈会拒绝 BLE 输出报告（`0xC0070057`），因为 Stadia 手柄的 GATT 输出特征缺少 `Write Without Response` 属性。为可靠发送震动指令，本驱动通过与微软自带驱动相同的 WinRT `GattClientDevice` 接口与 `bthserv` 通信。已在 Windows 11 Build **26200**、**26220**、**26300** 上验证；未来 Windows 蓝牙协议栈若发生重大重构，内部虚表槽位可能会变化。
- **本机自签名驱动包：** 由于 Windows 要求驱动包必须签名，`install.ps1` 会创建仅在本机受信任的本地证书，并在对 `winstadia.cat` 签名完成后永久删除私钥。
- **事件驱动 BLE 输入：** 在蓝牙模式下，Stadia 手柄仅在摇杆或按键状态变化时发送 HID 数据包（无空闲心跳包）。持续推动摇杆时，输入按手柄的 **7.5 ms** BLE 连接间隔平滑更新。

---

## 故障排查

- **Studio 中未显示手柄：** 确认蓝牙已开启并重新连接手柄，检查 XInput 槽位选择器（`#1–#4` 或自动模式），或运行 `.\driver\status.ps1` 检查驱动状态。
- **`Driver Settings (0xE2)` 或 `0xE3` 不可用：** Windows 驱动存储中仍在运行旧版 `winstadia.dll`。请以管理员身份重新运行 `install.bat` 重新编译并更新驱动包。
- **游戏中无震动：** 在 **Motors（马达）** 页面确认 `Strong/Weak Gain %` 大于 `0%`，在 Studio 中测试 **Pulse 1.5s**，并检查游戏内是否已开启震动开关。
- **游戏菜单中出现双倍输入 / 光标跳格（Steam）：** 请在 Steam（**Steam -> 设置 -> 控制器**）中关闭 **Xbox 扩展功能支持驱动程序**。该驱动与 `winstadia.dll` 同时启用会导致 Steam 与 XInput 重复触发按键。（若个别游戏仍出现双倍输入，可在该游戏的**控制器 -> 覆盖**中选择**禁用 Steam 输入**。）
