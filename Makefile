IMAGE ?= stm32-build
FW_DIR = firmware
ELF    = $(FW_DIR)/build/firmware.elf

DOCKER_RUN = docker run --rm -v "$(CURDIR)":/workspace -w /workspace \
             --user $(shell id -u):$(shell id -g) $(IMAGE)

.PHONY: all image build clean rebuild build-local flash monitor help

all: build

help:
	@echo "make image        - зібрати Docker-образ тулчейну ($(IMAGE))"
	@echo "make build        - зібрати прошивку в Docker -> $(ELF)"
	@echo "make clean        - видалити $(FW_DIR)/build"
	@echo "make build-local  - зібрати без Docker (потрібен arm-none-eabi-gcc у PATH)"
	@echo "make flash        - (Форма B) перезапустити симуляцію Wokwi з новим ELF"
	@echo "make monitor      - (Форма B) де дивитися UART"

image:
	docker build -t $(IMAGE) docker/

build:
	$(DOCKER_RUN) make -C $(FW_DIR) all

clean:
	$(DOCKER_RUN) make -C $(FW_DIR) clean

rebuild: clean build

build-local:
	$(MAKE) -C $(FW_DIR) all

flash: build
	@echo "ELF готовий: $(ELF)"
	@echo "VS Code: F1 -> 'Wokwi: Start Simulator' (або перезапустіть уже відкриту симуляцію)"

monitor:
	@echo "UART-вивід показується у вкладці Wokwi Terminal під схемою симуляції (115200 8N1)"
