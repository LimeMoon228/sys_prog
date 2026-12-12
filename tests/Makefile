# Хостові тести (gcc на ПК, без HAL і без ARM-тулчейну). Unity v2.6.1 — у tests/unity/.
# App/ і Devices/ компілюються лише з include-шляхами Interfaces/, Devices/, App/: якщо хтось
# підключить HAL, main.h чи board.h, збірка тестів упаде — це друга, компіляторна перевірка
# правила залежностей (перша — `make check-deps` у корені).

FW      := ../firmware
BUILD   := build
CC      ?= gcc

CFLAGS  := -std=gnu11 -O0 -g -Wall -Wextra -Werror --coverage \
           -I$(FW)/Interfaces -I$(FW)/Devices -I$(FW)/App -Iunity -Ifakes
LDLIBS  := -lm

UNITY   := unity/unity.c
DEVICES := $(FW)/Devices/ldr.c $(FW)/Devices/mpu6050.c $(FW)/Devices/servo.c \
           $(FW)/Devices/ssd1306.c
APP     := $(FW)/App/app.c $(FW)/App/cli.c $(FW)/App/selftest.c $(FW)/App/quadrant.c $(FW)/App/control.c \
           $(FW)/App/config.c $(FW)/App/button.c $(FW)/App/logbook.c $(FW)/App/perf.c $(FW)/App/sunsim.c \
           $(FW)/App/fmt.c
FAKES   := fakes/fake_i2c.c fakes/fake_hw.c

TESTS   := test_ldr test_quadrant test_servo test_mpu6050 test_ssd1306 test_perf test_control test_button \
           test_logbook test_app

SRC_test_ldr      := $(FW)/Devices/ldr.c
SRC_test_quadrant := $(FW)/App/quadrant.c
SRC_test_servo    := $(FW)/Devices/servo.c fakes/fake_hw.c
SRC_test_mpu6050  := $(FW)/Devices/mpu6050.c fakes/fake_i2c.c
SRC_test_ssd1306  := $(FW)/Devices/ssd1306.c fakes/fake_i2c.c
SRC_test_perf     := $(FW)/App/perf.c $(FW)/App/fmt.c
SRC_test_control  := $(FW)/App/control.c $(FW)/App/config.c $(FW)/App/quadrant.c $(FW)/App/sunsim.c
SRC_test_button   := $(FW)/App/button.c $(FW)/App/config.c
SRC_test_logbook  := $(FW)/App/logbook.c $(FW)/App/config.c fakes/fake_hw.c
SRC_test_app      := $(APP) $(DEVICES) $(FAKES)

.PHONY: all test coverage clean

all: test

$(BUILD):
	mkdir -p $@

# Кожен тест — окремий виконуваний файл; .gcda пишуться поруч у build/
$(BUILD)/%: %.c $(UNITY) $(wildcard fakes/*.h) | $(BUILD)
	$(CC) $(CFLAGS) $< $(SRC_$*) $(UNITY) -o $@ $(LDLIBS)

test: $(addprefix $(BUILD)/,$(TESTS))
	@rm -f $(BUILD)/*.gcda
	@set -e; for t in $(TESTS); do echo "== $$t"; ./$(BUILD)/$$t; done

# Покриття власного коду App/ і Devices/ (gcovr 5.0 з Docker-образу).
# Поріг 90 % рядків (обґрунтування — docs/lab2-report.md §6.3); нижче — make coverage і CI падають
COVERAGE_MIN ?= 90

coverage: test
	@mkdir -p $(BUILD)/coverage
	gcovr --root . --object-directory $(BUILD) --filter '\.\./firmware/(App|Devices)/' \
	      --txt $(BUILD)/coverage/summary.txt --html-details $(BUILD)/coverage/index.html
	@cat $(BUILD)/coverage/summary.txt
	gcovr --root . --object-directory $(BUILD) --filter '\.\./firmware/(App|Devices)/' \
	      --print-summary --fail-under-line $(COVERAGE_MIN) --output $(BUILD)/coverage/check.txt

clean:
	rm -rf $(BUILD)
