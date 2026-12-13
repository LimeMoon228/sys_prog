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
| Задачі, періоди, дедлайни (ЛР3) | [`docs/tasks.md`](docs/tasks.md) |
| Результати вимірювань ЛР3, сирі логи | [`docs/metrics/results.md`](docs/metrics/results.md), [`docs/metrics/`](docs/metrics/) |
| Реєстр обмежень super loop | [`docs/limitations.md`](docs/limitations.md) |
| Базова лінія для ЛР4 | [`docs/baseline-lab4.md`](docs/baseline-lab4.md) |
| Задачі FreeRTOS, пріоритети, взаємодія (ЛР4) | [`docs/rtos-design.md`](docs/rtos-design.md) |
| Порівняння super loop і FreeRTOS, перевірка гіпотез | [`docs/comparison.md`](docs/comparison.md) |
| Логи ЛР4 і повторні логи ЛР3 (той самий стенд, той самий день) | [`docs/metrics/lr4/`](docs/metrics/lr4/), [`docs/metrics/lr3-rerun/`](docs/metrics/lr3-rerun/) |
| Звіти | [`ЛР2`](docs/lab2-report.md), [`ЛР3`](docs/lab3-report.md), [`ЛР4`](docs/lab4-report.md) |

## Структура репозиторію

```
docker/Dockerfile        тулчейн: ubuntu 22.04, arm-none-eabi-gcc 10.3, gcc 11, gcovr, sigrok-cli
firmware/
  Core/                  код CubeMX (main.c — точка збирання шарів, переривання, MSP, hal_conf)
  Drivers/               STM32C0 HAL v1.4.1 + CMSIS (від ST, не редагуються)
  Middlewares/Third_Party/ сторонні бібліотеки: ядро FreeRTOS V10.3.1 (без змін, SHA-1 у README), драйвер SD по SPI
                         (kiwih/cubeide-sd-card), заголовки FatFs R0.12c
  Interfaces/            контракти шин і периферії (без HAL), block_dev — блоковий пристрій
  Platform/              адаптація до NUCLEO-C031C6: board.h (піни), I2C/PWM/ADC/UART поверх HAL, platform_sd (SD → block_dev)
  Devices/               драйвери: mpu6050, ssd1306, servo, ldr
  App/                   логіка: задачі продукту і два виконавці — super loop / FreeRTOS (app.c), керування (control),
                         кнопка, конфігурація з CRC, журнал (logbook), вимірювання (perf), модель сонця (sunsim),
                         форматування (fmt), self-test, CLI
  Rtos/                  ЛР4: задачі FreeRTOS, черги, облік часу задач, команди ОС (rtos_app.c); порт ARM_CM0 для
                         Wokwi з критичними секціями на NVIC (port_cm0_wokwi.c)
  firmware.ioc           конфігурація CubeMX 6.17
tests/                   хостові тести (Unity v2.6.1) і фейки шин
tools/                   хост-скрипти: консоль Wokwi зі сценаріями, розбір логів і VCD, звіт про стек; scenarios/
diagram.json, wokwi.toml схема і конфігурація Wokwi (з логічним аналізатором на 8 каналів)
docs/                    документація, метрики (metrics/), записи аналізатора (captures/), зображення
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
Консоль — вкладка Wokwi Terminal (115200 8N1) або TCP RFC2217 `localhost:4000`. На старті прошивка друкує банер
`BOOT fw=lr4 build=…`, self-test і має закінчити його рядком `ST end result=PASS …`. Команда `help` показує команди CLI,
`tasks` — частку CPU і запас стека кожної задачі FreeRTOS, heap ОС, вартість тіку й перемикання.

Прогін сценарію з хоста (симуляція вже запущена; сценарії ЛР3 і ЛР4 — `tools/scenarios/`):

```bash
python tools/wokwi_console.py docs/metrics/lr4/S2_nominal.log --script tools/scenarios/S2_nominal.txt
python tools/analyze_log.py docs/metrics/lr4/S2_nominal.log
python tools/compare_runs.py docs/metrics/lr3-rerun docs/metrics/lr4 --markdown
```

```bash
make test
```

| Команда | Що робить |
|---|---|
| `make build` / `make clean` | прошивка в Docker → `firmware/build/firmware.{elf,hex,bin}`; варіанти для сценаріїв ОС — `make -C firmware RTOS_I2C_SEM=1` тощо (`docs/rtos-design.md` § 7) |
| `make flash` | збірка + як перезапустити симуляцію (форма B) |
| `make monitor` | як підключитися до UART |
| `make test` | перевірка правила залежностей + 98 хостових тестів |
| `make coverage` | тести + звіт gcovr (`tests/build/coverage/index.html`), поріг 90 % рядків |
| `make check-deps` | App/Devices/Interfaces не включають HAL, заголовки плати, драйвера SD, FatFs і FreeRTOS |
| `make decode` | декодувати `docs/captures/*.vcd` через sigrok-cli → `docs/captures/decoded/` |
| `make mem-report` | пам'ять: секції, найбільші символи, статична оцінка стека кожної задачі й MSP з графа викликів GCC |
| `make ci` | те саме, що CI |

Цілі `make` викликають Docker (`docker run … stm32-build`). На Windows без `make` ті самі дії доступні як задачі
VS Code (Terminal → Run Task).

## Стан

| ЛР | Результат |
|---|---|
| ЛР1 | середовище, Docker-збірка, Wokwi, PRD, перелік компонентів, bring-up (ADC, PWM, I²C, UART, GPIO) |
| ЛР2 | усі пристрої в одній прошивці (пам'ять — картка microSD з готовим драйвером замість SPI-флеш W25Q64), self-test, pinout, записи I²C/SPI/UART/PWM/ADC з аналізом, шарова архітектура, 51 тест (покриття 95,1 %), CI |
| ЛР3 | усі 13 FR на super loop без ОС; вимірювання (TIM14 1 мкс, джитер, затримки реакції, завантаження CPU, трасування, stack painting) і службові піни для аналізатора; сценарії S1–S3 і п. 6.2 з автоматизацією; реєстр обмежень, базова лінія для ЛР4; 93 тести (покриття 98,4 %); flash 98,35 % |
| ЛР4 | ті самі 13 FR на FreeRTOS V10.3.1 (8 задач з пріоритетами за дедлайнами, сповіщення з переривань, черги, м'ютекси; порт ARM_CM0 для Wokwi з критичними секціями на NVIC); обидві прошивки переміряно того самого дня: у S3 джитер керування +7,17 с → ± 35 мкс, реакція на кнопку 6,87 с → 1,07 мс, 12 FR виконано проти 4; метрики ОС (CPU і стек кожної задачі, heap, тік, перемикання), 6 сценаріїв ОС п. 7.2 (інверсія, стек, голодування, черга, heap, тік); 98 тестів (покриття 98,2 %); flash 99,85 % |
