# Stadia Rumble (`v1.1.1`)

[![Версія](https://img.shields.io/badge/версія-v1.1.1-FF5238?style=flat-square)](https://github.com/wizardwiener/StadiaRumble/releases)
[![Платформа](https://img.shields.io/badge/платформа-Windows%2010%2F11%20x64-0078D4?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![Підключення](https://img.shields.io/badge/інтерфейс-Bluetooth%20LE%20%7C%20USB-0082FC?style=flat-square)](https://github.com/wizardwiener/StadiaRumble)
[![Ліцензія: GPL-3.0](https://img.shields.io/badge/ліцензія-GPL--3.0-2EA44F?style=flat-square)](./LICENSE)

> **Мова:** [English](./README.md) | Українська | [Deutsch](./README.de.md) | [Русский](./README.ru.md)

![Stadia Rumble Studio — Вкладка Геймпад](docs/controller-tab-uk.png)

UMDF2 HID-мінідрайвер для Windows 10/11 x64 та настільна утиліта **Stadia Rumble Studio** для **Google Stadia Controller** (Bluetooth LE та USB). Емулює геймпад як стандартний **Xbox Wireless Controller (XInput)** із повноцінною вібрацією обох моторів, SEH-захистом BLE GATT, автономними драйверними профілями (`0xE2`, `0xE3`) та телеметрією BLE у реальному часі (`0xE1`).

*Це незалежний open-source проєкт, не пов'язаний із Google чи Microsoft. Драйверна частина (`driver/`) заснована на [`aisk/WinStadia`](https://github.com/aisk/WinStadia) під ліцензією GNU **GPL-3.0** — див. [`LICENSE`](./LICENSE), [`THIRD_PARTY_NOTICES.md`](./THIRD_PARTY_NOTICES.md) та [`UPSTREAM_REVISION.txt`](./UPSTREAM_REVISION.txt).*

---

## Що нового у `v1.1.1`

- **Захист BLE GATT через `VirtualQuery` і SEH (`driver/private-gatt.cpp`):** перевіряє адреси об'єкта та vtable на доступність і виконуваність перед викликом методів `bthserv`, ізолюючи виклики у `__try / __except` (`0xE1[46]`), що запобігає падінню `WUDFHost.exe` після оновлень Windows.
- **Динамічне визначення збірки ОС і перевизначення через реєстр:** використовує `RtlGetVersion` (Windows 10/11 збірки `19041–26300+`) та підтримує налаштування слотів через `HKLM\SYSTEM\CurrentControlSet\Services\winstadia\Parameters\GattSlots` (`advapi32.lib`) без перекомпіляції.
- **Безпечне аварійне вимкнення (`driver/stadia.c`):** миттєво зупиняє таймери й робочий потік вібрації при раптовому обриві USB або Bluetooth і чисто відпускає клавіші макросів.
- **Посилений локальний Web-Bridge та інтерфейс Studio (`app/StadiaRumbleApp.cs`):** перевірка заголовків `Host` (`127.0.0.1:<port>`) та токена `X-Stadia-Token`, вбудований вибір **Браузера** (`ChromiumBrowserCatalog`) і компіляція з `/codepage:65001` для будь-якої локалі Windows.
- **Автоматичні релізи GitHub Actions (`.github/workflows/release.yml`):** готова CI-збірка архіву `StadiaRumble-v1.1.1-win-x64.zip`.

---

## Перевірені результати та стабільність

Протестовано на реальному обладнанні під керуванням **Windows 10/11 x64 (24H2 / 26H2, до збірки 26300+)** через Bluetooth LE:

| Показник | Зафіксований результат |
| :--- | :--- |
| **Інтервал BLE-з'єднання (введення)** | `7,5 мс` (~133 Гц при безперервному русі) |
| **Затримка підтвердження вібрації (BLE ACK)** | `11–16 мс` (`WriteLatencyMs`) |
| **Стан захисту GATT SEH (`0xE1[46]`)** | `0x00` (`OK`, `0` `RumbleFailures`) |
| **Помилки драйвера / GATT** | `0x00000000` (`DriverError` і `RumbleError`) |
| **Телеметрія заряду** | Відсотки в реальному часі через Windows BLE GATT (`0x180F`) + `0xE1` |

---

## Можливості

### 1. UMDF2 HID-драйвер (`driver/`)
- **Робота через Bluetooth LE та USB:** підключає Stadia Controller як **Xbox Wireless Controller** (`VID_045E / PID_02FD`) через штатний `xinputhid` без модифікації системних файлів і без режиму Test Mode.
- **Окремий потік вібрації з коалесингом:** черги читання введення (`IOCTL_HID_READ_REPORT`) та запису вібрації через `bthserv` повністю розділені й не блокують одна одну. Команда зупинки `(0, 0)` має найвищий пріоритет.
- **Feature Report `0xE1` (Телеметрія):** передає тип підключення, поточне навантаження моторів, кількість записів і збоїв, реальну затримку BLE ACK (`мс`), коди помилок `NTSTATUS`, байт стану GATT SEH (`0xE1[46]`), стан Turbo та сирий HID-звіт.
- **Feature Report `0xE2` (Профіль у реєстрі драйвера):**
  - Сила лівого (`Strong`) та правого (`Weak`) вібромоторів (`0–100%`)
  - Мертві зони стіків (`0–25%`) і тригерів (`0–20%`), режим Hair-Trigger (`50–100%`)
  - Обмін стіків (`Swap LS ↔ RS`) та інверсія осей `LY` / `RY`
  - Таймінги BLE (`IntervalMs`, `PostAckGapMs`, `MinDelta`) для захисту Bluetooth-адаптера від перевантаження
  - **Апаратний Турбо-режим (`Assistant + кнопка`):** таймер `WdfTimer` у самому драйвері (`5–25 Гц`, режим **Toggle** або **Hold**) для `A/B/X/Y/L1/R1/L2/R2/LS/RS` зі збереженням у `0xE2`
- **Feature Report `0xE3` + нативні колекції Keyboard (`0x05`) і Consumer (`0x06`):**
  - `winstadia.dll` додає нативні колекції HID Keyboard (`UsagePage 0x01 / Usage 0x06`) та Consumer Control (`UsagePage 0x0C / Usage 0x01`) поруч із геймпадом Xbox (`Col01`).
  - Дії для `Assistant`, `Capture`, `Assistant + Хрестовина` (гучність +/– і перемикання треків із повним приглушенням хрестовини та її діагоналей у грі) і власної клавіші виконуються прямо в драйвері й зберігаються в PnP-реєстрі пристрою (`StadiaMacroSettings`).

### 2. Stadia Rumble Studio (`app/` + `app/web/`)
- **Веб-інтерфейс Studio 60 Гц:** запуск `StadiaRumble.bat` (або `StadiaRumble.exe`) піднімає захищений локальний міст `127.0.0.1` (XInput + `0xE1`/`0xE2`/`0xE3` + Windows BLE Battery + дампи подій) в окремому вікні Chromium з вибором **Браузера** та резервним режимом `--classic` (WinForms).
- **6 вкладок Studio:** *Геймпад* (інтерактивний монітор 60 Гц, перемикач слота **Auto / #1–#4**, і тест моторів), *Моніторинг BLE* (живі графіки затримки, RSSI та записів/збоїв), *Живлення* (`0xE1` + Windows BLE Battery), *Макроси і Турбо* (автономні драйверні макроси `0xE3`, вибір власної клавіші + апаратний Turbo `5–25 Гц`), *Патч WebUSB / `0xE2`* (повне налаштування і експорт `.bin`/`.reg`) та *Дамп-аналізатор* (сканер подій Windows WUDF/`bthserv` і аналізатор `.txt`-логів).
- **Повний вихід при закритті `[X]` (0 фонових процесів):** макроси (`0xE3`) та Turbo (`0xE2`) працюють автономно всередині `winstadia.dll` навіть після перезавантаження ПК.
- **4 мови інтерфейсу (`УКР / ENG / DEU / РУС`)** та **збірка без SDK** через вбудований у Windows `.NET Framework 4.x` (`csc.exe`).

---

## Вимоги

- **ОС:** Windows 10/11 **x64** (Build `19041` / `22000` або новіша; перевірено включно зі збіркою **26300+**).
- **Контролер:** Google Stadia Controller у **режимі Bluetooth LE** або підключений через USB-C.
- **Права:** права адміністратора (UAC) потрібні лише на етапі встановлення чи видалення драйвера.
- **Додаткове ПЗ:** **нічого заздалегідь встановлювати не потрібно.** `driver/build.ps1` автоматично завантажує офіційні портативні файли Microsoft (MSVC + SDK + WDK), а `install.bat` очищує тимчасові файли одразу після встановлення.

---

## Швидкий старт (для користувачів)

1. Завантажте останній архів (`StadiaRumble-v1.1.1-win-x64.zip`) зі сторінки [**GitHub Releases**](https://github.com/wizardwiener/StadiaRumble/releases) і розпакуйте його в будь-яку папку.
2. Натисніть правою кнопкою на **`install.bat`** (або **`manage.bat`**) → **Запуск від імені адміністратора**.
   - Скрипт за потреби збере `winstadia.dll`, створить одноразовий локальний сертифікат (і одразу видалить приватний ключ після підписання), встановить драйвер через `pnputil` та скомпілює `StadiaRumble.exe`.
3. Підключіть **Google Stadia Controller** через Bluetooth LE або USB.
   - **Контролер уже був сполучений до встановлення драйвера?** Якщо він не підключається повторно або залишається на стандартному драйвері `hidbthle.inf` (`ConfigFlags=32`), відкрийте **Параметри → Bluetooth і пристрої**, видаліть пристрій Stadia, утримуйте **Y + Stadia** до помаранчевого блимання індикатора та виконайте сполучення заново через **Додати пристрій → Bluetooth**. Перед перевіркою введення і вібрації переконайтеся, що активний драйвер — **Stadia controller (Stadia Rumble)**.
4. Запустіть **`StadiaRumble.bat`** для перевірки вібрації, перегляду графіків BLE/батареї та збереження профілів `0xE2` / `0xE3` — після налаштування вікно можна повністю закрити `[X]`.

Для видалення драйвера й повернення стандартного HID-драйвера Windows запустіть **`uninstall.bat`** від імені адміністратора.

---

## Збірка з вихідного коду (для розробників)

```powershell
git clone https://github.com/wizardwiener/StadiaRumble.git
cd StadiaRumble

# 1. Зібрати UMDF2-драйвер (результат у driver\out\pkg)
Set-ExecutionPolicy -Scope Process Bypass
.\driver\build.ps1

# 2. Встановити драйвер (запитає UAC)
.\driver\install.ps1

# 3. Перевірити стан драйвера у консолі
.\driver\status.ps1

# 4. Зібрати і запустити Stadia Rumble Studio
.\StadiaRumble.bat
```

---

## Архітектурні особливості та вирішення проблем

- **Контролер уже був сполучений по Bluetooth до встановлення (`hidbthle.inf` / `ConfigFlags=32`):** Навіть якщо `pnputil` повернув код `0`, Windows може залишати стару прив’язку HID із `ConfigFlags=32`. Видаліть контролер Stadia у **Параметри → Bluetooth і пристрої**, затисніть **Y + Stadia** до помаранчевого блимання, підключіть його знову через **Додати пристрій → Bluetooth** і переконайтеся, що активний драйвер **Stadia controller (Stadia Rumble)**.

- **Внутрішній WinRT GATT інтерфейс (`private-gatt.cpp`):** стандартний драйвер Windows `HidOverGatt` не приймає команди вібрації (`0xC0070057`). Драйвер взаємодіє з `bthserv` через `GattClientDevice` із захистом `VirtualQuery`, SEH (`__try/__except`) та підтримкою перевизначення слотів через реєстр.
- **Контролер не відображається / `0xE2` або `0xE3` недоступний:** запустіть `install.bat` від імені адміністратора повторно для оновлення пакета `winstadia.dll` або виконайте `.\driver\status.ps1`.
- **Немає вібрації в іграх:** переконайтеся, що `Strong/Weak %` > `0%`, `0xE1[46]` = `0x00 (OK)`, і перевірте **Імпульс** у Studio.
- **Подвійне введення в Steam:** вимкніть **Xbox Extended Feature Support Driver** у **Steam → Настройки → Контролер**.
