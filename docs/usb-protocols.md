# Протоколы USB

Устройство имеет USB-личности:

1. **Загрузчик** — DFU 1.1, VID:PID `28E9:0004`, plain DFU (не DfuSe).
2. **Мост** — CDC ACM, VID:PID `04D8:0FC8`.
3. **i2c-tiny-usb** — vendor control, VID:PID `0403:C631`.
4. **CP2112** — HID, VID:PID `10C4:EA90` (см. ниже).
5. **Виртуальное I2C-устройство** `0x30` — WS2812B (PA7), PWM
   подсветка (PA6), LTE и NTC, см. раздел ниже.

## Custom-протокол (CDC ACM)

Транспорт: CDC ACM, 8N1, двоичный поток. CRC на уровне протокола нет:
целостность обеспечивает USB bulk; парсер ресинхронизируется по sync-байту.

```
REQ : A5 <len:u8> <cmd:u8> [payload...]
RESP: 5A <len:u8> <status:u8> [payload...]
```

`len` — число байт после поля длины (для REQ: `1 + len(payload)`,
для RESP: `1 + len(payload)`), 1..255.

### Статусы

| Код | Имя | Значение |
|-----|-----|----------|
| 0x00 | OK | успех |
| 0x01 | NACK | адрес/данные не подтверждены, ошибка PEC |
| 0x02 | TIMEOUT | таймаут транзакции (100 мс) |
| 0x03 | ARB_LOST | потеря арбитража |
| 0x04 | PARAM | неверные параметры кадра |
| 0x05 | BUSY | занято (зарезервировано) |

### Команды

| cmd | Имя | REQ payload | RESP payload |
|-----|-----|-------------|--------------|
| 0x01 | INFO | — | `fw[3]`, `bl[3]`, `mode:u8`, `speed_khz:u16 LE` |
| 0x02 | SET_SPEED | `code:u8` (0=100k, 1=400k) | — |
| 0x03 | WRITE | `addr:u8`, `len:u8`, `data[len]`, `flags:u8` | — |
| 0x04 | READ | `addr:u8`, `len:u8`, `flags:u8` | `data[len]` |
| 0x05 | WRITE_READ | `addr:u8`, `wlen:u8`, `wdata[wlen]`, `rlen:u8`, `flags:u8` | `rdata[rlen]` |
| 0x06 | REBOOT_DFU | `magic:u32 LE` = `0x44465531` | — |
| 0x07 | MODE | `mode:u8` (0=custom, 1=tiny), `persist:u8` | — |
| 0x08 | HOLD_DFU | `value:u8` (0/1) | — |
| 0x09 | SMBUS | `addr:u8`, `type:u8`, `flags:u8`, `[req...]` | `data[]` |

`addr` — 7-битный адрес (0x00..0x7F).

Флаги (`flags`):

| Бит | Имя | Значение |
|-----|-----|----------|
| 0 | PEC | SMBus PEC (CRC-8, полином 0x07) |
| 1 | NOSTOP | не выдавать STOP после транзакции (только WRITE) |

PEC считается по байту `addr<<1` (для чтения `addr<<1 | 1`) и данным.
При чтении PEC проверяется устройством; при несовпадении — статус NACK.
Для WRITE PEC-байт добавляется к передаваемым данным автоматически
(хост его не передаёт).

`REBOOT_DFU` и `MODE` отвечают OK, затем устройство перезагружается
через ~30 мс. `MODE` без `persist` действует до потери питания:
достаточно переподключить USB, чтобы вернуться в custom.

### SMBus (CMD 0x09)

`type` — тип транзакции SMBus 2.0, `flags` — бит 0 = PEC.
`req` зависит от типа:

| type | Имя | REQ payload | RESP payload |
|------|-----|-------------|--------------|
| 0 | Quick Command | — | — |
| 1 | Send Byte | `value:u8` | — |
| 2 | Receive Byte | — | `value:u8` |
| 3 | Write Byte | `cmd:u8`, `value:u8` | — |
| 4 | Read Byte | `cmd:u8` | `value:u8` |
| 5 | Write Word | `cmd:u8`, `value:u16 LE` | — |
| 6 | Read Word | `cmd:u8` | `value:u16 LE` |
| 7 | Block Write | `cmd:u8`, `count:u8`, `data[count]` | — |
| 8 | Block Read | `cmd:u8` | `data[count]` |
| 9 | Process Call | `cmd:u8`, `value:u16 LE` | `value:u16 LE` |
| 10 | Block Process Call | `cmd:u8`, `count:u8`, `data[count]` | `data[count]` |

Ограничения: 7-битный адрес, блок не более 32 байт (SMBus spec).

PEC (CRC-8, полином 0x07) для SMBus считается **непрерывно по всей
транзакции**, включая адресные байты и обе фазы:

- read byte/word: `addr<<1`, `cmd`, `addr<<1|1`, данные;
- block read: `addr<<1`, `cmd`, `addr<<1|1`, `count`, данные;
- process call: `addr<<1`, `cmd`, `w0`, `w1`, `addr<<1|1`, `r0`, `r1`;
- block process call: `addr<<1`, `cmd`, `count`, `wdata...`,
  `addr<<1|1`, `rcount`, `rdata...`.

PEC-байт добавляется устройством при записи и проверяется при чтении;
при несовпадении возвращается статус NACK. Quick Command PEC не имеет.

## Виртуальные I2C-устройства (WS2812B + PWM)

Адрес `0x30` (константа `VIRT_I2C_ADDR`) — один виртуальный контроллер;
на физическую шину он не выдаётся, остальные адреса проходят. Запись: `reg, data...`; чтение:
записать `reg`, затем читать N (auto-increment).

| Регистр | Доступ | Значение |
|---------|--------|----------|
| 0x00 | RO | ID 0x57 |
| 0x01 | RO | версия 0x01 |
| 0x02 | RO | LED_COUNT = 4 |
| 0x03 | RW | яркость 0..255 |
| 0x04 | WO | COMMIT=1 |
| 0x05 | RW | PWM подсветки 0..255 |
| 0x06 | RO | PWM кГц = 1 |
| 0x07 | RO | статус = 0 |
| 0x08 | WO | 1 = импульс сброса LTE (PB2) |
| 0x09 | RW | питание LTE 0/1 (PC13) |
| 0x0A..0x0B | RO | ADC NTC u16 LE |
| 0x0C | WO | режим 0/1/2, бит7=persist, reset |
| 0x0D | WO | 1 = перезагрузка в DFU |
| 0x0E | RO | уровень PB2 (1=reset, 0=работа) |
| 0x0F | RO | уровень PC13 (power LTE) |
| 0x1C | RW | прямой PC13 (диагностика) |
| 0x1D | RW | прямой PB2 (диагностика) |
| 0x10..0x1B | RW | 4 × (G,R,B) |

PEC для виртуальных адресов не поддерживается (статус PARAM).
SMBus block-read: от `0x00` — 16 байт, от `0x10` — 12 байт, иначе 0.

Режим по умолчанию — CP2112. Запись `0x0C` (0=custom, 1=tiny,
2=cp2112; бит 7 — сохранить) переключает режим и перезагружает устройство.

## CP2112 (HID)

Эмуляция Silicon Labs CP2112 для ядрового драйвера
`drivers/hid/hid-cp2112.c`: HID-интерфейс, interrupt IN `0x81` /
OUT `0x01` по 64 байта, отчёты с report ID.

| Отчёт | Направление | Назначение |
|-------|-------------|------------|
| 0x02 | Feature | GPIO config (заглушка) |
| 0x03 | Feature | GPIO get (заглушка) |
| 0x04 | Feature | GPIO set (заглушка) |
| 0x05 | Feature | версия: `05 0C 02` |
| 0x06 | Feature | SMBus config: clock BE32 и таймауты |
| 0x10 | Output | read request: addr<<1, len BE16 |
| 0x11 | Output | write-read: addr<<1, rlen BE16, wlen, data |
| 0x12 | Output | force read: len BE16 |
| 0x13 | Input | read response: `13 00 len data...` |
| 0x14 | Output | write: addr<<1, len, data |
| 0x15 | Output | transfer status request |
| 0x16 | Input | status: `16 status0 status1 retries BE16 len BE16` |
| 0x17 | Output | cancel |
| 0x20 | Feature | lock byte (заглушка) |
| 0x21 | Feature | USB config (заглушка) |
| 0x22..0x24 | Feature | строки PROM (заглушки) |

Последовательность: `0x10/0x11/0x14` → опрос `0x15` до
`status0=COMPLETE` → для чтения `0x12` → ответ `0x13` (блоками до
61 байта). Скорость I2C берётся из SET feature `0x06` (clock speed).

Ограничения: блок чтения до 256 байт, GPIO/строки/OTP — заглушки.

## DFU (загрузчик)

- DFU 1.1, `bcdDFUVersion = 0x0110`, alt setting 0, `wTransferSize = 64`.
- Атрибуты: CanDnld | CanUpload | ManifestTolerant.
- Плоский DFU: `dfu-util` нумерует блоки данных с 0,
  адрес = `0x08004000 + block * 64`.
- Область записи: только `0x08004000..0x0800FBFF` (приложение).
  Bootloader и страница настроек не перезаписываются.
- После манифеста загрузчик сбрасывает магию и перезагружается;
  при валидном приложении оно стартует само.

```
dfu-util -l
dfu-util -a 0 -D build/bridge/bridge.bin
```

## i2c-tiny-usb (режим tiny)

Реализован реальный протокол ядрового драйвера
`drivers/i2c/busses/i2c-tiny-usb.c` (проверено по linux master на
2026-12): vendor control requests, VID:PID `0403:C631`,
один интерфейс класса 0xFF без конечных точек.

| bRequest | Имя | Направление | wValue | wIndex | Данные |
|----------|-----|-------------|--------|--------|--------|
| 0 | CMD_ECHO | IN | эхо | — | 2 байта |
| 1 | CMD_GET_FUNC | IN | — | — | 4 байта LE (functionality) |
| 2 | CMD_SET_DELAY | OUT | задержка, мкс | — | 0 байт |
| 3 | CMD_GET_STATUS | IN | — | — | 1 байт: 0 idle, 1 ACK, 2 NAK |
| 4..7 | CMD_I2C_IO | IN/OUT | флаги `I2C_M_*` | адрес | данные |

Биты bRequest: 0 = BEGIN (START), 1 = END (STOP). Скорость фиксирована
100 кГц; `CMD_SET_DELAY` принимается и игнорируется.

> Отличие от первоначального плана: в плане предполагался CDC + ASCII
> `w`/`r` и VID:PID `04D8:0FC8`, но современный (и исторический) драйвер
> ядра так не работает. Реализован фактический протокол драйвера.