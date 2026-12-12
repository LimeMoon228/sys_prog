#!/usr/bin/env python3
"""Статична оцінка глибини стека з графа викликів GCC (-fcallgraph-info=su) після LTO.

  python tools/stack_report.py FILE.ci [--top 15]

GCC пише граф у форматі VCG: вузол — функція з розміром кадру, ребро — виклик. Непрямі виклики (через вказівники
на функції в інтерфейсах Interfaces/) GCC позначає вузлом __indirect_call; тут вони розкриваються консервативно —
максимумом по реалізаціях інтерфейсів у Platform (PLATFORM нижче), а в main — ще й по задачах головного циклу.
Глибина = найглибший ланцюжок від main + вкладення переривань: на Cortex-M0+ апаратний кадр винятку — 32 Б,
а вкладатися можуть лише переривання з вищим пріоритетом: SysTick (3) <- TIM16 (1) <- {TIM14, EXTI, USART2} (0).
"""
import re
import sys

PLATFORM = [
    # Platform: реалізації інтерфейсів (непрямі виклики з будь-якого місця)
    "time_millis", "time_micros", "time_delay", "gpio_write", "pwm_set", "pwm_get", "adc_read", "button_pop",
    "button_level", "console_write", "console_read_char", "console_pop_eol", "console_rx_dropped", "stim_start",
    "stim_remaining", "sys_stack_used", "sys_stack_size", "sys_heap_used", "sys_timer_wraps", "sys_reset",
    "i2c_probe", "i2c_write", "i2c_write_read", "sd_init", "sd_read", "sd_write", "sd_sector_count",
]
# App: таблиця задач головного циклу — непрямо їх викликає лише app_loop (після LTO вбудований у main)
TASKS = ["task_cli", "task_btn", "task_ctrl", "task_imu", "task_oled", "task_led", "task_log", "task_tlm"]
ISR_LEVELS = [["SysTick_Handler"], ["TIM16_IRQHandler"],
              ["TIM14_IRQHandler", "EXTI4_15_IRQHandler", "USART2_IRQHandler"]]
EXC_FRAME = 32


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


def depth(fn, frame, edges, memo, stack):
    if fn in memo:
        return memo[fn]
    if fn in stack:
        return (0, [fn + "(рекурсія)"])
    stack.add(fn)
    best = (0, [])
    for callee in edges.get(fn, ()):
        if callee == "__indirect_call":
            for t in PLATFORM + (TASKS if fn in ("main", "app_loop") else []):
                if t in frame and t != fn:
                    d = depth(t, frame, edges, memo, stack)
                    if d[0] > best[0]:
                        best = d
        else:
            d = depth(callee, frame, edges, memo, stack)
            if d[0] > best[0]:
                best = d
    stack.discard(fn)
    res = (frame.get(fn, 0) + best[0], [fn] + best[1])
    memo[fn] = res
    return res


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    frame, edges = parse(sys.argv[1])
    top = int(sys.argv[sys.argv.index("--top") + 1]) if "--top" in sys.argv else 15
    memo = {}
    main_d, main_path = depth("main", frame, edges, memo, set())
    print("Найбільші кадри стека (static, Б):")
    for name, sz in sorted(frame.items(), key=lambda x: -x[1])[:top]:
        print("  %5d  %s" % (sz, name))
    print("\nНайглибший ланцюжок від main: %d Б" % main_d)
    print("  " + " -> ".join("%s(%d)" % (f, frame.get(f, 0)) for f in main_path))
    isr_total = 0
    for level in ISR_LEVELS:
        best = max((depth(f, frame, edges, memo, set()) for f in level if f in frame), default=(0, []))
        isr_total += best[0] + EXC_FRAME
        print("Переривання %s: %d Б + %d Б апаратний кадр  [%s]" % ("/".join(level), best[0], EXC_FRAME,
                                                                      " -> ".join(best[1])))
    print("\nСтатична оцінка: main %d + переривання %d = %d Б" % (main_d, isr_total, main_d + isr_total))
    return 0


if __name__ == "__main__":
    sys.exit(main())
