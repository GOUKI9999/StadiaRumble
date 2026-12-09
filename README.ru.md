# Stadia Rumble (`v1.1.1`)

[![Версия](https://img.shields.io/badge/версия-v1.1.1-FF5238?style=flat-square)](https://github.com/wizardwiener/StadiaRumble/releases)
[![Платформа](https://img.shields.io/badge/платформа-Windows%2010%2F11%20x64-0078D4?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![Подключение](https://img.shields.io/badge/интерфейс-Bluetooth%20LE%20%7C%20USB-0082FC?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![Лицензия: GPL-3.0](https://img.shields.io/badge/лицензия-GPL--3.0-2EA44F?style=flat-square)](./LICENSE)

> **Язык:** [English](./README.md) | [Українська](./README.uk.md) | [Deutsch](./README.de.md) | Русский

![Stadia Rumble Studio — Вкладка Геймпад](docs/controller-tab-ru.png)

UMDF2 HID-минидрайвер для Windows 10/11 x64 и настольное приложение **Stadia Rumble Studio** для **Google Stadia Controller** (Bluetooth LE и USB). Определяет геймпад в играх как стандартный **Xbox Wireless Controller (XInput)** с полноценной вибрацией обоих моторов, SEH-защитой BLE GATT, автономными драйверными профилями (`0xE2`, `0xE3`) и телеметрией BLE в реальном времени (`0xE1`).

*Независимый open-source проект, не связанный с Google или Microsoft. Драйверная часть (`driver/`) основана на [`aisk/WinStadia`](https://github.com/aisk/WinStadia) под лицензией GNU **GPL-3.0** — см. [`LICENSE`](./LICENSE), [`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md) и [`UPSTREAM_REVISION.txt`](./UPSTREAM_REVISION.txt).*

---

## Что нового в `v1.1.1`

- **Защита BLE GATT через `VirtualQuery` и SEH (`driver/private-gatt.cpp`):** проверяет указатели объекта и vtable перед вызовом методов `bthserv`, изолируя вызовы в `__try / __except` (`0xE1[46]`), что предотвращает падение `WUDFHost.exe` после обновлений Windows.
- **Динамическое определение сборки ОС и переопределение через реестр:** использует `RtlGetVersion` (Windows 10/11 сборки `19041–26300+`) и поддерживает переопределение слотов в `HKLM\SYSTEM\CurrentControlSet\Services\winstadia\Parameters\GattSlots` (`advapi32.lib`) без перекомпиляции.
- **Безопасное аварийное отключение (`driver/stadia.c`):** мгновенно останавливает таймеры и рабочий поток вибрации при внезапном обрыве USB или Bluetooth и чисто отпускает клавиши макросов.
- **Усиленный локальный Web-Bridge и интерфейс Studio (`app/StadiaRumbleApp.cs`):** проверка заголовков `Host` (`127.0.0.1:<port>`) и токена `X-Stadia-Token`, выбор **Браузера** (`ChromiumBrowserCatalog`) и компиляция с `/codepage:65001` для любой локали Windows.
- **Автоматические релизы GitHub Actions (`.github/workflows/release.yml`):** готовая CI-сборка архива `StadiaRumble-v1.1.1-win-x64.zip`.

---

## Проверенные результаты и стабильность

Протестировано на реальном оборудовании под управлением **Windows 10/11 x64 (24H2 / 26H2, до сборки 26300+)** по Bluetooth LE:

| Показатель | Зафиксированный результат |
| :--- | :--- |
| **Интервал BLE-соединения (ввод)** | `7,5 мс` (~133 Гц при непрерывном движении) |
| **Задержка подтверждения вибрации (BLE ACK)** | `11–16 мс` (`WriteLatencyMs`) |
| **Статус защиты GATT SEH (`0xE1[46]`)** | `0x00` (`OK`, `0` `RumbleFailures`) |
| **Ошибки драйвера / GATT** | `0x00000000` (`DriverError` и `RumbleError`) |
| **Телеметрия заряда** | Проценты в реальном времени через Windows BLE GATT (`0x180F`) + `0xE1` |

---

## Возможности

### 1. UMDF2 HID-драйвер (`driver/`)
- **Работа по Bluetooth LE и USB:** подключает Stadia Controller как **Xbox Wireless Controller** (`VID_045E / PID_02FD`) через штатный `xinputhid` без изменения системных файлов и без режима Test Mode.
- **Выделенный поток вибрации с коалесингом:** очереди чтения ввода (`IOCTL_HID_READ_REPORT`) и записи вибрации через `bthserv` полностью разделены и не блокируют друг друга.
- **Feature Report `0xE1` (Телеметрия):** передаёт тип подключения, нагрузку моторов, счётчики записей и сбоев, задержку BLE ACK (`мс`), коды `NTSTATUS`, статус GATT SEH (`0xE1[46]`), статус Turbo и сырой HID-отчёт.
- **Feature Report `0xE2` (Профиль в реестре драйвера):** сила моторов `Strong/Weak` (`0–100%`), мёртвые зоны стиков и триггеров, Hair-Trigger (`50–100%`), обмен/инверсия стиков, BLE-тайминги и аппаратный Турбо-режим (`5–25 Гц`, Toggle/Hold).
- **Feature Report `0xE3` + нативные коллекции Keyboard (`0x05`) и Consumer (`0x06`):** автономные макросы для `Assistant`, `Capture`, `Assistant + Крестовина` (громкость/треки с подавлением D-Pad в игре) и пользовательских клавиш с сохранением в `StadiaMacroSettings`.

### 2. Stadia Rumble Studio (`app/` + `app/web/`)
- **Веб-интерфейс Studio 60 Гц:** `StadiaRumble.bat` (или `StadiaRumble.exe`) запускает защищённый локальный мост `127.0.0.1` в отдельном окне Chromium с выбором **Браузера** и резервным режимом `--classic` (WinForms).
- **6 вкладок Studio:** *Геймпад*, *Мониторинг BLE*, *Питание*, *Макросы и Турбо*, *Патч WebUSB / `0xE2`* и *Дамп-анализатор*.
- **Полный выход при закрытии `[X]` (0 фоновых процессов):** и макросы (`0xE3`), и Turbo (`0xE2`) работают автономно внутри `winstadia.dll` даже после перезагрузки ПК.
- **4 языка интерфейса (`УКР / ENG / DEU / РУС`)** и **сборка без SDK** встроенным компилятором Windows `.NET Framework 4.x`.

---

## Быстрый старт (для пользователей)

1. Скачайте архив (`StadiaRumble-v1.1.1-win-x64.zip`) со страницы [**GitHub Releases**](https://github.com/wizardwiener/StadiaRumble/releases) и распакуйте его.
2. Нажмите правой кнопкой на **`install.bat`** (или **`manage.bat`**) → **Запуск от имени администратора**.
3. Подключите **Google Stadia Controller** по Bluetooth LE или USB.
   - **Контроллер уже был сопряжён до установки драйвера?** Если он не переподключается или продолжает использовать стандартный драйвер `hidbthle.inf` (`ConfigFlags=32`), откройте **Параметры → Bluetooth и устройства**, удалите устройство Stadia, зажмите **Y + Stadia** до оранжевого мигания индикатора и выполните сопряжение заново через **Добавить устройство → Bluetooth**. Перед проверкой ввода и вибрации убедитесь, что активен драйвер **Stadia controller (Stadia Rumble)**.
4. Запустите **`StadiaRumble.bat`** для проверки вибрации, просмотра графиков и настройки `0xE2` / `0xE3` — после настройки окно можно закрыть `[X]`.

Для удаления драйвера запустите **`uninstall.bat`** от имени администратора.

---

## Сборка из исходного кода (для разработчиков)

```powershell
git clone https://github.com/wizardwiener/StadiaRumble.git
cd StadiaRumble

Set-ExecutionPolicy -Scope Process Bypass
.\driver\build.ps1
.\driver\install.ps1
.\driver\status.ps1
.\StadiaRumble.bat
```

## Устранение неполадок

- **Контроллер уже был сопряжён по Bluetooth до установки (`hidbthle.inf` / `ConfigFlags=32`):** Даже если `pnputil` вернул код `0`, Windows может сохранять прежнюю привязку HID. Удалите контроллер Stadia в **Параметры → Bluetooth и устройства**, зажмите **Y + Stadia** до оранжевого мигания, выполните сопряжение через **Добавить устройство → Bluetooth** и убедитесь, что активен драйвер **Stadia controller (Stadia Rumble)**.
