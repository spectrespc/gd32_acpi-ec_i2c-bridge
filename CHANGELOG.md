# История изменений

Формат: [Keep a Changelog](https://keepachangelog.com/ru/1.1.0/),
семантическое версионирование.

## [0.7.4] — 2026-12-02

### Исправлено / Fixed

- Пины RGB/подсветки исправлены по исходнику старой GD32-прошивки
  `_Soft.zip`: **WS2812 data — PA6** (bit-bang), **подсветка — PA7 /
  TIMER13_CH0** (~252 Гц, prescaler 100, period 4750). Ранее были
  перепутаны (PA7 data / PA6 PWM).
  / Corrected pins from the old GD32 `_Soft.zip`: WS2812 data on PA6,
  backlight on PA7/TIMER13_CH0.
- Убран эксперимент с PB3/TIMER1 и отключением JTAG; PB3 не используется.
  / Removed the PB3/TIMER1 experiment.
- Сброс LTE приведён к старой прошивке: PB2=1 на 500 мс.
  / LTE reset pulse 500 ms, matching the old firmware.

## [0.7.3] — 2026-12-02

### Добавлено / Added

- PWM подсветки продублирован на **PB3 / TIMER1_CH1** (partial remap 01,
  JTAG отключён, SWD сохранён). По архиву `ST_Cam_soft` (STM32G030)
  PB3/TIM1_CH2 — это яркость LED, а PA6/PA7 — вентиляторы.
  / Backlight PWM also on PB3/TIMER1_CH1 (partial remap; SWD kept).

### Примечания / Notes

- В старом архиве нет WS2812/RGB: PA6/PA7 — fan1/fan2, PB1 — blink,
  PB3 — LED brightness. Для RGB на PA7 нужна проверка разводки.
  / Old archive has no WS2812; PA6/PA7 are fans, PB3 is LED brightness.

## [0.7.2] — 2026-12-02

### Исправлено / Fixed

- Полярность reset LTE: PB2 активный **высокий** (1 = сброс), в покое 0.
  Прошивка держала PB2=1, поэтому модем постоянно был в сбросе.
  / LTE reset polarity fixed: PB2 active high, idle low. Firmware was
  holding the modem in reset.
- Импульс сброса увеличен до 200 мс; добавлены диагностические регистры
  `0x1C/0x1D` прямого управления PC13/PB2.
  / Reset pulse 200 ms; raw diagnostic registers 0x1C/0x1D.
- On/off модема: `0x09=1` → PC13=1, PB2=0; `0x09=0` → PB2=1, PC13=0.
  Модем `1e0e:9001` (SIM7906) появляется/исчезает на USB.
  / Modem on/off sequencing via PC13/PB2 verified.

### Проверено / Verified

- При PC13=1 и PB2=0 на USB появляется `1e0e:9001` (SIMCom SIM7906).
  / With PC13=1 and PB2=0 the modem enumerates as 1e0e:9001.

## [0.7.1] — 2026-12-02

### Добавлено / Added

- Регистры `0x0E/0x0F` — фактические уровни линий сброса PB2 и питания
  PC13 (для проверки без мультиметра).
  / Registers `0x0E/0x0F` expose actual PB2 reset / PC13 power pin levels.

## [0.7.0] — 2026-12-02

### Добавлено / Added

- `tools/gd32_dfu.c` — DFU-клиент без libusb/dfu-util: usbfs +
  i2c-dev, триггер через виртуальный регистр `0x0D`, download/verify/
  manifest. Сборка `make gd32_dfu-host` / `gd32_dfu-arm`.
  / Dependency-free DFU client (usbfs + i2c-dev), trigger register 0x0D.
- Виртуальный регистр `0x0D` (перезагрузка в DFU).
  / Virtual register `0x0D` (reboot to DFU).
- README: обновление из BusyBox, сборка под Luckfox.
  / README: BusyBox/Luckfox update instructions.

## [0.6.1] — 2026-12-02

### Изменено / Changed

- Виртуальные устройства WS2812B/PWM/LTE/NTC теперь занимают **один адрес
  `0x30`**, а не весь диапазон `0x30..0x60`. `i2cdetect` показывает только
  `0x30`; остальные адреса снова доступны реальной шине.
  / Virtual WS2812B/PWM/LTE/NTC device now uses a **single address
  `0x30`**; other addresses are passed to the real bus again.

## [0.6.0] — 2026-12-02

### Изменено / Changed

- **Режим по умолчанию — CP2112** (`10c4:ea90`). Магия настроек поднята до
  v2 (`0x5A79`), старые настройки сбрасываются на CP2112.
  / **Default mode is CP2112**; settings magic bumped to v2, old settings
  fall back to CP2112.
- Виртуальный регистр `0x0C` для переключения режима без CDC
  (`mode | 0x80` = persist, затем reset).
  / Virtual register `0x0C` switches modes without CDC.
- Makefile: `mode-custom-swd` / `mode-cp2112-swd` (RAM-слот магии через
  OpenOCD) для аварийного переключения.
  / SWD mode-switch targets.

### Примечания / Notes

- Для CP2112 по умолчанию на хосте нужен `hid-cp2112` и USB host.
  / Host needs `hid-cp2112` and USB host for the default mode.

## [0.5.2] — 2026-12-02

### Исправлено / Fixed

- i2c-tiny-usb: маска BEGIN/END (`bRequest & ~3`) применялась ко всем
  командам и ломала `CMD_GET_FUNC` (0x01), из-за чего адаптер не объявлял
  SMBus-функции. Теперь маска только для `CMD_I2C_IO`; `i2cdetect`,
  `i2cget`, `i2cset` работают.
  / Fixed tiny GET_FUNC: the BEGIN/END mask is applied only to CMD_I2C_IO,
  so SMBus functionality is advertised and i2cdetect/i2cget/i2cset work.

### Проверено / Verified

- Скорости 100/400 кГц (INFO), tiny (0403:c631, i2c-18) и CP2112
  (10c4:ea90, i2c-18) на реальной плате; дамп регистров, LED/PWM/LTE/NTC.
  / 100/400 kHz, tiny and CP2112 modes verified on hardware.

## [0.5.1] — 2026-12-02

### Исправлено / Fixed

- DFU: сброс после манифеста отложен до 1.5 с — `dfu-util` успевает
  дочитать `dfuIDLE` и завершается `Done!` без `LIBUSB_ERROR_NO_DEVICE`.
  / DFU reset delayed to 1.5 s so dfu-util finishes cleanly.
- `make flash-bl`/`flash-app-swd` прошивают `.bin` с явным адресом:
  OpenOCD 0.12 иначе мог записать ELF как raw.
  / SWD flash targets use explicit `.bin` images/addresses.
- CLI работает без pyserial (RawTty на termios/select).
  / CLI works without pyserial via termios/select fallback.
- Добавлено udev-правило `configs/99-gd32-dfu.rules` и результаты
  проверки на реальной плате.
  / Added udev rule and on-hardware verification notes.

## [0.5.0] — 2026-12-02

### Добавлено / Added

- Индикатор PA9: быстрое мигание в загрузчике (100 мс) и медленное в
  приложении (500 мс).
  / PA9 status LED: fast blink in bootloader, slow in the application.
- Управление LTE: PB2 `RESET_N` (импульс 100 мс) и PC13 питание
  (регистры `0x08`/`0x09`), состояние читается.
  / LTE control: PB2 reset pulse and PC13 power via registers.
- Термодатчик 10k на PB1 (ADC0 канал 9): сырой код в регистрах
  `0x0A/0x0B`, CLI `temp` с расчётом NTC (Beta, R25, делитель).
  / 10k NTC on PB1: raw ADC registers and NTC temperature CLI.
- Тесты mock расширены до 35.
  / Mock tests extended to 35.

### Примечания / Notes

- Полярности LED/LTE и схема NTC — по умолчанию (LED/LTE активны высоко,
  NTC к GND); при другой разводке инвертировать константы.
  / Default polarities/divider documented; adjust constants for other wiring.

## [0.4.0] — 2026-12-02

### Добавлено / Added

- Виртуальные I2C-устройства на адресах `0x30..0x60` (алиасы):
  WS2812B на PA7 (3–4 LED, GRB, общая яркость) и PWM-подсветка на PA6
  (TIMER2_CH0, 1 кГц, 0..255).
  / Virtual I2C devices at `0x30..0x60` (aliases): WS2812B on PA7
  (3–4 LEDs, GRB, global brightness) and PWM backlight on PA6.
- Маршрутизация виртуальных адресов в custom-протоколе, SMBus, CP2112 и
  i2c-tiny-usb.
  / Virtual address routing in the custom protocol, SMBus, CP2112 and
  i2c-tiny-usb.
- CLI: `gd_i2c.py led ... --brightness` и `gd_i2c.py backlight ...`.
  / CLI: `led` and `backlight` commands.
- Тесты mock: виртуальные регистры, алиасы, LED/PWM, block-read (33 теста).
  / Mock tests for virtual registers, aliases, LED/PWM, block-read (33).

### Ограничения / Limitations

- Весь диапазон `0x30..0x60` виртуальный: реальные устройства в нём
  недоступны.
  / The whole `0x30..0x60` range is virtual; real devices there are hidden.
- PEC для виртуальных адресов не поддержан.
  / PEC is not supported for virtual addresses.

## [0.3.1] — 2026-12-02

### Добавлено / Added

- Раздел README и фрагмент `configs/luckfox-kernel-usb-i2c.config` для
  ядра Luckfox Pico (RV1106, 5.10.160): включение USB host/dual-role,
  HID/HIDRAW, `hid-cp2112`, `i2c-tiny-usb`, `cdc_acm`.
  / README section and kernel config fragment for Luckfox Pico
  (RV1106, 5.10.160): USB host/dual-role, HID/HIDRAW, `hid-cp2112`,
  `i2c-tiny-usb`, `cdc_acm`.

### Примечания / Notes

- В текущем образе Luckfox (`objs_kernel/.config`) стоит
  `# CONFIG_USB is not set`, DWC3 собран gadget-only — USB host и,
  следовательно, CP2112/tiny/CDC не работают без пересборки ядра.
  / The current Luckfox image has USB host disabled (gadget-only DWC3);
  CP2112/tiny/CDC require a kernel rebuild.

## [0.3.0] — 2026-12-02

### Добавлено / Added

- Режим **CP2112-совместимого HID-моста** (`10C4:EA90`) для штатного
  драйвера Linux `hid-cp2112`: interrupt IN/OUT, отчёты 0x10–0x17,
  feature-отчёты 0x02–0x06/0x20–0x24, HID report descriptor.
  / **CP2112-compatible HID bridge** (`10C4:EA90`) for the stock Linux
  `hid-cp2112` driver.
- SMBus/I2C через CP2112: read request, write, write-read, transfer status,
  force read (блоками до 61 байта), настройка скорости через feature 0x06.
  / CP2112 SMBus/I2C: read, write, write-read, status, force read, clock
  config.
- Режим `cp2112` в CLI (`gd_i2c.py mode cp2112`) и в `settings_t`.
  / `cp2112` mode in the CLI and settings.
- Статический тест HID report descriptor (`tools/tests/test_cp2112_desc.py`),
  всего 28 тестов.
  / Static HID report descriptor test; 28 tests total.

### Ограничения / Limitations

- GPIO, строки PROM и OTP CP2112 — заглушки (реальные GPIO не эмулируются).
  / CP2112 GPIO, PROM strings and OTP are stubs.
- Возврат из `cp2112 --persist` — только через SWD/перепрошивку.
  / Returning from persistent cp2112 mode requires SWD/reflash.

## [0.2.1] — 2026-12-02

### Изменено / Changed

- Тактирование переведено на внешний кварц **24 МГц** (было 8 МГц):
  PREDV1=/6, PLL1=×10, PREDV0=/10 → 4 МГц, PLL ×30 → 120 МГц,
  USB = PLL/2.5 = 48 МГц. Добавлен `common/system_gd32e10x.c`
  (vendored, ветка 24 МГц).
  / Clock switched to a **24 MHz** external crystal: PREDV1=/6, PLL1=×10,
  PREDV0=/10 → 4 MHz, PLL ×30 → 120 MHz, USB = PLL/2.5 = 48 MHz.
- Makefile: `HXTAL_HZ` (по умолчанию 24000000; поддержаны 8/24/25 МГц).
  / Makefile: `HXTAL_HZ` (default 24000000; 8/24/25 MHz supported).
- README: обновлены схема тактирования и инструкция сборки.
  / README updated with the clock tree and build options.

## [0.2.0] — 2026-12-02

### Добавлено / Added

- SMBus 2.0 master-транзакции: Quick Command, Send/Receive Byte,
  Write/Read Byte, Write/Read Word, Block Write/Read, Process Call,
  Block Process Call; блок до 32 байт.
  / SMBus 2.0 master transactions: Quick, Send/Receive Byte, Write/Read
  Byte, Write/Read Word, Block Write/Read, Process Call, Block Process Call.
- Команда custom-протокола `0x09 SMBUS` (`addr`, `type`, `flags`,
  type-specific payload).
  / Custom protocol command `0x09 SMBUS`.
- SMBus PEC (CRC-8 0x07) с непрерывным расчётом по обеим фазам транзакции,
  включая адресные байты, count и данные.
  / Continuous SMBus PEC across both phases, address bytes, count and data.
- Расширение I2C-движка: чтение после записи, продолжение чтения
  (block read без повторного START), управление ACK последнего байта.
  / I2C engine: read-after-write, continued reads for block read, last-byte
  ACK control.
- CLI: `gd_i2c.py smbus quick|send-byte|receive-byte|write-byte|read-byte|
  write-word|read-word|block-write|block-read|process-call|
  block-process-call [--pec]`.
- Тесты mock расширены до 25 (SMBus-транзакции, PEC, границы блока).
  / Mock tests extended to 25 cases.

### Изменено / Changed

- VERSION 0.2.0; app flash ≈ 14.3 КиБ.
  / VERSION 0.2.0; app flash ≈ 14.3 KiB.

## [0.1.0] — 2026-12-02

### Добавлено / Added

- Каркас проекта, сабмодуль `lib/GD32Firmware` (CommunityGD32Cores, SHA
  `4ead0d8`), общий Makefile с целями `all/bootloader/bridge/size/clean/
  flash-bl/flash-app/test/lint`, линкер-скрипты 16 КиБ BL / 47 КиБ app.
  / Project skeleton, pinned `lib/GD32Firmware` submodule, common Makefile,
  linker scripts for 16 KiB BL and 47 KiB app.
- Общий HAL: тактирование 120 МГц + USB 48 МГц (`RCU_CKUSB_CKPLL_DIV2_5`),
  SysTick/DWT, FMC (1 КиБ страницы), `settings_t` с CRC-8, слот магии,
  USBFS glue и переход в приложение.
  / Common HAL: 120 MHz clock + 48 MHz USB, SysTick/DWT, FMC, CRC-protected
  settings, magic slot, USBFS glue, application jump.
- USB DFU 1.1 загрузчик: VID:PID `28E9:0004`, plain DFU (не DfuSe),
  запись только в область приложения, ленивое стирание страниц, вход по
  магии/невалидному приложению/`hold_in_dfu`, окно 3 с.
  / USB DFU 1.1 bootloader: `28E9:0004`, plain DFU (not DfuSe), app-only
  writes, lazy page erase, magic/invalid-app/`hold_in_dfu` entry, 3 s window.
- Мост CDC ACM (`04D8:0FC8`) с бинарным протоколом `A5/5A`:
  INFO, SET_SPEED, WRITE, READ, WRITE_READ, REBOOT_DFU, MODE, HOLD_DFU,
  PEC (CRC-8 0x07).
  / CDC ACM bridge (`04D8:0FC8`) with `A5/5A` binary protocol and SMBus PEC.
- I2C1 master на PB10/PB11: 100/400 кГц, repeated START, таймауты 100 мс,
  STOP при ошибке.
  / I2C1 master on PB10/PB11: 100/400 kHz, repeated START, 100 ms timeouts.
- Режим i2c-tiny-usb (vendor control, VID:PID `0403:C631`) для штатного
  драйвера ядра.
  / i2c-tiny-usb mode (vendor control, `0403:C631`) for the stock kernel
  driver.
- Host CLI `tools/gd_i2c.py` и хостовые тесты `tools/tests/test_protocol.py`
  на stdlib unittest с mock-устройством.
  / Host CLI `tools/gd_i2c.py` and stdlib-unittest protocol tests with a
  mock device.
- README, docs/usb-protocols.md, OpenOCD-конфиги ST-Link/CMSIS-DAP.
  / README, protocol docs, OpenOCD configs.

### Изменено / Changed

- Отличие от плана: compat-режим реализован по фактическому протоколу
  `drivers/i2c/busses/i2c-tiny-usb.c` (control transfers, `0403:C631`),
  а не как CDC + ASCII `w`/`r`; исходное описание в плане не соответствовало
  ядру.
  / Deviation: compat mode follows the real kernel i2c-tiny-usb protocol
  (control transfers, `0403:C631`) instead of the planned CDC ASCII framing.
- Отличие от плана: DFU использует plain-нумерацию блоков `dfu-util`
  (данные с блока 0, `bcdDFUVersion = 0x0110`), чтобы не включать DfuSe.
  / Deviation: plain dfu-util block numbering (`bcdDFUVersion = 0x0110`).
- Отличие от плана: I2C master опрашивает флаги с таймаутами DWT вместо
  прерываний `I2C1_EV/ER`; clock stretching обрабатывается ожиданием SCL.
  / Deviation: I2C master polls flags with DWT timeouts instead of IRQs.
- `dfu_core.c` и `cdc_acm_core.c` скопированы из SDK с изменёнными
  дескрипторами (vendored copies).
  / `dfu_core.c` and `cdc_acm_core.c` vendored from the SDK with modified
  descriptors.
- `make test` использует unittest: pytest в окружении отсутствует.
  / `make test` uses unittest because pytest is unavailable here.

### Примечания / Notes

- Аппаратные проверки (dfu-util, i2cdetect, реальная шина) в окружении
  сборки недоступны и вынесены в чеклист README.
  / Hardware checks are listed in the README checklist; they cannot run in
  the build environment.