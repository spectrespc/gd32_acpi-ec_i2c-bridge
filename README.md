# GD32E103C8T6: USB DFU bootloader + USB↔I2C мост

Прошивка для GD32E103C8T6 (Cortex-M4F, 120 МГц, 64 КиБ flash, 20 КиБ SRAM):
собственный USB DFU-загрузчик и приложение-мост USB↔I2C с двумя режимами
совместимости. Рассчитана на отладку/прошивку через SWD (ST-Link/DAPLink) и
штатный `dfu-util`.

## Аппаратная часть

| Сигнал | Пин | Примечание |
|--------|-----|------------|
| USB DM | PA11 | AF push-pull, внутренний pull-up DP управляется USBFS |
| USB DP | PA12 | AF push-pull |
| I2C1 SCL | PB10 | AF open-drain, **нужны внешние подтяжки** |
| I2C1 SDA | PB11 | AF open-drain, **нужны внешние подтяжки** |
| WS2812B | PA6 | data, 3–4 светодиода, 3.3 В |
| PWM подсветки | PA7 | TIMER13_CH0, ~252 Гц, активный высокий |
| AP5 5 В | PB12 | питание 5 В адаптера; включается при старте |
| Индикатор | PA9 | активный высокий; BL 100 мс, app 500 мс |
| LTE RESET | PB2 | активный высокий, импульс 200 мс |
| LTE POWER | PC13 | активный высокий, по умолчанию выключен |
| NTC 10k | PB1 | ADC0 канал 9, 12 бит, делитель 10k |
| HXTAL | OSC_IN/OSC_OUT | 24 МГц (`HXTAL_HZ=24000000`, см. ниже) |

В режиме AF open-drain внутренние pull-up чипа недоступны, поэтому подтяжки
шины I2C обязательны (обычно 4.7 кОм к 3.3 В). Внешний кварц 24 МГц
используется для PLL: `24 / 6 × 10 / 10 = 4 МГц`, затем `× 30 = 120 МГц`;
SYSCLK 120 МГц, APB1 60 МГц, USB = PLL/2.5 = 48 МГц.

Частота кварца задаётся в Makefile: `make HXTAL_HZ=24000000` (по умолчанию).
Поддерживаются 8, 24 и 25 МГц; для другой частоты нужно добавить ветку
в `common/system_gd32e10x.c`.

## Архитектура

```
                    +---------------------------+
   USB host ------> |  Bootloader (16 КиБ)      |
   (DFU 1.1)        |  0x08000000..0x08003FFF   |
                    |  USB DFU, flash app only  |
                    +------------+--------------+
                                 | jump (SP/Reset_Handler)
                    +------------v--------------+
   USB host ------> |  Bridge app (47 КиБ)      |
   CDC / tiny /     |  0x08004000..0x0800FBFF   |
   CP2112 HID       |   I2C1 master PB10/PB11   |
                    +---------------------------+
                                 |
                    +------------v--------------+
                    | settings (1 КиБ)          |
                    | 0x0800FC00..0x0800FFFF    |
                    +---------------------------+
```

Раскладка flash (страница 1 КиБ):

| Область | Адрес | Размер |
|---------|-------|--------|
| Bootloader | `0x08000000` | 16 КиБ |
| Приложение | `0x08004000` | 47 КиБ |
| Настройки | `0x0800FC00` | 1 КиБ |

Слот `0x20004FF0..0x20004FFF` (16 байт в конце SRAM) не занимается линкером
и переживает программный сброс:

- `0x20004FF0 = 0x44465531` (`BOOT_MAGIC`) — приложение просит DFU;
- `0x20004FF0 = 0x4D4F4431` (`MODE_MAGIC`), `0x20004FF4 = mode` — приложение
  просит загрузчик передать новый режим моста.

### Логика входа в DFU

Загрузчик остаётся в DFU, если:

1. в слоте стоит `BOOT_MAGIC` (команда `gd_i2c.py boot`);
2. таблица векторов приложения невалидна (SP/Reset_Handler вне диапазонов);
3. в `settings_t` установлен `hold_in_dfu`.

Иначе после включения USB даётся окно **3 с**: если хост прислал хотя бы один
DFU-запрос (`dfu-util -l`/`-D`), загрузчик остаётся в DFU, иначе прыгает в
приложение. При `MODE_MAGIC` окно пропускается — переключение режима
происходит сразу.

После успешного манифеста загрузчик снимает `hold_in_dfu`, очищает магию и
перезагружается; валидное приложение стартует само.

## Сборка

Зависимости: `arm-none-eabi-gcc` (newlib), `make`, `python3`.
SDK подключён сабмодулем:

```sh
git submodule update --init --recursive
```

```sh
make                        # bootloader + bridge (HXTAL 24 МГц)
make HXTAL_HZ=8000000       # вариант платы с 8 МГц
make size       # размеры
make clean
```

Артефакты:

```
build/bootloader/bootloader.{elf,bin,hex}
build/bridge/bridge.{elf,bin,hex}
```

Сборка идёт с `-Wall -Wextra -Werror`; для загрузчика проверяется бюджет
16 КиБ (предупреждение при превышении). Текущие размеры: BL ≈ 9.9 КиБ,
app ≈ 19.8 КиБ flash / ≈ 3.8 КиБ RAM.

## Первая прошивка (SWD)

1. Подключить ST-Link/DAPLink: SWDIO, SWCLK, GND, 3.3 В (и NRST по желанию).
2. Собрать: `make`.
3. Прошить загрузчик (используется `.bin` с явным адресом: OpenOCD 0.12
   может записать ELF как raw-файл из-за file offset 0x10000):

```sh
make flash-bl                                      # ST-Link
make OPENOCD_CFG=configs/openocd-cmsisdap.cfg flash-bl   # DAPLink
```

4. Проверить: `dfu-util -l` должен показать `28e9:0004` (GD32E103 DFU BL).
   Если доступ запрещён, установить udev-правило:

```sh
sudo cp configs/99-gd32-dfu.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

5. Прошить приложение:

```sh
dfu-util -a 0 -D build/bridge/bridge.bin
```

   `dfu-util` может предупредить про отсутствие DFU-суффикса — это нормально
   для `.bin`. После манифеста загрузчик ждёт 1.5 с (чтобы `dfu-util`
   успел дочитать статус), затем перезагружается и через 3 с стартует app.

   Альтернатива без DFU — прошить приложение напрямую по SWD:

```sh
make OPENOCD_CFG=configs/openocd-cmsisdap.cfg flash-app-swd
```

6. Переподключить USB: устройство должно появиться как CDC ACM
   (`ls /dev/ttyACM*`). Если приложение не запускается — см. раздел
   «Восстановление».

## Работа с мостом

pyserial не обязателен: на Linux CLI использует встроенный termios/select
(`RawTty`). Для не-Linux/удобства можно поставить pyserial:

```sh
pip install pyserial
```

```sh
python3 tools/gd_i2c.py info
python3 tools/gd_i2c.py scan
python3 tools/gd_i2c.py read 0x50 4
python3 tools/gd_i2c.py write 0x50 00 aa bb
python3 tools/gd_i2c.py wread 0x50 00 2      # записать 0x00, прочитать 2 байта
python3 tools/gd_i2c.py speed 400
python3 tools/gd_i2c.py boot                  # перезагрузка в DFU
```

SMBus-транзакции (PEC — флаг `--pec`):

```sh
python3 tools/gd_i2c.py smbus quick 0x50
python3 tools/gd_i2c.py smbus send-byte 0x50 0x42
python3 tools/gd_i2c.py smbus receive-byte 0x50
python3 tools/gd_i2c.py smbus write-byte 0x50 0x10 0xab
python3 tools/gd_i2c.py smbus read-byte 0x50 0x10
python3 tools/gd_i2c.py smbus write-word 0x50 0x20 0x1234
python3 tools/gd_i2c.py smbus read-word 0x50 0x20
python3 tools/gd_i2c.py smbus block-write 0x50 0x30 "01 02 03"
python3 tools/gd_i2c.py smbus block-read 0x50 0x30
python3 tools/gd_i2c.py smbus --pec read-byte 0x50 0x10
```

`--port` выбирает порт (по умолчанию первый `/dev/ttyACM*`).
`read/write/wread --pec` включает SMBus PEC.

Полные таблицы кадров — в [docs/usb-protocols.md](docs/usb-protocols.md).

### Режимы и режим по умолчанию

**По умолчанию устройство стартует в режиме CP2112** (HID `10c4:ea90`).
Старые настройки (магия v1) считаются невалидными и сбрасываются на CP2112.

Переключение:

```sh
# из custom (CDC):
python3 tools/gd_i2c.py mode custom
python3 tools/gd_i2c.py mode tiny [--persist]
python3 tools/gd_i2c.py mode cp2112 [--persist]

# из CP2112/tiny, где CDC отсутствует — через регистр 0x0C:
i2cset -y N 0x30 0x0C 0x80   # persistent custom
i2cset -y N 0x30 0x0C 0x00   # custom до сброса
i2cset -y N 0x30 0x0C 0x82   # persistent CP2112
```

`0x0C`: младшие 2 бита — режим (0 custom, 1 tiny, 2 cp2112), бит 7 —
сохранить в настройках. Запись перезагружает устройство.

Аварийное переключение без USB (только SWD):

```sh
make OPENOCD_CFG=configs/openocd-cmsisdap.cfg mode-custom-swd
make OPENOCD_CFG=configs/openocd-cmsisdap.cfg mode-cp2112-swd
```

### Режим i2c-tiny-usb

```sh
python3 tools/gd_i2c.py mode tiny              # до перезагрузки
python3 tools/gd_i2c.py mode tiny --persist    # записать в settings
python3 tools/gd_i2c.py mode cp2112            # режим CP2112
```

После перезагрузки устройство выходит как `0403:c631`, ядро загружает
`i2c-tiny-usb`:

```sh
modprobe i2c-tiny-usb
i2cdetect -l
i2cdetect -y 1
i2cget -y 1 0x50 0x00
```

Скорость в этом режиме фиксирована 100 кГц (как в эталонной прошивке
Till Harbaum); `CMD_SET_DELAY` принимается и игнорируется.

SMBus в этом режиме эмулирует само ядро (`I2C_FUNC_SMBUS_EMUL`):
`i2cget/i2cset` с SMBus-операциями работают через те же `/dev/i2c-N`.

**Важно:** `--persist` для tiny не имеет обратного пути через USB (CDC в этом
режиме отсутствует). Возврат:

- без `--persist` — достаточно отключить/подключить питание;
- с `--persist` — стереть страницу настроек/перепрошить через SWD
  (`openocd ... -c "flash erase_sector 0 63 63 exit"` или полная прошивка).

### Виртуальные I2C-устройства: WS2812B и подсветка

Пины PA6 (лента WS2812B, 3–4 шт.) и PA7 (PWM-подсветка, TIMER13_CH0)
доступны как **одно виртуальное I2C-устройство на адресе `0x30`**
(меняется константой `VIRT_I2C_ADDR` в `bridge/virtual_i2c.h`). Остальные
адреса проходят на реальную шину I2C1.

Запись: `[reg, data...]`, чтение: записать `reg`, затем читать N байт.

| Регистр | Доступ | Назначение |
|---------|--------|------------|
| `0x00` | RO | ID = `0x57` |
| `0x01` | RO | версия = `0x01` |
| `0x02` | RO | число LED = 4 |
| `0x03` | RW | общая яркость 0..255 |
| `0x04` | WO | `1` — принудительно обновить ленту |
| `0x05` | RW | подсветка 0..255 (PWM PA7) |
| `0x06` | RO | частота PWM, кГц (=1) |
| `0x07` | RO | статус (=0) |
| `0x08` | WO | `1` — импульс сброса LTE (PB2, 100 мс) |
| `0x09` | RW | питание LTE: 0/1 (PC13) |
| `0x0A..0x0B` | RO | сырой ADC NTC (u16 LE, 0..4095) |
| `0x0C` | WO | режим: 0/1/2, бит 7 = persist, затем reset |
| `0x0D` | WO | `1` — перезагрузка в DFU |
| `0x0E` | RO | фактический уровень PB2 (1 = reset) |
| `0x0F` | RO | фактический уровень PC13 (питание LTE) |
| `0x1C` | RW | прямой уровень PC13 (диагностика) |
| `0x1D` | RW | прямой уровень PB2 (диагностика) |
| `0x1E` | RW | PB12 / AP5, питание 5 В (1 = вкл) |
| `0x10..0x1B` | RW | 4 × (G,R,B) для WS2812B |

Обновление ленты выполняется автоматически после записи LED-регистров или
яркости; `COMMIT=1` форсирует его. Подсветка применяется сразу при записи
`0x05`.

```sh
python3 tools/gd_i2c.py led 0x30 ff0000 00ff00 0000ff --brightness 200
python3 tools/gd_i2c.py backlight 0x30 70
python3 tools/gd_i2c.py wread 0x30 10 12     # прочитать GRB всех LED
```

Через CP2112/ядро (после включения USB host):

```sh
# 4 LED: G,R,B на каждый (пример: красный, зелёный, синий, белый)
i2ctransfer -y N w13@0x30 0x10 \
    0x00 0xff 0x00  0xff 0x00 0x00  0x00 0x00 0xff  0xff 0xff 0xff
i2ctransfer -y N w2@0x30 0x05 0x80      # подсветка 50%
i2ctransfer -y N w1@0x30 0x03 r1@0x30   # прочитать яркость
```

Ограничения: PEC для виртуальных адресов не поддерживается; SMBus
block-read отдаёт 8 байт для `0x00` и 12 для `0x10`; обновление ленты
занимает ~120 мкс с запрещёнными прерываниями. Для ленты на 5 В нужен
уровневый сдвиг данных (3.3 В может быть ниже VIH) и общий GND.

### Индикатор, LTE и термодатчик

- **PA9** — светодиод работы: загрузчик мигает с периодом 100 мс
  (~5 Гц), приложение — 500 мс (~1 Гц). Активный высокий уровень.
- **PB2** — `RESET` LTE-модема: активный высокий уровень; в покое `0`,
  запись `1` в регистр `0x08` даёт импульс `1` 200 мс, затем `0`.
- **PC13** — включение питания LTE: регистр `0x09`, `1` = включено;
  при старте выключено. При активном низком уровне инвертировать
  `LTE_POWER_ACTIVE_HIGH` в `bridge/board_io.c`.
- **PB1** — NTC 10k на ADC0 (канал 9): регистры `0x0A/0x0B` отдают
  сырой 12-битный код, обновление 4 раза в секунду.

```sh
python3 tools/gd_i2c.py lte 0x30 on
python3 tools/gd_i2c.py lte 0x30 reset
python3 tools/gd_i2c.py lte 0x30 status
python3 tools/gd_i2c.py temp 0x30                 # 10k NTC к GND, B=3950
python3 tools/gd_i2c.py temp 0x30 --ntc-top       # NTC к VCC
python3 tools/gd_i2c.py temp 0x30 --beta 3435 --r25 10000 --rseries 10000
```

Расчёт температуры (`temp`) предполагает NTC между ADC и GND и резистор
10k к 3.3 В; для обратного включения есть `--ntc-top`. Параметры
`--beta/--r25/--rseries` подбираются под конкретный датчик.

### Режим CP2112

```sh
python3 tools/gd_i2c.py mode cp2112
```

После перезагрузки устройство выходит как `10c4:ea90` (HID), ядро
загружает `hid-cp2112`:

```sh
modprobe hid-cp2112
dmesg | tail          # "Part Number: 0x0C Device Version: 0x02"
i2cdetect -l          # CP2112 SMBus Bridge on hidrawN
i2cdetect -y -r N     # CP2112 не умеет SMBus Quick: -y без -r пропускает часть адресов
i2cget -y N 0x30 0x00
```

`i2cdetect -y` в auto-режиме использует SMBus Quick Write для большинства
адресов; CP2112 (и оригинальный, и наш) его не поддерживает, поэтому такие
адреса пропускаются. Полный перебор — `i2cdetect -y -r N`.

Скорость `-r` зависит от подтяжек PB10/PB11: без внешних 4.7 кОм каждый
отсутствующий адрес упирается в 100-мс таймаут I2C (~11 с на весь
диапазон). С подтяжками NACK приходит быстро; виртуальный `0x30` не
использует физическую шину и отвечает сразу.

Реализованы SMBus/I2C-транзакции CP2112 (read, write, write-read,
transfer status, force read) и служебные feature-отчёты, необходимые
драйверу. GPIO-пины, строки PROM и OTP — заглушки: реальные GPIO не
эмулируются. Скорость задаётся драйвером через feature report `0x06`.

Возврат в custom: one-shot — переподключить питание/сброс; для
`--persist` — `i2cset -y N 0x30 0x0C 0x80` или `make ... mode-custom-swd`.

### Совместимость с ядром: отличие от первоначального плана

План предполагал CDC + ASCII-протокол `w`/`r` и VID:PID `04D8:0FC8`. Проверка
по `drivers/i2c/busses/i2c-tiny-usb.c` (linux master) показала, что драйвер:

- работает через **vendor control requests** (`CMD_ECHO/GET_FUNC/SET_DELAY/
  GET_STATUS/I2C_IO`), а не через CDC;
- привязан к VID:PID `0403:C631` и `1C40:0534`;
- не использует строку `I2C-TINY-USB`.

Поэтому compat-режим реализован как отдельная USB-личность с реальным
протоколом драйвера. Это единственный способ получить `/dev/i2c-N` и
`i2cdetect` без патча ядра. В custom-режиме VID:PID оставлен из плана
(`04D8:0FC8`).

## Ядро Luckfox Pico (RV1106, Linux 5.10.160)

Проверено по дереву `../luckfox-pico-OKO/sysdrv/source/kernel`.
Исходники `hid-cp2112.c` и `i2c-tiny-usb.c` в нём есть, но **текущий
собранный конфиг** (`sysdrv/source/objs_kernel/.config`) не поддерживает
мост как USB-устройство:

| Опция | Собранный `.config` |
|-------|---------------------|
| `CONFIG_USB` | **не задана** (`# CONFIG_USB is not set`) |
| `CONFIG_USB_DWC3` | `=m`, при этом `CONFIG_USB_DWC3_GADGET=y` |
| `CONFIG_USB_HID` | отсутствует (зависит от `CONFIG_USB`) |
| `CONFIG_HIDRAW` | `# CONFIG_HIDRAW is not set` |
| `CONFIG_HID_CP2112` | отсутствует |
| `CONFIG_I2C_TINY_USB` | отсутствует |
| `CONFIG_USB_ACM` | отсутствует |

То есть в текущем образе нет USB host-стека (порт работает только как
device/gadget: RNDIS, ADB и т.п.), поэтому **CP2112, i2c-tiny-usb и custom
CDC сейчас работать не будут**. `CONFIG_I2C_CHARDEV=y` и `CONFIG_HID=y`
есть, но без USB host и HIDRAW этого недостаточно.

Заметьте: `arch/arm/configs/luckfox_rv1106_linux_defconfig` содержит
`CONFIG_USB=y`, но собранный `.config` отличается — ориентироваться нужно
на фактический `.config`/`/proc/config.gz`.

### Как включить

Фрагмент [configs/luckfox-kernel-usb-i2c.config](configs/luckfox-kernel-usb-i2c.config)
включает USB host/dual-role, HID/HIDRAW, `hid-cp2112`, `i2c-tiny-usb` и
`cdc_acm`:

```sh
# 1) фрагмент должен лежать в arch/arm/configs/ целевого дерева:
cp <путь>/configs/luckfox-kernel-usb-i2c.config \
   luckfox-pico-OKO/sysdrv/source/kernel/arch/arm/configs/

# 2) добавить имя фрагмента к существующему списку в BoardConfig-*.mk:
export RK_KERNEL_DEFCONFIG_FRAGMENT="rv1106-bt.config luckfox-kernel-usb-i2c.config"

# либо вручную дописать его в defconfig (сборка делает mrproper и
# заново применяет defconfig + фрагменты):
cat <путь>/configs/luckfox-kernel-usb-i2c.config \
    >> luckfox-pico-OKO/sysdrv/source/kernel/arch/arm/configs/luckfox_rv1106_linux_defconfig
```

После пересборки проверить:

```sh
zcat /proc/config.gz | grep -E "CONFIG_USB=|HID_CP2112|I2C_TINY_USB|USB_ACM|DWC3"
modprobe hid-cp2112      # если собрано модулем; иначе драйвер встроен
i2cdetect -l
lsusb                    # 10c4:ea90 (CP2112) или 0403:c631 (tiny)
```

### USB host на плате

В DTS `usbdrd_dwc3` стоит `dr_mode = "otg"` и `extcon = <&u2phy>`.
Для работы в host-режиме:

- выбрать `CONFIG_USB_DWC3_DUAL_ROLE=y` (или `HOST` в host-only сборке);
- если OTG не переключается (нет ID/CC), принудительно выставить
  `dr_mode = "host"` в board-DTS;
- подать 5 В на подключённое устройство через powered hub — Luckfox Pico
  обычно не выдаёт VBUS на этот порт;
- помнить, что в host-режиме USB-gadget (RNDIS/ADB) на этом порту
  недоступен.

## Протокол (кратко)

```
REQ : A5 <len> <cmd> [payload]
RESP: 5A <len> <status> [payload]
```

`len` — число байт после поля длины. Статусы: `00` OK, `01` NACK,
`02` TIMEOUT, `03` ARB_LOST, `04` PARAM, `05` BUSY.
Таймаут I2C-транзакции — 100 мс, после него выдаётся STOP.
Команда `0x09` SMBUS выполняет Quick/Send/Receive/Byte/Word/Block/
Process Call и Block Process Call с опциональным PEC (CRC-8 0x07),
подробности — в `docs/usb-protocols.md`.

## Надёжность и восстановление

- Загрузчик **никогда** не пишет в собственные 16 КиБ и в страницу настроек:
  DFU-адреса вне `0x08004000..0x0800FBFF` отклоняются.
- Стирание страниц приложения ленивое: страница стирается при первой записи
  в неё, поэтому прерванная прошивка не портит загрузчик.
- «Окирпичивание» приложения не блокирует DFU: невалидная таблица векторов
  удерживает загрузчик в DFU.
- Аппаратное восстановление: ROM ISP GD32E103 по USART0 (BOOT0 = 1) —
  минимальная прошивка загрузчика/приложения.
- `hold_in_dfu` автоматически снимается после успешной DFU-прошивки.

## Обновление из BusyBox (без dfu-util/libusb)

В репозитории есть `tools/gd32_dfu.c` — минимальный DFU-клиент на
Linux usbfs (`/dev/bus/usb`) и `i2c-dev`. Сторонние библиотеки не нужны.

Сборка:

```sh
make gd32_dfu-host          # для текущего ПК
make gd32_dfu-arm CROSS_ARM=/path/to/arm-rockchip830-linux-uclibcgnueabihf-
```

Статический бинарник положить в rootfs Luckfox (например,
`/usr/bin/gd32_dfu`). Использование:

```sh
gd32_dfu flash /tmp/bridge.bin   # триггер DFU через CP2112 reg 0x0D
gd32_dfu info
```

Что делает `flash`: находит i2c-адаптер CP2112, пишет виртуальный регистр
`0x0D = 1`, ждёт `28e9:0004`, скачивает образ блоками по 64 байта,
проверяет UPLOAD-чтением, выполняет манифест. После сброса устройство
возвращается в CP2112. `--no-trigger` — если уже в DFU; `--no-verify` —
без обратного чтения.

Требования: включённый USB host и `hid-cp2112` на Luckfox, root (или udev
для `/dev/bus/usb` и `/dev/i2c-*`). Если устройство в custom/tiny, сначала
переключить в CP2112 (или вручную войти в DFU, затем `--no-trigger`).

## Проверено на железе (2026-12-02)

- DAPLink `d6e7:3507` (CMSIS-DAP v2), цель GD32E103 определяется как
  Cortex-M4, device id `0x17120410`; OpenOCD пишет «flash size 128 KiB»
  (у C8T6 64 КиБ, но образы укладываются и страница настроек не затрагивается).
- DFU: `28e9:0004`, `dfu-util 0.11` прошивает 20320 байт, выводит `Done!`
  (exit 0); после сброса устройство появляется как `04d8:0fc8`.
- `gd_i2c.py info`: firmware 0.6.0, bootloader 0.1.0, custom, 100 кГц
  (после переключения из CP2112 через `0x0C`).
- Дамп регистров `0x00..0x0F`: `57 01 04 ff 00 00 01 00 00 00 ...` (ID,
  версия, 4 LED, яркость, PWM, сырой ADC).
- `led`, `backlight`, `lte on/off/status/reset`, `temp` выполняются без ошибок.
- NTC (10k к GND, 10k к 3.3 В) стабильно даёт ADC ≈ 1403–1459
  (≈ 39–40 °C по B=3950 на момент проверки); при другой схеме использовать
  `--ntc-top` и калибровку.
- PA9 (быстро/медленно) и фактический уровень PB2/PC13 проверяются
  визуально/мультиметром; логическое состояние LTE читается через регистр.
- Скорости: `speed 400`/`speed 100` применяются и читаются в INFO; реальная
  шина I2C1 без подключённых slave-устройств (scan 0x08..0x2F и 0x61..0x77
  пуст), поэтому тайминги 400 кГц осциллографом не измерялись.
- **i2c-tiny-usb**: после `mode tiny` — `0403:c631`, драйвер `i2c-tiny-usb`,
  адаптер `i2c-18`; `i2cdetect -y 18` показывает один адрес `0x30`,
  `i2cget 0x30 0x00` → `0x57`, `i2cset 0x30 0x05 0x40` и обратное
  чтение работают.
- **CP2112**: `10c4:ea90`, `hid-cp2112`, `Part Number 0x0C / Device
  Version 0x02`, адаптер `i2c-18`; `i2cget 0x30 0x00` → `0x57`,
  `i2ctransfer` пишет GRB, читает термодатчик и управляет LTE. Без команды
  SMBus Quick `i2cdetect` пропускает часть адресов — это нормально для
  CP2112.
- `gd32_dfu flash` (usbfs, без libusb) проверен: триггер через reg 0x0D,
  download 20572 Б, verify 322 блоков, манифест, возврат в CP2112.
- LTE: PB2 в покое `0`; после `0x08=1` уходит в `1` и через 200 мс
  возвращается в `0`; PC13 переключается `0 → 1` (питание). Модем
  `1e0e:9001` (SIM7906) появляется на USB при PC13=1/PB2=0.
  На этом USB-хосте сам модем не появляется — проверены только линии.
- NTC: 8 отсчётов при выключенном модеме — ADC `1359..1363` (≈41.6 °C
  при NTC к GND, 10k/B3950). После включения модема — стабильно
  `0x04E7` (1255), то есть ≈44.7 °C: датчик реагирует на нагрев модема,
  что согласуется с подключением NTC к GND. Для точности проверить
  эталонным термометром/подобрать B и R25.
- Возврат из tiny/CP2112 в custom без `--persist`: сброс через SWD
  (`openocd ... -c "reset run"`) или переподключение питания.

## Проверка на железе (чеклист)

Автоматически в этом окружении проверяются только сборка и хостовые тесты;
перечисленное ниже требует платы:

- [ ] `openocd ... program bootloader.elf verify reset exit` — без ошибок;
- [ ] `dfu-util -l` видит `28e9:0004`, строка `GD32E103 DFU BL`;
- [ ] `dfu-util -a 0 -D build/bridge/bridge.bin` завершается `Done!`;
- [ ] после переподключения появляется `/dev/ttyACM*` (`04d8:0fc8`);
- [ ] `gd_i2c.py info` возвращает `0.1.0`, режим `custom`, 100 кГц;
- [ ] `scan` находит подключённое устройство, `read`/`write`/`wread` работают;
- [ ] `speed 400` меняет скорость (проверить осциллографом/логическим анализатором);
- [ ] `boot` переводит в DFU, повторная прошивка проходит;
- [ ] `mode tiny` → `i2cdetect -y N` показывает устройства;
- [ ] `mode cp2112` → `lsusb` показывает `10c4:ea90`, загружен `hid-cp2112`;
- [ ] `gd_i2c.py led 0x30 ff0000` зажигает первый WS2812B красным;
- [ ] `gd_i2c.py backlight 0x30 50` меняет яркость подсветки;
- [ ] PA9 мигает быстро в DFU и медленно в приложении;
- [ ] `lte on/off/reset` управляет PC13/PB2, `lte status` читает состояние;
- [ ] `temp 0x30` показывает правдоподобную температуру (проверить с эталоном);
- [ ] в `dmesg` версия CP2112 `0x02`, `i2cdetect -y N` видит шину;
- [ ] power-cycle возвращает custom после one-shot `mode tiny`;
- [ ] прерывание питания во время DFU не ломает загрузчик.

## Известные ограничения и риски

- **Подтяжки I2C** обязательны: в AF open-drain внутренние pull-up недоступны.
- **I2C реализован на опросе флагов с таймаутами DWT**, а не на прерываниях
  `I2C1_EV/ER`. Clock stretching при этом обрабатывается корректно (мастер
  ждёт освобождения SCL), а опрос исключает взаимные блокировки USB ISR и
  I2C-состояния, которое невозможно проверить без стенда. Это осознанное
  отличие от плана.
- DFU-нумерация блоков адаптирована под plain `dfu-util` (блоки с 0), а не
  под DfuSe (блок 0 — команда). `bcdDFUVersion = 0x0110`, поэтому `dfu-util`
  не включает DfuSe-режим. `-s`/DfuSe-адреса не поддерживаются.
- Режимы tiny/cp2112 с `--persist` требуют SWD для возврата (см. выше).
- CP2112-режим эмулирует SMBus/I2C и минимум служебных отчётов; GPIO,
  строки PROM и OTP — заглушки.
- Виртуальное устройство занимает один адрес `0x30`; PEC для него не
  поддержан. Остальные адреса доступны реальной шине.
- Тайминги WS2812B скопированы из старой GD32-прошивки `_Soft.zip`
  (`set_color_3`: bit1 14/5, bit0 7/13); data — PA6, подсветка —
  PA7/TIMER13_CH0, 5 В — PB12/AP5 (включается при старте, регистр `0x1E`).
- Полярности LED/LTE и схема NTC предполагаются по умолчанию; при другой
  разводке инвертировать в `common/status_led.c` / `bridge/board_io.c`
  и использовать `--ntc-top`.
- PC13 имеет ограниченную нагрузочную способность — для питания модема
  нужен внешний ключ.
- `cppcheck` в окружении отсутствует; `make lint` сообщает об этом.
- Хостовые тесты используют stdlib `unittest` (pytest в окружении не
  установлен): `make test`.

## Структура репозитория

```
Makefile, VERSION, README.md, CHANGELOG.md
lib/GD32Firmware/          сабмодуль CommunityGD32Cores (зафиксирован SHA)
ldscripts/                 gd32e103_bl.ld, gd32e103_app.ld
common/                    clock, time, fmc, settings, magic, startup, USB glue
bootloader/                main, flash_if, dfu_core (vendored, изменён)
bridge/                    main, cdc_acm_core (vendored), usb_tiny, usb_cp2112,
                           i2c_engine, protocol, smbus, virtual_i2c, led_strip, backlight
tools/                     gd_i2c.py, gd32_dfu.c, tests/
configs/                   OpenOCD ST-Link / CMSIS-DAP
docs/usb-protocols.md      таблицы протоколов
```

## English summary

GD32E103C8T6 firmware with a custom USB DFU 1.1 bootloader (plain DFU,
`28e9:0004`) and a CDC-ACM USB↔I2C bridge (`04d8:0fc8`) plus an
i2c-tiny-usb-compatible vendor personality (`0403:c631`, stock Linux driver).
Build with `make`, flash the bootloader over SWD/OpenOCD, then use
`dfu-util -a 0 -D build/bridge/bridge.bin`. Host CLI: `tools/gd_i2c.py`.
Tests: `make test` (stdlib unittest, mock device). SMBus 2.0 transactions (byte/word/block/process call, PEC) are available via
custom command `0x09` and the `gd_i2c.py smbus` CLI. Virtual I2C devices at
`0x30` drive a 3–4 LED WS2812B strip (PA6) and a PWM backlight (PA7);
use `gd_i2c.py led` / `backlight`. The same virtual device exposes LTE
reset/power (PB2/PC13) and a 10k NTC reading (PB1, ADC); PA9 blinks fast in
the bootloader and slowly in the application. A CP2112-compatible HID
personality (`10c4:ea90`) is available via `gd_i2c.py mode cp2112` and works
with the stock Linux `hid-cp2112` driver (I2C/SMBus; GPIO is stubbed).
Note: the stock Luckfox Pico RV1106 image has USB host disabled; use
`configs/luckfox-kernel-usb-i2c.config` and rebuild the kernel. Deviations from the
original plan: the real kernel i2c-tiny-usb protocol is control-transfer
based (not CDC ASCII), plain DFU block numbering is used, and the I2C master
polls flags with DWT timeouts instead of using interrupts. See
`docs/usb-protocols.md` and `CHANGELOG.md`.