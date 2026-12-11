LOCAL_TOOLCHAIN := $(wildcard $(CURDIR)/toolchain/arm-gnu-toolchain-**/bin/arm-none-eabi-gcc)
ifneq ($(LOCAL_TOOLCHAIN),)
TOOLCHAIN ?= $(dir $(firstword $(LOCAL_TOOLCHAIN)))arm-none-eabi-
else
TOOLCHAIN ?= arm-none-eabi-
endif

CC = $(TOOLCHAIN)gcc
HOST_CC ?= cc

VENDOR = vendor/AT32F402_405_Firmware_Library
DEVICE = $(VENDOR)/libraries/cmsis/cm4/device_support
USB = $(VENDOR)/middlewares/usb_drivers
INCLUDES = -Iinclude -Isrc/drivers -Isrc/usb -I$(DEVICE) -I$(VENDOR)/libraries/cmsis/cm4/core_support -I$(VENDOR)/libraries/drivers/inc -I$(USB)/inc
CPU = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS = $(CPU) -O2 -g3 -std=c11 -Wall -Wextra -ffunction-sections -fdata-sections -DAT32F405KCU7_4 -DUSE_STDPERIPH_DRIVER -DUSB_OTG_HS $(INCLUDES)
DRIVERS = crm flash pwc gpio misc dma spi usb acc exint scfg
SOURCES = $(wildcard src/*.c) $(wildcard src/drivers/*.c) $(wildcard src/usb/*.c) $(DEVICE)/system_at32f402_405.c $(addprefix $(VENDOR)/libraries/drivers/src/at32f402_405_,$(addsuffix .c,$(DRIVERS))) $(USB)/src/usb_core.c $(USB)/src/usbd_core.c $(USB)/src/usbd_int.c $(USB)/src/usbd_sdr.c
STARTUP = $(DEVICE)/startup/gcc/startup_at32f402_405.s
LINKER = $(DEVICE)/startup/gcc/linker/AT32F405xC_FLASH.ld

all: build/irig-pro.bin

build/irig-pro.elf: $(SOURCES) $(STARTUP) $(wildcard include/*.h src/drivers/*.h src/usb/*.h) Makefile retained.ld
	mkdir -p build
	$(CC) $(CFLAGS) $(SOURCES) $(STARTUP) -Tretained.ld -T$(LINKER) -Wl,--wrap=SystemInit --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections,-Map=build/irig-pro.map -o $@
	$(TOOLCHAIN)size $@

build/irig-pro.bin: build/irig-pro.elf
	$(TOOLCHAIN)objcopy -O binary $< $@

test:
	mkdir -p build
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -Iinclude -Isrc/drivers src/drivers/nau88l25.c tests/nau88l25_init_test.c -o build/nau88l25_init_test
	./build/nau88l25_init_test
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -Iinclude src/volume_keys.c tests/volume_keys_test.c -o build/volume_keys_test
	./build/volume_keys_test

flash: build/irig-pro.bin
	dfu-util -d 2e3c:df11 -a 0 -s 0x08000000:leave -D $<

clean:
	rm -f build/irig-pro.elf build/irig-pro.bin build/irig-pro.map build/nau88l25_init_test build/volume_keys_test

.PHONY: all test flash clean
