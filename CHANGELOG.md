# История изменений

Формат: [Keep a Changelog](https://keepachangelog.com/ru/1.1.0/),
семантическое версионирование.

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