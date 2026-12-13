# Архітектура прошивки — Геліостат (ЛР2, доповнено в ЛР3 і ЛР4)

## 1. Компонентна діаграма

![Компонентна діаграма](lab_2/img/architecture.svg)

Та сама діаграма у вигляді тексту (Mermaid, GitHub рендерить її автоматично):

```mermaid
flowchart TB
  subgraph host["tests/ (gcc на ПК)"]
    T["test_*.c + Unity 2.6.1"]
    F["fakes/: fake_i2c, fake_hw (з fake_sd)"]
  end
  Core["Core/ (CubeMX)<br/>main.c — MX_*_Init, app_hw_bind()"]
  App["App/<br/>app (задачі продукту; super loop або app_step), control, button,<br/>config, logbook, perf, sunsim, fmt, cli, selftest, quadrant"]
  Rtos["Rtos/ (ЛР4)<br/>rtos_app.c — задачі FreeRTOS, черги, облік часу;<br/>port_cm0_wokwi.c — порт для Wokwi"]
  Kern["Middlewares/Third_Party/FreeRTOS<br/>ядро V10.3.1 (без змін)"]
  Dev["Devices/<br/>mpu6050, ssd1306, servo, ldr"]
  If["Interfaces/<br/>i2c_bus_t, block_dev_t, hw_io.h"]
  Plat["Platform/<br/>board.h, platform_bus.c, platform_io.c,<br/>platform_sd.c, platform_sys.c"]
  Mw["Middlewares/Third_Party/<br/>драйвер SD kiwih, заголовки FatFs R0.12c"]
  Drv["Drivers/ (ST)<br/>HAL C0 1.4.1, CMSIS"]
  HW["STM32C031 + модулі / Wokwi"]
  Core --> App
  Core --> Rtos
  Rtos --> App
  Rtos --> Kern
  Plat --> Kern
  Core --> Plat
  Core --> Drv
  App --> Dev
  App --> If
  Dev --> If
  Plat -. реалізує .-> If
  Plat --> Mw
  Plat --> Drv
  Mw --> Drv
  Drv --> HW
  T --> App
  T --> Dev
  F -. реалізує .-> If
```

## 2. Шари

| Каталог | Що там | Від чого залежить | Хто може включати |
|---|---|---|---|
| `firmware/Core/` | Код, згенерований CubeMX: `main.c` (init периферії, **точка збирання** `app_hw_bind()`), `stm32c0xx_it.c` (переривання), `stm32c0xx_hal_msp.c` (піни і такти периферії), `stm32c0xx_hal_conf.h` | HAL, Platform, App | ніхто |
| `firmware/Drivers/` | STM32C0xx HAL і CMSIS від ST, без змін | — | Core, Platform |
| `firmware/Interfaces/` | Контракти між шарами: структури з вказівниками на функції + `void *ctx`. Лише `<stdint.h>`, `<stdbool.h>`, `<stddef.h>` | нічого | усі |
| `firmware/Platform/` | Реалізація контрактів для NUCLEO-C031C6 поверх HAL, регістрів і готового драйвера SD (`platform_sd.c` — прошарок ~50 рядків до `block_dev_t`). `board.h` — **єдине** місце з номерами пінів, каналами й хендлами | Interfaces, HAL, `main.h`, Middlewares | лише Core |
| `firmware/Middlewares/Third_Party/` | Готові сторонні бібліотеки, без власного коду: `sd_spi_kiwih/` — драйвер SD/MMC по SPI kiwih/cubeide-sd-card (порт драйвера ChaN; 2 правки, §9), `FatFs/src/` — **лише заголовки** FatFs R0.12c (`ff.c` не компілюється) | HAL і `main.h` (`SD_SPI_HANDLE`, `SD_CS_*`) | лише Platform |
| `firmware/Devices/` | Драйвери пристроїв: протокол, регістри, перетворення в фізичні одиниці | лише Interfaces | App, tests |
| `firmware/Rtos/` | ЛР4: задачі FreeRTOS (`rtos_app.c`: таблиця задач, черги `logq`/`longq`, облік часу задач у хуку перемикання, команди ОС) і копія порту ARM_CM0 з критичними секціями на NVIC (`port_cm0_wokwi.c`) — `docs/rtos-design.md` | App (`app.h`), Platform, ядро FreeRTOS | лише Core |
| `firmware/App/` | Логіка продукту: задачі продукту і два виконавці — super loop (`app_loop`) і крок задачі для ОС (`app_step`) (`app.c`), керування (`control`), кнопка, конфігурація з CRC, журнал (`logbook`), вимірювання (`perf`), модель сонця (`sunsim`), форматування рядків (`fmt`), self-test, CLI, похибки квадранта | Devices, Interfaces | Core (через `app.h`), tests |
| `tests/` | Хостові тести (Unity) і фейки шин | App, Devices, Interfaces | — |

`Middlewares/Third_Party/` — як у прикладі методички: сторонній код лежить окремо від власного й не змінюється, крім
задокументованих правок (§9). RTOS у ЛР2 не потрібна; у ЛР3 продукт реалізовано на super loop без ОС, межі цього
підходу — `docs/limitations.md`; у ЛР4 — на FreeRTOS (`Middlewares/Third_Party/FreeRTOS/`, ядро без змін), App при
цьому про ОС не знає: м'ютекси, черги й неподільні ділянки він отримує через `Interfaces/hw_io.h`, а заголовки
FreeRTOS дозволені лише в Core, Platform і Rtos. Файлова система теж не використовується: журнал (PRD FR-08) — це
сирі сектори 512 Б (кільцевий буфер записів по 32 Б, 16 записів на сектор), бо повний FatFs (~8–10 КБ коду) не
вміщується у вільні ~5 КБ flash (§11). З FatFs узято лише заголовки, на які посилається драйвер SD (`diskio.h` — типи
`DSTATUS`/`DRESULT`, коди `ioctl`).

**Відмінність від прикладу в методичці** — окремий каталог `Interfaces/`. У прикладі інтерфейс шини лежить «десь між»
Platform і Devices. Окремий каталог робить правило залежностей перевірюваним: Devices дозволено включати лише
`Interfaces/`, а Platform його реалізує. Так само влаштовані platform-independent драйвери ST (`*-pid`): драйвер
отримує `stmdev_ctx_t` з `write_reg`/`read_reg` і `handle`.

## 3. Правило залежностей і його автоматична перевірка

```
App ──► Devices ──► Interfaces ◄── Platform ──► HAL/CMSIS
 ▲                                    ▲   │          ▲
 └──────────── Core (main.c) ─────────┘   └──► Middlewares/Third_Party
                                               (драйвер SD kiwih → HAL)
```

Заборонено:
- App, Devices, Interfaces → будь-які `stm32*.h`, `main.h`, `board.h`, `platform.h`, `core_cm*.h`;
- App, Devices, Interfaces → заголовки драйвера SD і FatFs (`user_diskio_spi.h`, `diskio.h`, `ff.h`): `Middlewares/`
  включає лише Platform;
- Devices, Interfaces, Platform → заголовки App (`app.h`, `app_internal.h`, `quadrant.h`);
- Interfaces, Platform → заголовки Devices;
- App, Devices, Interfaces → заголовки FreeRTOS (`FreeRTOS.h`, `task.h`, `queue.h`, `semphr.h`) — ЛР4.

Перевіряється двома незалежними способами:

1. **`make check-deps`** — grep по `#include` (кореневий `Makefile`). Запускається перед `make test` і в CI. Перевірено
   негативним тестом: доданий у копію `Devices/servo.c` рядок `#include "main.h"` дає
   `check-deps: HAL/плата в незалежному шарі` і код виходу 2. Окремий grep забороняє App, Devices і Interfaces
   включати заголовки драйвера SD і FatFs (`user_diskio_spi.h`, `diskio.h`, `ff.h`).
2. **Компілятор у `make test`** — хостова збірка отримує лише `-I Interfaces -I Devices -I App`. Будь-який HAL-заголовок
   чи заголовок з `Middlewares/` у цих шарах не знайдеться, і тести не зберуться. Так ловиться й непряма залежність
   через транзитивний include, яку grep не побачить.

## 4. Як драйвер отримує доступ до шини

```c
/* Interfaces/i2c_bus.h */
typedef struct {
  bus_status_t (*probe)(void *ctx, uint8_t addr7);
  bus_status_t (*write)(void *ctx, uint8_t addr7, const uint8_t *data, size_t len);
  bus_status_t (*write_read)(void *ctx, uint8_t addr7, const uint8_t *wr, size_t wr_len, uint8_t *rd, size_t rd_len);
  void *ctx;
} i2c_bus_t;

/* Devices/mpu6050.h — контекст пристрою */
typedef struct { const i2c_bus_t *bus; uint8_t addr; bus_status_t last_bus; } mpu6050_t;
mpu6050_status_t mpu6050_init(mpu6050_t *dev, const i2c_bus_t *bus, uint8_t addr);
```

- На платі: `Platform/platform_bus.c` визначає `const i2c_bus_t plat_i2c1 = { i2c_probe, i2c_write, i2c_write_read,
  &hi2c1 }`. `main.c::app_hw_bind()` кладе `&plat_i2c1` в `app_hw_t`, App передає його в `mpu6050_init()`.
- У тесті: той самий `mpu6050.c` отримує `&fake_i2c_bus` (`tests/fakes/fake_i2c.c`). Цей фейк має регістровий файл
  пристрою і журнал транзакцій.
- Драйвер не знає ні про `HAL_I2C_Mem_Read`, ні про те, що на платі передачі I²C виконуються на регістрах (через
  особливості моделі Wokwi — `captures/analysis.md` §1.5). Цю заміну зроблено в Platform без жодної зміни в Devices чи
  тестах, і це головний практичний доказ, що межа шарів проведена правильно.
- Картка microSD підключена інакше: власного драйвера в Devices для неї немає. Протокол SD веде готовий драйвер
  `Middlewares/Third_Party/sd_spi_kiwih/` (сам викликає `HAL_SPI_TransmitReceive`/`HAL_SPI_Transmit` і керує /CS), а
  `Platform/platform_sd.c` загортає його `USER_SPI_initialize/read/write/ioctl` у контракт `block_dev_t`
  (`Interfaces/block_dev.h`: `init`, `read`, `write`, `sector_count`, сектор 512 Б) і перетворює коди
  `DSTATUS`/`DRESULT` у `bus_status_t`. App звертається до `ctx->hw->sd` і не знає ні команд SD, ні HAL; у тесті на
  тому самому місці — `fake_sd` з `tests/fakes/fake_hw.c`. Перевірку картки виконує `app_sd_check()` у `App/app.c`,
  спільна для self-test і CLI.

## 5. Формат self-test

На старті (і командою `selftest`) прошивка друкує в UART рядки:

```
ST begin fw=lr2 board=NUCLEO-C031C6 sysclk_hz=48000000 hal=1.4.1
ST <пристрій> <OK|WARN|FAIL> ключ=значення [ключ=значення ...]
ST end result=<PASS|FAIL> fail=<N> warn=<M>
```

Граматика: рядок починається з `ST `, далі ім'я пристрою, вердикт (крім `begin`/`end`), далі лише пари `key=value` без
пробілів у значеннях. Розбір — `split(' ')` і `split('=')`. Тест `tests/test_app.c::parse_selftest()` розбирає вивід
саме так і перевіряє, що кількість FAIL/WARN у рядках збігається з `fail=`/`warn=` у рядку `end`.

| Пристрій | Що перевіряється (правдоподібність, а не «число змінюється») | FAIL / WARN |
|---|---|---|
| `adc` | калібрування АЦП пройшло; 4 канали читаються | FAIL — помилка шини або немає калібрування |
| `ldr_tl … ldr_br` | код у межах 16…4079 (не замикання на GND і не обрив), друкується `mv=` і `lux=` | FAIL — поза межами |
| `servo_az/el` | після `angle 90°` регістр CCR = очікуваній ширині (1472 мкс), період 20 мс | FAIL — не збігається |
| `oled` | ACK на 0x3C і передано всі 21 команду ініціалізації | FAIL — NACK/таймаут |
| `mpu6050` | WHO_AM_I = 0x68; у спокої \|a\| = 1 g ± 10 %; температура | FAIL — ID/шина; WARN — \|a\| поза 900…1100 mg |
| `sd` | ініціалізація картки (CMD0, CMD8, ACMD41, CMD58); ємність із CSD (CMD9); запис шаблону «HELIOSTAT LR2 #1» ×32 в останній сектор (поза файловою системою), читання, побайтне порівняння 512 Б. У Wokwi: `ST sd OK sectors=16384 size_kb=8192 lba=16383 rw=PASS bytes=512` | FAIL — `step=<init\|size\|write\|read\|compare> bus=<TIMEOUT\|ERROR> sectors=<n> lba=<n>` |

Інші машинні префікси: `T` — телеметрія раз на секунду, `CAP` — результат команди для запису аналізатором, `EV` — подія,
`E` — помилка в робочому циклі, `ERR` — помилка введення CLI.

## 6. CLI — відтворюваність записів

| Команда | Що робить на шині | Запис |
|---|---|---|
| `i2c` | probe 0x3C; WHO_AM_I 0x68; читання 14 байт з 0x3B | `i2c_mpu6050_burst.vcd` |
| `nack` | звертання до 0x3D і 0x69, яких немає | `i2c_nack.vcd` |
| `sd` | CMD0, CMD8, CMD55 + ACMD41, CMD58 на 375 кГц; далі на 3 МГц: CMD9 (CSD), CMD24 + токен `FE` + 512 Б в останній сектор, busy; CMD17 — читання назад. Відповідь: `CAP sd step=done bus=OK sectors=16384 lba=16383 head=48454C49… match=yes` | `spi_sd_init_write_read.vcd` |
| `pwm <мкс>` | обидва канали TIM3 = задана ширина (500…2500) | `pwm_1000us.vcd`, `pwm_2000us.vcd` |
| `angle <°>` | кут → ширина за шкалою серво | — |
| `adc [n]` | n вимірювань з періодом 50 мс, маркер на PA8 | `adc_dbg.vcd` |
| `oled` | перемалювати дисплей (9 кадрів I²C) | — |
| `tlm on\|off`, `status`, `selftest`, `help` | — | `uart_*.vcd` |

## 7. Код CubeMX і повторна генерація

- Власний код у файлах Core лише всередині `/* USER CODE BEGIN … */ … /* USER CODE END … */`. У `main.c` це include
  `app.h`/`platform.h`, функція `app_hw_bind()`, виклики `platform_init()`, `app_init()`, `app_loop()` і повідомлення в
  `Error_Handler`. У `main.h` (блок `Private defines`) — `#define SD_SPI_HANDLE hspi1` для готового драйвера SD; мітки
  пінів `SD_CS`, `SD_SCK`, `SD_MISO`, `SD_MOSI` задано в `.ioc`, тож CubeMX генерує їх сам. У `stm32c0xx_it.c` —
  виклик `platform_console_irq(); return;` у блоці `USART2_IRQn 0`: HAL-обробник після `return` недосяжний, компілятор
  його викидає, а CubeMX при регенерації блок зберігає.
- Усе інше (драйвери, логіка, адаптація до плати) лежить поза `Core/`, тож регенерація його не торкається.
- **Обмеження USER CODE**, які треба знати:
  - CubeMX перезаписує `stm32c0xx_hal_conf.h` за вмістом `.ioc`: модуль EXTI знову ввімкнеться — це нешкідливо, але
    коментарі-обґрунтування треба повернути;
  - CubeMX перезаписує `firmware/Makefile` (TargetToolchain = Makefile): розділення OWN/VENDOR, `-Wextra -Werror` і
    include-шляхи шарів треба відновити з репозиторію (diff покаже);
  - код поза USER CODE (наприклад, ручна правка тіла `MX_SPI1_Init`) буде втрачено, тому параметри периферії змінюються
    лише в `.ioc`.
- `.ioc` перевірено STM32CubeMX 6.17.0 у безголовому режимі (`config load` → `config saveas`): файл відкривається без
  помилок, усі параметри SPI1/I2C1/TIM3/ADC1/USART2 і піни зберігаються.
- **ЛР4.** Тіла `MX_*_Init` і `SystemClock_Config` переписано на регістрах (LL для RCC) з тими самими значеннями, що в
  `.ioc`: HAL-ініціалізація займала ≈ 8 КБ flash, потрібних ядру FreeRTOS. Це код поза USER CODE, тож **повторна
  генерація CubeMX поверне HAL-версії функцій і прошивка перестане вміщатися у 32 КБ** — генерувати можна лише для
  перегляду конфігурації (diff із репозиторієм покаже, що повернути). FreeRTOS у `.ioc` не ввімкнено: ядро підключено
  вручну (`Middlewares/Third_Party/FreeRTOS`, без CMSIS-RTOS), `while (1)` замінено викликом `rtos_start()` у
  `USER CODE BEGIN 2`, а обробники SVC/PendSV відображено на функції порту в `FreeRTOSConfig.h`.

## 8. Модулі HAL (`Core/Inc/stm32c0xx_hal_conf.h`)

| Модуль | Навіщо |
|---|---|
| `HAL_MODULE_ENABLED`, `CORTEX`, `RCC`, `FLASH` | база: NVIC/SysTick, дерево тактування, затримка flash для 48 МГц |
| `GPIO` | LED, кнопка (EXTI за обома фронтами через `HAL_GPIO_EXTI_IRQHandler`), /CS картки microSD, службові піни PRB_CTRL/PRB_REACT/PRB_LONG, вихід генератора STIM_BTN (ЛР3) |
| `ADC` | 4 фоторезистори: ініціалізація (`MX_ADC1_Init`); у ЛР3 читання і калібрування — на регістрах (`platform_io.c`: HAL на кожне читання вмикав і вимикав АЦП — 573 мкс замість 150) |
| `I2C` | лише ініціалізація I2C1 (`MX_I2C1_Init`, аналоговий фільтр); передачі — на регістрах |
| `SPI` | ініціалізація SPI1 (`MX_SPI1_Init`); передачі робить готовий драйвер SD (`HAL_SPI_TransmitReceive`, `HAL_SPI_Transmit`) |
| `TIM` | ШІМ сервоприводів (TIM3); TIM14 (годинник вимірювань 1 МГц) і TIM16 (генератор натискань) — на регістрах у `Platform/` (ЛР3) |
| `UART` | консоль: ініціалізація; у ЛР3 передача теж на регістрах (TXE/TC), прийом — власне переривання RXNE з мітками часу CR/LF |
| `DMA` | **не використовується**; увімкнено, бо заголовки ADC/UART/SPI посилаються на тип `DMA_HandleTypeDef` |
| вимкнено: `EXTI`, `PWR`, `CRC`, `IWDG`, `WWDG`, `RTC`, `I2S`, `USART`, … | не потрібні в ЛР2 (сторожовий таймер — кандидат для ЛР5) |

## 9. Версії бібліотек і інструментів

Сторонній код покладено в репозиторій (vendoring) з фіксацією версії, тож збірка через рік дасть той самий результат.

| Компонент | Версія | Звідки / як зафіксовано |
|---|---|---|
| STM32C0xx HAL Driver | **v1.4.1** | github.com/STMicroelectronics/stm32c0xx-hal-driver, тег `v1.4.1`; `HAL_GetHalVersion()` у self-test друкує `hal=1.4.1` |
| CMSIS Device STM32C0 | **v1.4.1** | github.com/STMicroelectronics/cmsis-device-c0, тег `v1.4.1` (`__STM32C0_CMSIS_VERSION` 1.4.1) |
| CMSIS-Core(M) | **5.6.0** | github.com/STMicroelectronics/cmsis-core (дзеркало ARM CMSIS_5), тег `v5.9.0` (`cmsis_version.h`: 5.6) |
| Unity | **v2.6.1** | github.com/ThrowTheSwitch/Unity, тег `v2.6.1` (`UNITY_VERSION_*` у `tests/unity/unity.h`) |
| Драйвер SD по SPI (kiwih/cubeide-sd-card) | гілка `master`, завантажено **02.11.2026** | https://github.com/kiwih/cubeide-sd-card → `Middlewares/Third_Party/sd_spi_kiwih/`. Дві правки, як радить README драйвера: (1) `#include "stm32f3xx_hal.h"` → `#include "main.h"`; (2) дільники такту `FCLK_SLOW` = /128 (48 МГц / 128 = 375 кГц) і `FCLK_FAST` = /16 (3 МГц). Ліцензія — у заголовках файлів (© 2014 ChaN, © 2017 kiwih: «free software, no restriction on use») і `LICENSE` від ST (BSD-3-подібна, лише для МК ST) |
| FatFs (лише заголовки) | **R0.12c** | ST Middleware FatFs V2.1.5 з пакета STM32CubeF4 V1.28.3 → `Middlewares/Third_Party/FatFs/src/`: `integer.h`, `diskio.h`, `ff.h`, `ff_gen_drv.h`, `ffconf.h` (= `ffconf_template.h`); ліцензія `st_license.txt` (BSD-3). `ff.c` не компілюється |
| Docker-образ збірки | `ubuntu:22.04` | `docker/Dockerfile` |
| arm-none-eabi-gcc | 10.3.1 (пакет `15:10.3-2021.07-4`) | apt Ubuntu 22.04 |
| newlib (nano) | 3.3.0 | `libnewlib-arm-none-eabi 3.3.0-1.3` |
| gcc (хост) | 11.4.0 | apt |
| gcovr | 5.0 | apt |
| sigrok-cli | 0.7.2 | apt |
| STM32CubeMX | 6.17.0, пакет FW_C0 V1.4.1 | `firmware.ioc` (`MxCube.Version`) |

## 10. Попередження компілятора

- Власний код (Core, Platform — разом із `platform_sd.c`, Devices, App): `-Wall -Wextra -Werror`.
- Вендорський і сторонній код (`Drivers/`, `system_stm32c0xx.c`, `Middlewares/Third_Party/sd_spi_kiwih/user_diskio_spi.c`):
  лише `-Wall`. Розділення — target-specific змінна `WARNINGS` у `firmware/Makefile` (`$(OWN_OBJECTS): WARNINGS = …`),
  тобто послаблення стосується тільки файлів ST і готового драйвера SD.
- Хостові тести: `-Wall -Wextra -Werror`.
- `make clean && make build` у Docker: **0 попереджень** (перевірено `grep -ci warning`).

## 11. Бюджет пам'яті

### ЛР4 (FreeRTOS, ті самі FR і вимірювання)

| | Розмір | З доступного |
|---|---|---|
| Flash (`--print-memory-usage`) | 32 720 Б: ядро FreeRTOS ≈ 4,4 КБ, виконавчий шар `Rtos/` ≈ 2,4 КБ, сервіси ОС у платформі ≈ 0,6 КБ (розклад без LTO — `docs/comparison.md` § 3) | **99,85 %** з 32 КБ, вільно 48 Б |
| RAM статично (data + bss) | 11 468 Б, з них heap ОС 6 304 Б (стеки 9 задач 4 800, TCB 720, черги 464, м'ютекси 216) і `g_app` 4 188 Б | 93 % з 12 КБ |
| + резерв MSP (лінкер, мінімум 384 Б) | 11 856 Б; для MSP фактично 816 Б (вся RAM після `.bss`) | **96,5 %** |
| Стеки задач: статична оцінка / виміряний максимум | `tools/stack_report.py` (граф викликів GCC після LTO + 64 Б контексту) / `uxTaskGetStackHighWaterMark` (команда `tasks`) — таблиця в `docs/rtos-design.md` § 2 | heap вільно 96 Б |

Місце під ядро звільнено, а не знайдено: ініціалізація периферії на регістрах замість HAL (−8,3 КБ), shim `HAL_SPI`
для драйвера SD, без знакового ділення з libgcc, власний облік часу задач замість `configGENERATE_RUN_TIME_STATS`,
heap_1, `configASSERT` вимкнено. Детально — `docs/lab4-report.md`, `docs/metrics/lr4/memory.txt`.

### ЛР3 (super loop з усіма FR і вимірюванням)

| | Розмір | З доступного |
|---|---|---|
| Flash (`--print-memory-usage`) | 32 228 Б (`.text` 27 484 + `.rodata` 4 428 + вектори 192 + `.data` 116 + 8) | **98,35 %** з 32 КБ, вільно 540 Б |
| RAM статично (data + bss) | 5 352 Б (116 + 5 236), з них `g_app` 4 364 Б: кадр OLED 1 024, трасування 1 024, сектор журналу 512, робочий сектор 512 | 44 % з 12 КБ |
| + купа 0 і стек 0x600 (резерв лінкера) | 6 888 Б | 56 % |
| Стек: статична оцінка / виміряний | 1 180 Б (граф викликів GCC після LTO, `make mem-report`) / 860 Б (S3, stack painting) | резерв 1 536 Б |

Щоб 13 FR і вимірювальний модуль (38,5 КБ у першій збірці, переповнення на 5,7 КБ) вмістилися: LTO (`-Os -flto`,
−3,3 КБ), `App/fmt.c` замість `vsnprintf` newlib (≈ 2,8 КБ разом із `malloc`), АЦП і передача UART на регістрах, TIM14
і TIM16 без HAL, без люксів у self-test і без команд bring-up ЛР2. Купа не потрібна (`malloc` не лінкується), тому її
резерв 512 Б віддано стеку. Детально — `docs/lab3-report.md` §5, `docs/metrics/memory.txt`.

### ЛР2

| | Розмір | З доступного |
|---|---|---|
| Flash (text + data) | 27 232 Б (27 108 + 124) | 83,1 % з 32 КБ |
| RAM статично (data + bss) | 4 096 Б (124 + 3 972; з них 512 Б — буфер сектора SD) | 33 % з 12 КБ |
| + купа 0x200 і стек 0x400 (резерв лінкера) | 5 632 Б | 46 % |

Вільної flash лишається ~5 КБ (32 768 − 27 232 = 5 536 Б), тому повний FatFs (~8–10 КБ коду) не підключено (§2).

Перша версія ЛР2 не влізла у flash: 45,0 КБ, переповнення на 12,5 КБ. Що прибрано:

| Що | Економія | Як |
|---|---|---|
| `powf` + soft-float | ≈ 6 КБ | `Devices/ldr.c`: log2/exp2 у фіксованій комі Q16. Точність — до 0,2 % проти `pow()` (тест `test_lux_matches_float_reference`) |
| stdio newlib (`printf`, `setvbuf`, `malloc`) | ≈ 4 КБ | `Error_Handler` пише через `HAL_UART_Transmit`; `strtok`/`strtol` у CLI замінено власним розбором |
| 64-бітне ділення | ≈ 1,3 КБ | `quadrant.c`, `ldr.c` — 32-бітна арифметика з доведеними межами |
| `HAL_UART_IRQHandler` + RxISR | ≈ 2,9 КБ | власний обробник RXNE у Platform |
| HAL-передачі I²C | ≈ 2,1 КБ | регістровий драйвер (заради Wokwi, економія — побічний ефект) |

## 12. Тестування

- `make test` — 10 наборів, **93 тести** (`test_ldr` 7, `test_quadrant` 6, `test_servo` 4, `test_mpu6050` 9,
  `test_ssd1306` 5, `test_perf` 9, `test_control` 11, `test_button` 9, `test_logbook` 6, `test_app` 27), без плати й
  без ARM-тулчейну. У ЛР2 було 6 наборів і 51 тест.
- `make coverage` — gcovr для App/ і Devices/: **98,4 % рядків (1 639 з 1 666), 89,4 % гілок (858 з 960)** (ЛР2 — 95,1 % і
  82,3 %). Поріг команди:
  ≥ 90 % рядків для Devices і App. Це код, який можна перевірити без заліза, і кожен непокритий рядок має бути свідомим
  вибором.
- Test doubles:
  - `fake_i2c` — **fake** (робоча модель регістрового файлу) і водночас **spy** (журнал транзакцій, за яким перевіряється
    послідовність: WHO_AM_I → PWR_MGMT_1 → ACCEL_CONFIG → GYRO_CONFIG);
  - `fake_hw` — **stub**-и часу (у ЛР3 — мікросекунди з кроком на кожне читання, щоб тест бачив «тривалість»),
    ШІМ, АЦП, GPIO, черги фронтів кнопки й міток CR консолі, генератора, `sys_t` (стек, heap), консолі з ін'єкцією
    помилок, а також `fake_sd` — **fake** блокового пристрою `block_dev_t` (128 секторів у пам'яті, адреса за модулем) з
    режимами відмов: ініціалізація, ємність 0, помилка запису (зокрема після N успішних — для журналу), помилка
    читання, зіпсований біт при читанні. На ньому працюють `test_selftest_sd_absent`,
    `test_selftest_sd_errors_by_step`, `test_selftest_sd_uses_last_sector` і `test_cli_sd`.
  - **Mock** (CMock з наперед заданими очікуваннями) не використано. Він потрібен там, де послідовність важлива, а
    повторити поведінку пристрою дорого: наприклад, якби тестувати ініціалізацію картки SD на рівні байтів — «драйвер
    має надіслати CMD0, дочекатися R1 = 01, надіслати CMD8 і перевірити шаблон 0xAA в R7, повторювати CMD55 + ACMD41,
    доки R1 не стане 00, і лише після CMD58 перемкнути такт на 3 МГц». Цей протокол веде готовий драйвер kiwih, прив'язаний до
    HAL, тому хостовими тестами він не покривається: його перевіряють self-test у симуляції й запис аналізатора
    `spi_sd_init_write_read.vcd`. Для I²C-драйверів роль mock виконує журнал фейку.
- Тестові вектори з записів аналізатора: кадр ініціалізації SSD1306, 14 байт MPU-6050, сектор SD 16383 (`head=48454C49…`,
  «HELIOSTAT LR2 #1»), рядки self-test з UART-логу, коди АЦП ↔ люкси, ширини PWM ↔ кути. Деталі — `docs/lab2-report.md` §6.
- Пункт методички «послідовність команд до SPI flash»: флеш у продукті більше немає, аналог — послідовність команд SD у
  записі аналізатора (CMD0 → CMD8 → CMD55/ACMD41 → CMD58 → CMD9 → CMD24 → CMD17).
- Свідомо не покрито тестами: `Core/` (згенерований код і HAL), `Platform/` (тонкі обгортки над регістрами й драйвером
  SD, перевіряються записами аналізатора й self-test у симуляції), `Middlewares/` (готовий сторонній код; драйвер SD
  перевіряється так само).
