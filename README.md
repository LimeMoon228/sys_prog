# Геліостат — двовісний трекер сонячної панелі на STM32

Навчальний проєкт курсу «Системне програмування вбудованих систем» (проєкт №1, форма B — Wokwi). Чотири фоторезистори
утворюють квадрантний датчик, два сервоприводи повертають панель за джерелом світла. OLED показує стан, MPU-6050
контролює нахил основи, журнал пишеться на картку microSD (SPI). Плата — **NUCLEO-C031C6** (STM32C031C6, Cortex-M0+,
48 МГц), STM32 HAL, C.

| Що | Де |
|---|---|
| Вимоги продукту (PRD) | [`docs/PRD.md`](docs/PRD.md) |
| Компоненти з посиланнями на даташити | [`docs/hardware-components.md`](docs/hardware-components.md) |
| Pinout, схема, бюджет живлення, конфлікти | [`docs/pinout.md`](docs/pinout.md) |
| Архітектура, шари, правило залежностей | [`docs/architecture.md`](docs/architecture.md) |
| Записи логічного аналізатора і аналіз | [`docs/captures/`](docs/captures/), [`analysis.md`](docs/captures/analysis.md) |
| Звіт ЛР2 | [`docs/lab2-report.md`](docs/lab2-report.md) |

## Структура репозиторію

```
docker/Dockerfile        тулчейн: ubuntu 22.04, arm-none-eabi-gcc 10.3, gcc 11, gcovr, sigrok-cli
firmware/
  Core/                  код CubeMX (main.c — точка збирання шарів, переривання, MSP, hal_conf)
  Drivers/               STM32C0 HAL v1.4.1 + CMSIS (від ST, не редагуються)
  Middlewares/Third_Party/ сторонні бібліотеки: драйвер SD по SPI (kiwih/cubeide-sd-card), заголовки FatFs R0.12c
  Interfaces/            контракти шин і периферії (без HAL), block_dev — блоковий пристрій
  Platform/              адаптація до NUCLEO-C031C6: board.h (піни), I2C/PWM/ADC/UART поверх HAL, platform_sd (SD → block_dev)
  Devices/               драйвери: mpu6050, ssd1306, servo, ldr
  App/                   логіка: цикл стеження, self-test, CLI, похибки квадранта
  firmware.ioc           конфігурація CubeMX 6.17
tests/                   хостові тести (Unity v2.6.1) і фейки шин
diagram.json, wokwi.toml схема і конфігурація Wokwi
docs/                    документація, записи аналізатора, зображення
.github/workflows/ci.yml CI: build + test на кожен pull request
```

## Швидкий старт

Потрібні Docker і VS Code з розширенням Wokwi.

```bash
make image
```

```bash
make build
```

У VS Code те саме — **Ctrl+Shift+B** (задача Build). Потім відкрити `diagram.json` і натиснути **▶ Start Simulation**.
Консоль — вкладка Wokwi Terminal (115200 8N1) або TCP RFC2217 `localhost:4000`. На старті прошивка друкує self-test і
має закінчити його рядком `ST end result=PASS fail=0 warn=0`. Команда `help` показує команди CLI.

```bash
make test
```

| Команда | Що робить |
|---|---|
| `make build` / `make clean` | прошивка в Docker → `firmware/build/firmware.{elf,hex,bin}` |
| `make flash` | збірка + як перезапустити симуляцію (форма B) |
| `make monitor` | як підключитися до UART |
| `make test` | перевірка правила залежностей + 51 хостовий тест |
| `make coverage` | тести + звіт gcovr (`tests/build/coverage/index.html`), поріг 90 % рядків |
| `make check-deps` | App/Devices/Interfaces не включають HAL, заголовки плати, драйвера SD і FatFs |
| `make decode` | декодувати `docs/captures/*.vcd` через sigrok-cli → `docs/captures/decoded/` |
| `make ci` | те саме, що CI |

Цілі `make` викликають Docker (`docker run … stm32-build`). На Windows без `make` ті самі дії доступні як задачі
VS Code (Terminal → Run Task).

## Стан

| ЛР | Результат |
|---|---|
| ЛР1 | середовище, Docker-збірка, Wokwi, PRD, перелік компонентів, bring-up (ADC, PWM, I²C, UART, GPIO) |
| ЛР2 | усі пристрої в одній прошивці (пам'ять — картка microSD з готовим драйвером замість SPI-флеш W25Q64), self-test, pinout, записи I²C/SPI/UART/PWM/ADC з аналізом, шарова архітектура, 51 тест (покриття 95,1 %), CI |
