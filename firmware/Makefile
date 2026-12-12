######################################
# target
######################################
TARGET = firmware


######################################
# building variables
######################################
# debug build?
DEBUG = 1
# optimization (-Os: прошивка з драйверами не вміщується в 32 КБ при -Og).
# -flto: оптимізація під час компонування (ЛР3) — мінус 3,3 КБ flash; без неї повний продукт не вміщується
OPT = -Os -flto


#######################################
# paths
#######################################
# Build path
BUILD_DIR = build

######################################
# source
######################################
# Власний код: збирається з -Wall -Wextra -Werror
OWN_SOURCES = \
Core/Src/main.c \
Core/Src/stm32c0xx_it.c \
Core/Src/stm32c0xx_hal_msp.c \
Platform/platform_bus.c \
Platform/platform_io.c \
Platform/platform_sd.c \
Platform/platform_sys.c \
Devices/ldr.c \
Devices/mpu6050.c \
Devices/servo.c \
Devices/ssd1306.c \
App/app.c \
App/button.c \
App/cli.c \
App/config.c \
App/control.c \
App/fmt.c \
App/logbook.c \
App/perf.c \
App/quadrant.c \
App/selftest.c \
App/sunsim.c

# Сторонній код (ST HAL/CMSIS, драйвер microSD kiwih/ChaN): лише -Wall, без -Wextra
VENDOR_SOURCES = \
Core/Src/system_stm32c0xx.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_cortex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_rcc.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_rcc_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_flash.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_flash_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_gpio.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_dma.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_dma_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_adc.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_adc_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_i2c.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_i2c_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_spi.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_spi_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_tim.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_tim_ex.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_uart.c \
Drivers/STM32C0xx_HAL_Driver/Src/stm32c0xx_hal_uart_ex.c \
Middlewares/Third_Party/sd_spi_kiwih/user_diskio_spi.c

C_SOURCES = $(OWN_SOURCES) $(VENDOR_SOURCES)

# ASM sources
ASM_SOURCES =  \
startup_stm32c031xx.s


#######################################
# binaries
#######################################
PREFIX = arm-none-eabi-
# The gcc compiler bin path can be either defined in make command via GCC_PATH variable (> make GCC_PATH=xxx)
# either it can be added to the PATH environment variable.
ifdef GCC_PATH
CC = $(GCC_PATH)/$(PREFIX)gcc
AS = $(GCC_PATH)/$(PREFIX)gcc -x assembler-with-cpp
CP = $(GCC_PATH)/$(PREFIX)objcopy
SZ = $(GCC_PATH)/$(PREFIX)size
else
CC = $(PREFIX)gcc
AS = $(PREFIX)gcc -x assembler-with-cpp
CP = $(PREFIX)objcopy
SZ = $(PREFIX)size
endif
HEX = $(CP) -O ihex
BIN = $(CP) -O binary -S

#######################################
# CFLAGS
#######################################
# cpu
CPU = -mcpu=cortex-m0plus

# fpu
# NONE for Cortex-M0/M0+/M3

# float-abi


# mcu
MCU = $(CPU) -mthumb $(FPU) $(FLOAT-ABI)

# macros for gcc
# AS defines
AS_DEFS =

# Ідентифікація збірки (ЛР3 п. 6: «кожен сценарій — на тій самій збірці, хеш у банері і логах»).
# FW_BUILD — хеш вихідних файлів власного коду (без git); FW_GIT — git-хеш, якщо його передали:
# make FW_GIT=<hash>, у CI — змінна середовища GITHUB_SHA
LDSCRIPT_HASH = STM32C031C6Tx_FLASH.ld
FW_BUILD := $(shell cat $(sort $(wildcard App/*.[ch] Devices/*.[ch] Interfaces/*.h Platform/*.[ch] Core/Src/*.c Core/Inc/*.h) $(LDSCRIPT_HASH)) | sha1sum | cut -c1-8)
FW_GIT ?= $(if $(GITHUB_SHA),$(shell echo $(GITHUB_SHA) | cut -c1-7),local)

# C defines
C_DEFS =  \
-DUSE_HAL_DRIVER \
-DSTM32C031xx \
-DFW_BUILD=\"$(FW_BUILD)\" \
-DFW_GIT=\"$(FW_GIT)\"


# AS includes
AS_INCLUDES =

# C includes
C_INCLUDES =  \
-ICore/Inc \
-IInterfaces \
-IDevices \
-IApp \
-IPlatform \
-IMiddlewares/Third_Party/FatFs/src \
-IMiddlewares/Third_Party/sd_spi_kiwih \
-IDrivers/STM32C0xx_HAL_Driver/Inc \
-IDrivers/STM32C0xx_HAL_Driver/Inc/Legacy \
-IDrivers/CMSIS/Device/ST/STM32C0xx/Include \
-IDrivers/CMSIS/Include


# compile gcc flags
ASFLAGS = $(MCU) $(AS_DEFS) $(AS_INCLUDES) $(OPT) -Wall -fdata-sections -ffunction-sections

CFLAGS += $(MCU) $(C_DEFS) $(C_INCLUDES) $(OPT) -std=gnu11 -fdata-sections -ffunction-sections

ifeq ($(DEBUG), 1)
CFLAGS += -g -gdwarf-2
endif

# Generate dependency information
CFLAGS += -MMD -MP -MF"$(@:%.o=%.d)"

OWN_WARNINGS = -Wall -Wextra -Werror
VENDOR_WARNINGS = -Wall


#######################################
# LDFLAGS
#######################################
# link script
LDSCRIPT = STM32C031C6Tx_FLASH.ld

# libraries
LIBS = -lc -lm -lnosys
LIBDIR =
# --print-memory-usage: заповнення регіонів FLASH/RAM після кожної збірки (ЛР3 п. 5.4)
LDFLAGS = $(MCU) $(OPT) -specs=nano.specs -T$(LDSCRIPT) $(LIBDIR) $(LIBS) -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref \
          -Wl,--gc-sections -Wl,--print-memory-usage

# default action: build all
all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin


#######################################
# build the application
#######################################
# list of objects
OWN_OBJECTS = $(addprefix $(BUILD_DIR)/,$(notdir $(OWN_SOURCES:.c=.o)))
VENDOR_OBJECTS = $(addprefix $(BUILD_DIR)/,$(notdir $(VENDOR_SOURCES:.c=.o)))
OBJECTS = $(OWN_OBJECTS) $(VENDOR_OBJECTS)
vpath %.c $(sort $(dir $(C_SOURCES)))
# list of ASM program objects
OBJECTS += $(addprefix $(BUILD_DIR)/,$(notdir $(ASM_SOURCES:.s=.o)))
vpath %.s $(sort $(dir $(ASM_SOURCES)))

$(OWN_OBJECTS): WARNINGS = $(OWN_WARNINGS)
$(VENDOR_OBJECTS): WARNINGS = $(VENDOR_WARNINGS)

# Без асемблерних лістингів CubeMX (-Wa,-a,...): .lst по 1+ МБ дуже повільно пишуться через WSL /mnt/c
$(BUILD_DIR)/%.o: %.c Makefile | $(BUILD_DIR)
	$(CC) -c $(CFLAGS) $(WARNINGS) $< -o $@

$(BUILD_DIR)/%.o: %.s Makefile | $(BUILD_DIR)
	$(AS) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) Makefile
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(SZ) $@

$(BUILD_DIR)/%.hex: $(BUILD_DIR)/%.elf | $(BUILD_DIR)
	$(HEX) $< $@

$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf | $(BUILD_DIR)
	$(BIN) $< $@

$(BUILD_DIR):
	mkdir -p $@

# main.c вбудовує FW_BUILD/FW_GIT у банер: перекомпілювати його, коли змінився хеш
$(BUILD_DIR)/fw_build.stamp: FORCE | $(BUILD_DIR)
	@echo '$(FW_BUILD) $(FW_GIT)' | cmp -s - $@ || echo '$(FW_BUILD) $(FW_GIT)' > $@
$(BUILD_DIR)/main.o: $(BUILD_DIR)/fw_build.stamp
.PHONY: FORCE
FORCE:

#######################################
# clean up
#######################################
clean:
	-rm -fR $(BUILD_DIR)

.PHONY: all clean

#######################################
# dependencies
#######################################
-include $(wildcard $(BUILD_DIR)/*.d)

# *** EOF ***
