IMAGE ?= stm32-build
FW_DIR = firmware
ELF    = $(FW_DIR)/build/firmware.elf
CAPTURES = docs/captures

DOCKER_RUN = docker run --rm -v "$(CURDIR)":/workspace -w /workspace \
             --user $(shell id -u):$(shell id -g) $(IMAGE)

# sigrok: VCD від Wokwi має крок 1 нс; проріджування 25 -> 40 МГц (SCK = 3 МГц, I2C = 100 кГц, UART = 115200)
SIGROK = sigrok-cli -I vcd:downsample=25

.PHONY: all help image build clean rebuild build-local flash monitor test coverage check-deps decode ci mem-report

all: build

help:
	@echo "make image        - зібрати Docker-образ тулчейну ($(IMAGE))"
	@echo "make build        - зібрати прошивку в Docker -> $(ELF)"
	@echo "make clean        - видалити $(FW_DIR)/build"
	@echo "make build-local  - зібрати без Docker (потрібен arm-none-eabi-gcc у PATH)"
	@echo "make flash        - (Форма B) зібрати і перезапустити симуляцію Wokwi з новим ELF"
	@echo "make monitor      - (Форма B) як підключитися до UART симуляції"
	@echo "make test         - хостові тести (Unity) у Docker"
	@echo "make coverage     - тести + звіт покриття gcovr -> tests/build/coverage/index.html"
	@echo "make check-deps   - перевірка правила залежностей шарів"
	@echo "make decode       - декодувати $(CAPTURES)/*.vcd через sigrok-cli -> $(CAPTURES)/decoded/"
	@echo "make ci           - те саме, що CI: check-deps, build, test, coverage"
	@echo "make mem-report   - пам'ять: секції, найбільші символи, статична оцінка стека (ЛР3)"

image:
	docker build -t $(IMAGE) docker/

build:
	$(DOCKER_RUN) make -C $(FW_DIR) all

clean:
	$(DOCKER_RUN) make -C $(FW_DIR) clean
	$(DOCKER_RUN) make -C tests clean

rebuild: clean build

build-local:
	$(MAKE) -C $(FW_DIR) all

flash: build
	@echo "ELF готовий: $(ELF)"
	@echo "VS Code: відкрийте diagram.json і натисніть Start (або Restart у вже відкритій симуляції)"

monitor:
	@echo "UART (115200 8N1): вкладка Wokwi Terminal у VS Code або TCP-порт RFC2217 localhost:4000"
	@echo "  напр. PuTTY -> Telnet localhost:4000, або python -m serial.tools.miniterm rfc2217://localhost:4000"

test: check-deps
	$(DOCKER_RUN) make -C tests test

coverage: check-deps
	$(DOCKER_RUN) make -C tests coverage

# Правило залежностей (docs/architecture.md): App -> Devices -> Interfaces; HAL знають лише Core і Platform;
# ЛР4: FreeRTOS знають лише Core, Platform і Rtos — App лишається без ОС (тести на хості, super loop)
check-deps:
	@! grep -rnE '#include[[:space:]]*[<"](stm32|main\.h|board\.h|platform\.h|core_cm)' \
	   $(FW_DIR)/App $(FW_DIR)/Devices $(FW_DIR)/Interfaces || (echo "check-deps: HAL/плата в незалежному шарі"; exit 1)
	@! grep -rnE '#include[[:space:]]*"(app|app_internal|quadrant)\.h"' \
	   $(FW_DIR)/Devices $(FW_DIR)/Interfaces $(FW_DIR)/Platform || (echo "check-deps: залежність від App"; exit 1)
	@! grep -rnE '#include[[:space:]]*"(ldr|mpu6050|servo|ssd1306)\.h"' \
	   $(FW_DIR)/Interfaces $(FW_DIR)/Platform || (echo "check-deps: залежність від Devices"; exit 1)
	@! grep -rnE '#include[[:space:]]*[<"](user_diskio_spi|diskio|ff|ff_gen_drv)\.h' \
	   $(FW_DIR)/App $(FW_DIR)/Devices $(FW_DIR)/Interfaces || (echo "check-deps: Middlewares поза Platform"; exit 1)
	@! grep -rnE '#include[[:space:]]*[<"](FreeRTOS|task|queue|semphr|portmacro|cmsis_os2?|rtos_app)\.h' \
	   $(FW_DIR)/App $(FW_DIR)/Devices $(FW_DIR)/Interfaces || (echo "check-deps: ОС у незалежному шарі (ЛР4)"; exit 1)
	@echo "check-deps: OK"


decode:
	$(DOCKER_RUN) sh -c 'set -e; mkdir -p $(CAPTURES)/decoded; \
	  for f in $(CAPTURES)/i2c_*.vcd; do \
	    $(SIGROK) -i $$f -P i2c:scl=SCL:sda=SDA \
	      -A i2c=address-read:address-write:data-read:data-write:start:repeat-start:stop:ack:nack \
	      > $(CAPTURES)/decoded/$$(basename $$f .vcd).txt; done; \
	  for f in $(CAPTURES)/spi_*.vcd; do \
	    $(SIGROK) -i $$f -P spi:clk=SCK:mosi=MOSI:miso=MISO:cs=CS:cpol=0:cpha=0 \
	      -A spi=miso-transfer:mosi-transfer > $(CAPTURES)/decoded/$$(basename $$f .vcd).txt; done; \
	  for f in $(CAPTURES)/uart_*.vcd; do \
	    $(SIGROK) -i $$f -P uart:rx=UART_TX:baudrate=115200 -A uart=rx-data \
	      > $(CAPTURES)/decoded/$$(basename $$f .vcd).txt; done; \
	  for f in $(CAPTURES)/pwm_*.vcd; do \
	    $(SIGROK) -i $$f -P pwm:data=PWM_AZ > $(CAPTURES)/decoded/$$(basename $$f .vcd).txt; done; \
	  ls -l $(CAPTURES)/decoded'

# Пам'ять (ЛР3 п. 5.4): секції, найбільші символи, змінні в RAM і статична оцінка стека — з графа викликів GCC
# (-fcallgraph-info=su) після того самого LTO, що й у прошивці. Виміряна глибина — команда CLI «mem» (stack painting)
mem-report: build
	$(DOCKER_RUN) sh -c 'set -e; cd $(FW_DIR); \
	  arm-none-eabi-size -A build/firmware.elf; \
	  echo "== найбільші символи (flash і RAM)"; arm-none-eabi-nm --size-sort -S --radix=d build/firmware.elf | tail -20; \
	  echo "== змінні в RAM (.bss/.data)"; arm-none-eabi-nm --size-sort -S --radix=d build/firmware.elf | grep -E " [bBdD] " | tail -10; \
	  mkdir -p build/stack; cd build/stack; \
	  arm-none-eabi-gcc ../*.o -mcpu=cortex-m0plus -mthumb -Os -flto -flto-partition=one -save-temps \
	    -fstack-usage -fcallgraph-info=su -specs=nano.specs -T../../STM32C031C6Tx_FLASH.ld -lc -lm -lnosys \
	    -Wl,--gc-sections -Wl,--undefined=vPortSwitchContextMasked -o stack.elf; \
	  python3 ../../../tools/stack_report.py stack.elf.ltrans0.ltrans.ci'

ci: check-deps build test coverage
