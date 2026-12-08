TOOLCHAIN ?= $(CURDIR)/toolchain/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin/arm-none-eabi-
CC = $(TOOLCHAIN)gcc
VENDOR = vendor/AT32F402_405_Firmware_Library
DEVICE = $(VENDOR)/libraries/cmsis/cm4/device_support
USB = $(VENDOR)/middlewares/usb_drivers
INCLUDES = -Iinclude -Iusb_audio -I$(DEVICE) -I$(VENDOR)/libraries/cmsis/cm4/core_support -I$(VENDOR)/libraries/drivers/inc -I$(USB)/inc
CPU = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS = $(CPU) -O2 -g3 -std=c11 -Wall -Wextra -ffunction-sections -fdata-sections -DAT32F405KCU7_4 -DUSE_STDPERIPH_DRIVER -DUSB_OTG_HS $(INCLUDES)
DRIVERS = crm flash pwc gpio misc dma spi usb acc exint scfg
SOURCES = $(wildcard src/*.c) $(wildcard usb_audio/*.c) $(DEVICE)/system_at32f402_405.c $(addprefix $(VENDOR)/libraries/drivers/src/at32f402_405_,$(addsuffix .c,$(DRIVERS))) $(USB)/src/usb_core.c $(USB)/src/usbd_core.c $(USB)/src/usbd_int.c $(USB)/src/usbd_sdr.c
STARTUP = $(DEVICE)/startup/gcc/startup_at32f402_405.s
LINKER = $(DEVICE)/startup/gcc/linker/AT32F405xC_FLASH.ld
all: build/irig-pro.bin
build/irig-pro.elf: $(SOURCES) $(STARTUP) $(wildcard include/*.h usb_audio/*.h) Makefile retained.ld
	mkdir -p build
	$(CC) $(CFLAGS) $(SOURCES) $(STARTUP) -Tretained.ld -T$(LINKER) -Wl,--wrap=SystemInit --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections,-Map=build/irig-pro.map -o $@
	$(TOOLCHAIN)size $@
build/irig-pro.bin: build/irig-pro.elf
	$(TOOLCHAIN)objcopy -O binary $< $@
.PHONY: all
