#!/usr/bin/env python3
"""Статична оцінка глибини стека з графа викликів GCC (-fcallgraph-info=su) після LTO.

  python tools/stack_report.py FILE.ci [--top 15]

GCC пише граф у форматі VCG: вузол — функція з розміром кадру, ребро — виклик. Непрямі виклики (через вказівники
на функції в інтерфейсах Interfaces/) GCC позначає вузлом __indirect_call; тут вони розкриваються консервативно —
максимумом по реалізаціях інтерфейсів у Platform (PLATFORM нижче), а в main — ще й по задачах головного циклу.

ЛР3 (super loop): глибина = найглибший ланцюжок від main + вкладення переривань: на Cortex-M0+ апаратний кадр
винятку — 32 Б, а вкладатися можуть лише переривання з вищим пріоритетом: SysTick (3) <- TIM16 (1) <- {TIM14, EXTI,
USART2} (0).

ЛР4 (FreeRTOS): якщо в графі є задачі (t_ctrl, t_cli, ...), для кожної рахується власний стек: найглибший ланцюжок
від функції задачі + 64 Б кадру контексту (апаратний кадр 32 Б і r4–r11, 32 Б, кладуться на стек задачі, коли її
перериває переривання чи витісняє інша задача). Обробники переривань на ОС виконуються на MSP — для нього окремий
підсумок (вкладення як у ЛР3; PendSV і SysTick ядра — найнижчий пріоритет). Непрямий виклик задачі продукту
(app_step -> tasks[t]) розкривається лише задачами, які ця задача ОС справді виконує (TASK_MAP), а виклики драйвера
SD — лише для задач, що працюють з карткою (SD_TASKS): інакше оцінка кожної задачі містила б найглибший шлях SD.
Це верхня межа; фактичний максимум — команда tasks (free_min_words, uxTaskGetStackHighWaterMark).
"""
import re
import sys

PLATFORM = [
    # Platform: реалізації інтерфейсів (непрямі виклики з будь-якого місця)
    "time_millis", "time_micros", "time_delay", "gpio_write", "pwm_set", "pwm_get", "adc_read", "button_pop",
    "button_level", "console_write", "console_read_char", "console_pop_eol", "console_rx_dropped", "stim_start",
    "stim_remaining", "sys_stack_used", "sys_stack_size", "sys_heap_used", "sys_timer_wraps", "sys_reset",
    "i2c_probe", "i2c_write", "i2c_write_read",
    # ЛР4: сервіси ОС через ті самі інтерфейси (console_t.lock, sys_t.lock/res_lock, i2c_bus_t.lock, msgq_t)
    "platform_console_lock", "platform_console_unlock", "platform_sys_lock", "platform_sys_unlock",
    "platform_res_lock", "platform_res_unlock", "i2c_lock", "i2c_unlock", "q_send", "q_receive",
    "cli_ext", "os_report", "os_reset",
]
SD = ["sd_init", "sd_read", "sd_write", "sd_sector_count"]
# App: таблиця задач головного циклу — непрямо їх викликає лише app_loop (після LTO вбудований у main)
TASKS = ["task_cli", "task_btn", "task_ctrl", "task_imu", "task_oled", "task_led", "task_log", "task_tlm"]
ISR_LEVELS = [["SysTick_Handler"], ["TIM16_IRQHandler"],
              ["TIM14_IRQHandler", "EXTI4_15_IRQHandler", "USART2_IRQHandler"]]
EXC_FRAME = 32
# ЛР4: задача ОС -> задачі продукту, які вона виконує через app_step (Rtos/rtos_app.c)
TASK_MAP = {
    "t_ctrl": ["task_ctrl", "task_led"], "t_btn": ["task_btn"], "t_imu": ["task_imu"], "t_cli": ["task_cli"],
    "t_log": ["task_log"], "t_oled": ["task_oled"], "t_tlm": ["task_tlm"], "t_longop": [], "prvIdleTask": [],
}
SD_TASKS = {"t_log", "t_longop", "t_cli"}   # cli: команди log/selftest розбирає той самий cli_execute
CTX_FRAME = 64

# ЛР4: цілі непрямих викликів за місцем виклику (функцією, що викликає), з коду App/Devices/Rtos. Загальне правило
# ЛР3 («будь-яка реалізація інтерфейсу») тут дало б кожній задачі найглибший шлях системи (cli_ext -> os_report ->
# printf, драйвер SD), бо після LTO у графі лишається один вузол __indirect_call без типу вказівника
TIME = ["time_millis", "time_micros"]
I2C = ["i2c_probe", "i2c_write", "i2c_write_read", "i2c_lock", "i2c_unlock"]
INDIRECT = {
    "app_lock": ["platform_sys_lock"], "app_unlock": ["platform_sys_unlock"],
    "app_log_lock": ["platform_res_lock"], "app_log_unlock": ["platform_res_unlock"],
    "app_log_event": ["q_send", "platform_res_lock", "platform_res_unlock"] + SD,
    "app_ms": ["time_millis"], "app_us": ["time_micros"], "app_probe": ["gpio_write"],
    "app_printf": ["platform_console_lock", "platform_console_unlock"], "con_flush": ["console_write"],
    "put": ["con_flush"], "app_read_ldr": ["adc_read"],
    "app_stats_reset": ["console_rx_dropped", "os_reset"],
    "check_servo": ["pwm_get", "pwm_set"] + TIME, "servo_get_angle": ["pwm_get"], "servo_set_angle": ["pwm_set"],
    "cli_execute": ["cli_ext", "os_report", "sys_reset", "stim_start", "stim_remaining", "sys_timer_wraps",
                    "console_rx_dropped", "platform_res_lock", "platform_res_unlock"] + TIME + SD,
    "cmd_mem": ["sys_stack_used", "sys_stack_size", "sys_heap_used", "os_report"],
    "first_seq": SD, "log_write_rec": ["platform_res_lock", "platform_res_unlock", "gpio_write"] + TIME + SD,
    "mpu6050_read": I2C, "mpu6050_read_id": I2C, "write_reg": I2C, "send_cmds": I2C, "ssd1306_init": I2C,
    "oled_send": I2C + ["gpio_write"] + TIME,
    "selftest_run": [p for p in PLATFORM if p not in ("cli_ext", "os_report", "os_reset")] + SD,
    "t_longop": [p for p in PLATFORM if p not in ("cli_ext", "os_report", "os_reset")] + SD,
    "task_btn": ["button_pop", "button_level", "q_send"] + TIME, "task_cli": ["console_read_char", "console_pop_eol"],
    "task_ctrl": ["adc_read", "pwm_set", "pwm_get", "gpio_write", "sys_timer_wraps", "q_send"] + TIME,
    "task_led": ["gpio_write"], "task_log": ["platform_res_lock", "platform_res_unlock", "q_receive"] + TIME + SD,
    "task_longop": ["q_receive"] + TIME,
}
GENERIC = TIME + ["gpio_write", "console_write"]   # інші місця непрямого виклику (у графі їх немає — запас)


def parse(path):
    frame, edges = {}, {}
    node_re = re.compile(r'node: \{ title: "(?:[^"]*:)?([^":]+)" label: "[^\\]*\\n[^\\]*\\n(\d+) bytes')
    edge_re = re.compile(r'edge: \{ sourcename: "(?:[^"]*:)?([^":]+)" targetname: "(?:[^"]*:)?([^":]+)"')
    for line in open(path, encoding="utf-8", errors="replace"):
        m = node_re.search(line)
        if m:
            name = m.group(1).split(".")[0]
            frame[name] = max(frame.get(name, 0), int(m.group(2)))
            continue
        m = edge_re.search(line)
        if m:
            src = m.group(1).split(".")[0]
            dst = m.group(2).split(".")[0]
            edges.setdefault(src, set()).add(dst)
    return frame, edges


def depth(fn, frame, edges, memo, stack, indirect=None):
    """indirect — список цілей непрямого виклику; None — як у ЛР3 (PLATFORM + SD, у main ще й TASKS)."""
    if fn in memo:
        return memo[fn]
    if fn in stack:
        return (0, [fn + "(рекурсія)"])
    stack.add(fn)
    best = (0, [])
    for callee in edges.get(fn, ()):
        if callee == "__indirect_call":
            if indirect is None:
                targets = PLATFORM + SD + (TASKS if fn in ("main", "app_loop") else [])
            elif fn in ("run", "app_step"):
                targets = indirect   # app_step -> tasks[t]: задачі продукту цієї задачі ОС
            else:
                targets = INDIRECT.get(fn, GENERIC)
                targets = [t for t in targets if t not in SD or any(s in indirect for s in SD)]
            for t in targets:
                if t in frame and t != fn:
                    d = depth(t, frame, edges, memo, stack, indirect)
                    if d[0] > best[0]:
                        best = d
        else:
            d = depth(callee, frame, edges, memo, stack, indirect)
            if d[0] > best[0]:
                best = d
    stack.discard(fn)
    res = (frame.get(fn, 0) + best[0], [fn] + best[1])
    memo[fn] = res
    return res


def isr_report(frame, edges):
    memo = {}
    isr_total = 0
    for level in ISR_LEVELS:
        best = max((depth(f, frame, edges, memo, set()) for f in level if f in frame), default=(0, []))
        isr_total += best[0] + EXC_FRAME
        print("Переривання %s: %d Б + %d Б апаратний кадр  [%s]" % ("/".join(level), best[0], EXC_FRAME,
                                                                      " -> ".join(best[1])))
    return isr_total


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    frame, edges = parse(sys.argv[1])
    top = int(sys.argv[sys.argv.index("--top") + 1]) if "--top" in sys.argv else 15
    print("Найбільші кадри стека (static, Б):")
    for name, sz in sorted(frame.items(), key=lambda x: -x[1])[:top]:
        print("  %5d  %s" % (sz, name))

    if any(t in frame for t in TASK_MAP):
        print("\nЛР4: стек кожної задачі = найглибший ланцюжок + %d Б кадру контексту" % CTX_FRAME)
        for entry, app_tasks in TASK_MAP.items():
            if entry not in frame:
                continue
            targets = (SD if entry in SD_TASKS else []) + app_tasks
            d, path = depth(entry, frame, edges, {}, set(), targets)
            print("  %-12s %4d Б (%3d слів)  %s" % (entry, d + CTX_FRAME, (d + CTX_FRAME + 3) // 4,
                                                   " -> ".join("%s(%d)" % (f, frame.get(f, 0)) for f in path)))
        print("\nMSP (лише переривання; main до старту планувальника — окремо):")
        isr_total = isr_report(frame, edges)
        main_d, main_path = depth("main", frame, edges, {}, set(), SD)
        print("main до vTaskStartScheduler: %d Б  [%s]" % (main_d, " -> ".join(main_path)))
        print("\nСтатична оцінка MSP: max(main %d, переривання %d) = %d Б" % (main_d, isr_total,
                                                                            max(main_d, isr_total)))
        return 0

    memo = {}
    main_d, main_path = depth("main", frame, edges, memo, set())
    print("\nНайглибший ланцюжок від main: %d Б" % main_d)
    print("  " + " -> ".join("%s(%d)" % (f, frame.get(f, 0)) for f in main_path))
    isr_total = isr_report(frame, edges)
    print("\nСтатична оцінка: main %d + переривання %d = %d Б" % (main_d, isr_total, main_d + isr_total))
    return 0


if __name__ == "__main__":
    sys.exit(main())
