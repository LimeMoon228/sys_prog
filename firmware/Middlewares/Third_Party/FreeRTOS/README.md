# FreeRTOS Kernel V10.3.1 (ЛР4)

Ядро операційної системи для прошивки ЛР4. Сторонній код: **не редагується**, правки — лише у
`Core/Inc/FreeRTOSConfig.h` і в коді виконавчого шару (`Rtos/`).

**Порт у збірці — не цей `port.c`, а його пристосована копія `Rtos/port_cm0_wokwi.c`.** Емулятор Cortex-M0+ у Wokwi
не маскує переривання бітом PRIMASK (PendSV, SysTick і переривання NVIC виконуються й після `cpsid i` — перевірено під
GDB, журнал проблем ЛР4), а оригінальний порт будує на PRIMASK критичні секції ядра. У копії критична секція додатково
вимикає переривання в NVIC, тік і перемикання задач усередині секції відкладаються до виходу з неї; зміни позначено
коментарем «Wokwi:». Оригінальний `Source/portable/GCC/ARM_CM0/port.c` лишається тут без змін (SHA-1 нижче) — для
перевірки й для збірки на реальну плату.

| | |
|---|---|
| Версія | **FreeRTOS Kernel V10.3.1** (`tskKERNEL_VERSION_NUMBER` у `Source/include/task.h`), офіційний реліз 02.2020 |
| Звідки | пакет STMicroelectronics **STM32CubeF4 V1.28.3**, каталог `Middlewares/Third_Party/FreeRTOS/Source` (ST постачає ядро без змін; власні правки ST стосуються лише обгорток CMSIS-RTOS, які сюди не скопійовано) |
| Що скопійовано | `tasks.c`, `queue.c`, `list.c`, `include/*.h` (без `FreeRTOSConfig_template.h`), порт `portable/GCC/ARM_CM0/` (`port.c`, `portmacro.h`), схема heap `portable/MemMang/heap_1.c` (об'єкти ОС створюються один раз при старті й не видаляються), `LICENSE` (MIT) |
| Чого немає | `timers.c`, `event_groups.c`, `stream_buffer.c`, `croutine.c`: продукт ними не користується (`configUSE_TIMERS 0`), а flash STM32C031C6 — 32 КБ |
| Порт | `GCC/ARM_CM0` — ядро Cortex-M0+ (ARMv6-M) у STM32C031C6. Методичка згадує `GCC/ARM_CM4F` — це порт для Cortex-M4 з FPU, на M0+ він не компілюється |

SHA-1 скопійованих файлів (для перевірки, що ядро не змінювали):

```
574aa1ddeabf8b7243702bae11380bfc9f0e54c7  Source/tasks.c
46f460d79170a6f0262fd0418856bc0c063e9f80  Source/queue.c
1fc4f5bd14ac102747685e43d52d1b5562332ce1  Source/list.c
ccc293ded911d21994720ba5b9693bbf1977fd8a  Source/portable/GCC/ARM_CM0/port.c
ed7f554e13e98fb0679aecf41494dd5d52578697  Source/portable/MemMang/heap_1.c
```

Офіційний репозиторій ядра — https://github.com/FreeRTOS/FreeRTOS-Kernel (реліз V10.3.1). Копію взято з пакета ST,
бо він уже встановлений разом зі STM32CubeMX і не потребує завантаження.
