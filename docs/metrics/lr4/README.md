# Логи прогонів ЛР4 (FreeRTOS) і повторні логи ЛР3

Усі прогони — 13.12.2026, Wokwi for VS Code 5.0.0, NUCLEO-C031C6 48 МГц, той самий `diagram.json` і ті самі сценарії
`tools/scenarios/`. Кожен прогін — зі свіжого старту симуляції; консоль чекає кінця self-test і ще 3 с, далі — сценарій
(`tools/wokwi_console.py`). Розбір: `python tools/analyze_log.py <лог>`, порівняння:
`python tools/compare_runs.py docs/metrics/lr3-rerun docs/metrics/lr4 --markdown`.

| Каталог | Прошивка | Збірка |
|---|---|---|
| `docs/metrics/lr4/` | ЛР4, FreeRTOS | `build=fd12e473` (кожен лог починається банером `BOOT fw=lr4 build=…`) |
| `docs/metrics/lr4/os/` | ЛР4, сценарії ОС; варіанти збірки — `docs/rtos-design.md` § 7 | основна `fd12e473`; `RTOS_I2C_SEM=1`, `RTOS_STK_TEST=1`, `… RTOS_STACK_CHECK=0`, `RTOS_HEAP=5600`, `RTOS_TICK_HZ=100` — свій хеш у банері |
| `docs/metrics/lr3-rerun/` | ЛР3, super loop (тег `lab3`) | `build=bf7e7781` — той самий, що у звіті ЛР3 |
| `docs/metrics/*.log` | ЛР3 зі звіту ЛР3 (Wokwi 4.1.0) | `bf7e7781` |

| Лог | Сценарій | Що показує |
|---|---|---|
| `ST_startup_reboot.log` | старт, калібрування, `reboot` | час до першого виміру і LOCK; калібрування переживає перезапуск |
| `S1_idle.log`, `S1b_idle_chunked.log` | простій; OLED цілим кадром / по сторінці | джитер керування, коли єдина довга операція — кадр OLED |
| `S2_nominal.log` | номінальний режим | кнопка, команди, стрибки сонця, телеметрія |
| `S3_worst.log` | найгірший: 9 дампів журналу, 50 натискань, 2 потоки по 20 команд | головний рядок порівняння (вимоги PRD — за максимумом у S3) |
| `S3_demo.log` | скорочений S3 для відеозвіту | — |
| `BP_breaking_point.log` | точка зламу: OLED 2 → 10 Гц, період керування 50 → 10 мс | крок 10 с, `stats` після кожного |
| `FN_night_day.log` | ніч/день | NIGHT і DAY через 10 ± 1 с (FR-05) |
| `F_i2c_fault.log` | SDA на землі ≈ 9,4 с (перемикач `sw_sda` у схемі, вручну) | джитер керування при відмові I²C, відновлення пристроїв |
| `LR_long_run.log` | 60 хв режиму S2 | витоки, переповнення `micros()`, журнал через межу кільця |
| `os/OS_inversion_mutex.log`, `os/OS_inversion_sem.log` | інверсія пріоритетів | `i2c_wait`, пропуски IMU |
| `os/OS_stack_check.log`, `os/OS_stack_nocheck.log` | переповнення стека tlm | `FATAL stack tlm` / тихе зависання |
| `os/OS_starvation.log` | `hog 2000` у cli | run-time stats, пропущена телеметрія |
| `os/OS_queue.log` | `evflood 50` | втрати черги `logq` без блокування відправника |
| `os/OS_heap.log` | heap 5 600 Б | `FATAL heap` |
| `os/OS_ctx_tick.log` | `ctxtest 200` | вартість перемикання і тіку |
| `os/OS_swtrace.log` | трасування перемикань під час дампа | діаграма Ганта (`tools/task_gantt.py`) |
| `os/S1_idle_tick100.log`, `os/S3_worst_tick100.log` | тік 100 Гц | порівняння з 1 кГц |
| `memory.txt` | — | секції, найбільші символи, статична оцінка стека кожної задачі, пам'ять за компонентами |

Записи логічного аналізатора (вирізані фрагменти) — `docs/captures/lr4_*.vcd`, `docs/captures/lr3rerun_*.vcd`.
