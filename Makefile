# GD32E103C8T6: USB DFU bootloader + USB<->I2C bridge
#
# Цели:
#   make all          — bootloader + bridge
#   make bootloader   — только загрузчик
#   make bridge       — только приложение
#   make size         — размеры образов
#   make clean
#   make flash-bl     — прошивка загрузчика через OpenOCD/SWD
#   make flash-app    — прошивка приложения через dfu-util
#   make test         — тесты протокола на хосте (stdlib unittest)
#   make lint         — cppcheck, если установлен

CROSS   ?= arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size
NM      := $(CROSS)nm

# Частота внешнего кварца. Поддерживаются 8/24/25 МГц (PLL → 120 МГц,
# USB = PLL/2.5 = 48 МГц). По умолчанию плата с 24 МГц.
HXTAL_HZ ?= 24000000

VERSION      := $(shell cat VERSION)
VERSION_MAJ  := $(word 1,$(subst ., ,$(VERSION)))
VERSION_MIN  := $(word 2,$(subst ., ,$(VERSION)))
VERSION_PAT  := $(word 3,$(subst ., ,$(VERSION)))

BUILD := build
SDK   := lib/GD32Firmware/GD32E10x
PERIPH := $(SDK)/GD32E10x_standard_peripheral
CMSIS  := $(SDK)/CMSIS
USB    := $(SDK)/GD32E10x_usbfs_library

INCLUDES := \
	-Icommon \
	-Ibootloader \
	-Ibridge \
	-I$(CMSIS) \
	-I$(CMSIS)/GD/GD32E10x/Include \
	-I$(PERIPH)/Include \
	-I$(USB)/driver/Include \
	-I$(USB)/device/core/Include \
	-I$(USB)/ustd/common \
	-I$(USB)/ustd/class/cdc \
	-I$(USB)/ustd/class/hid \
	-I$(USB)/device/class/cdc/Include \
	-I$(USB)/device/class/dfu/Include

DEFS := \
	-DHXTAL_VALUE=$(HXTAL_HZ) \
	-DFW_VERSION_STRING=\"$(VERSION)\" \
	-DFW_VERSION_MAJOR=$(VERSION_MAJ) \
	-DFW_VERSION_MINOR=$(VERSION_MIN) \
	-DFW_VERSION_PATCH=$(VERSION_PAT)

ifeq ($(HXTAL_HZ),8000000)
DEFS += -DHXTAL_VALUE_8M=8000000
else ifeq ($(HXTAL_HZ),24000000)
DEFS += -DHXTAL_VALUE_24M=24000000
else ifeq ($(HXTAL_HZ),25000000)
DEFS += -DHXTAL_VALUE_25M=25000000
else
$(error HXTAL_HZ=$(HXTAL_HZ) не поддерживается: используйте 8000000, 24000000 или 25000000)
endif

COMMON_FLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
CFLAGS  := $(COMMON_FLAGS) -Os -std=gnu11 -ffunction-sections -fdata-sections \
           -Wall -Wextra -Werror -Wno-unused-parameter $(DEFS) $(INCLUDES)
ASFLAGS := $(COMMON_FLAGS) -x assembler-with-cpp
LDFLAGS := $(COMMON_FLAGS) -nostartfiles -specs=nosys.specs \
           -Wl,--gc-sections -Wl,--wrap=usbd_vendor_request \
           -Wl,--print-memory-usage

PERIPH_COMMON := \
	$(PERIPH)/Source/gd32e10x_rcu.c \
	$(PERIPH)/Source/gd32e10x_gpio.c \
	$(PERIPH)/Source/gd32e10x_fmc.c \
	$(PERIPH)/Source/gd32e10x_misc.c \
	$(PERIPH)/Source/gd32e10x_pmu.c

USB_CORE := \
	$(USB)/driver/Source/drv_usb_core.c \
	$(USB)/driver/Source/drv_usb_dev.c \
	$(USB)/driver/Source/drv_usbd_int.c \
	$(USB)/device/core/Source/usbd_core.c \
	$(USB)/device/core/Source/usbd_enum.c \
	$(USB)/device/core/Source/usbd_transc.c

SYSTEM := \
	common/system_gd32e10x.c \
	common/startup_gd32e10x.S

COMMON_SRC := \
	common/time.c \
	common/clock.c \
	common/boot.c \
	common/fmc.c \
	common/settings.c \
	common/status_led.c \
	common/usbfs-glue.c

BL_SRC := \
	$(SYSTEM) $(PERIPH_COMMON) $(USB_CORE) $(COMMON_SRC) \
	$(USB)/device/class/dfu/Source/dfu_mal.c \
	bootloader/main.c \
	bootloader/flash_if.c \
	bootloader/dfu_core.c

APP_SRC := \
	$(SYSTEM) $(PERIPH_COMMON) \
	$(PERIPH)/Source/gd32e10x_i2c.c \
	$(PERIPH)/Source/gd32e10x_timer.c \
	$(PERIPH)/Source/gd32e10x_adc.c \
	$(USB_CORE) $(COMMON_SRC) \
	bridge/main.c \
	bridge/cdc_acm_core.c \
	bridge/usb_tiny.c \
	bridge/usb_cp2112.c \
	bridge/i2c_engine.c \
	bridge/smbus.c \
	bridge/led_strip.c \
	bridge/backlight.c \
	bridge/board_io.c \
	bridge/virtual_i2c.c \
	bridge/protocol.c

BL_OBJS  := $(patsubst %.c,$(BUILD)/bl/%.o,$(patsubst %.S,$(BUILD)/bl/%.o,$(BL_SRC)))
APP_OBJS := $(patsubst %.c,$(BUILD)/app/%.o,$(patsubst %.S,$(BUILD)/app/%.o,$(APP_SRC)))

BL_ELF  := $(BUILD)/bootloader/bootloader.elf
BL_BIN  := $(BUILD)/bootloader/bootloader.bin
BL_HEX  := $(BUILD)/bootloader/bootloader.hex
APP_ELF := $(BUILD)/bridge/bridge.elf
APP_BIN := $(BUILD)/bridge/bridge.bin
APP_HEX := $(BUILD)/bridge/bridge.hex

BL_LIMIT := 15872

HOSTCC    ?= cc
CROSS_ARM ?= arm-rockchip830-linux-uclibcgnueabihf-

.PHONY: all bootloader bridge size clean flash-bl flash-app flash-app-swd \
        mode-custom-swd mode-cp2112-swd gd32_dfu-host gd32_dfu-arm test lint

all: bootloader bridge

bootloader: $(BL_BIN) $(BL_HEX)
bridge: $(APP_BIN) $(APP_HEX)

$(BUILD)/bl/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/bl/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/app/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/app/%.o: %.S
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS) -MMD -MP -c $< -o $@

$(BL_ELF): $(BL_OBJS) ldscripts/gd32e103_bl.ld
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) -T ldscripts/gd32e103_bl.ld $(BL_OBJS) -o $@
	@sz=$$($(SIZE) $(BL_ELF) | awk 'NR==2 {print $$1 + $$2}'); \
	if [ "$$sz" -gt $$(( $(BL_LIMIT) )) ]; then \
		echo "ОШИБКА: bootloader $$sz байт > предела $(BL_LIMIT) (16 КиБ с запасом)"; \
		exit 1; \
	fi; \
	echo "bootloader: $$sz байт (лимит $(BL_LIMIT) = 0x3E00)"

$(APP_ELF): $(APP_OBJS) ldscripts/gd32e103_app.ld
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) -T ldscripts/gd32e103_app.ld $(APP_OBJS) -o $@

$(BL_BIN): $(BL_ELF)
	$(OBJCOPY) -O binary $< $@

$(BL_HEX): $(BL_ELF)
	$(OBJCOPY) -O ihex $< $@

$(APP_BIN): $(APP_ELF)
	$(OBJCOPY) -O binary $< $@

$(APP_HEX): $(APP_ELF)
	$(OBJCOPY) -O ihex $< $@

size: $(BL_ELF) $(APP_ELF)
	@echo "--- bootloader ---"
	@$(SIZE) $(BL_ELF)
	@echo "--- bridge ---"
	@$(SIZE) $(APP_ELF)

OPENOCD_CFG ?= configs/openocd-stlink.cfg

# Прошивка .bin с явным адресом: OpenOCD 0.12 иначе может записать ELF
# как raw-файл (у наших ELF первый LOAD имеет file offset 0x10000).
flash-bl: bootloader
	openocd -f $(OPENOCD_CFG) \
		-c "program $(BL_BIN) 0x08000000 verify reset exit"

flash-app-swd: bridge
	openocd -f $(OPENOCD_CFG) \
		-c "program $(APP_BIN) 0x08004000 verify reset exit"

# Аварийное переключение режима без CDC (через RAM-слот магии).
mode-custom-swd:
	openocd -f $(OPENOCD_CFG) \
		-c "init; reset halt; mww 0x20004FF0 0x4D4F4431; mww 0x20004FF4 0; resume; exit"

mode-cp2112-swd:
	openocd -f $(OPENOCD_CFG) \
		-c "init; reset halt; mww 0x20004FF0 0x4D4F4431; mww 0x20004FF4 2; resume; exit"

# Плоский DFU: адрес образа задаёт сам загрузчик (APP_BASE_ADDR).
flash-app: bridge
	dfu-util -a 0 -D $(APP_BIN)

gd32_dfu-host: tools/gd32_dfu.c
	@mkdir -p $(BUILD)/tools
	$(HOSTCC) -O2 -Wall -Wextra -o $(BUILD)/tools/gd32_dfu $<

gd32_dfu-arm: tools/gd32_dfu.c
	@mkdir -p $(BUILD)/tools
	$(CROSS_ARM)gcc -static -O2 -Wall -Wextra -o $(BUILD)/tools/gd32_dfu-arm $<

test:
	python3 -m unittest discover -s tools/tests -v

lint:
	@if command -v cppcheck >/dev/null 2>&1; then \
		cppcheck --enable=warning,style --inline-suppr \
			-Icommon -Ibootloader -Ibridge \
			bootloader bridge common; \
	else \
		echo "cppcheck не установлен; статический анализ не выполнен"; \
	fi

clean:
	rm -rf $(BUILD)

-include $(BL_OBJS:.o=.d) $(APP_OBJS:.o=.d)