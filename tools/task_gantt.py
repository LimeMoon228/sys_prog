#!/usr/bin/env python3
"""Хронологія задач FreeRTOS (діаграма Ганта) з буфера trace прошивки ЛР4.

  python tools/task_gantt.py LOG OUT.png [--from-us T0] [--to-us T1] [--title "..."]

Джерело — вивід команди trace після «swtrace on»: кожне перемикання контексту — рядок
«EVT t_us=<мкс> name=sw arg=<номер задачі>» (хук traceTASK_SWITCHED_IN, Rtos/rtos_app.c; час — TIM14 МК, 1 мкс).
Задача виконується від свого перемикання до наступного. Номери задач — порядок таблиці задач у rtos_app.c.
Інші події trace (кнопка, прийом команди, початок/кінець дампа, hog) — вертикальні мітки.
Без аргументів --from-us/--to-us показується весь інтервал, де є перемикання.
"""
import re
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

TASKS = ["ctrl", "btn", "imu", "cli", "log", "oled", "tlm", "longop", "IDLE"]
PRIO = {"ctrl": 6, "btn": 5, "imu": 4, "cli": 3, "log": 2, "oled": 1, "tlm": 1, "longop": 1, "IDLE": 0}
COLORS = {"ctrl": "#c0392b", "btn": "#e67e22", "imu": "#8e44ad", "cli": "#2980b9", "log": "#16a085",
          "oled": "#7f8c8d", "tlm": "#27ae60", "longop": "#2c3e50", "IDLE": "#d5d8dc"}
MARKS = {"bdown": "кнопка ↓", "bup": "кнопка ↑", "breact": "реакція", "rx": "CR команди", "cstart": "старт команди",
         "dump0": "dump: старт", "dump1": "dump: кінець", "hog0": "hog: старт", "hog1": "hog: кінець", "mode": "режим"}
EVT = re.compile(r"EVT t_us=(\d+) name=(\w+) arg=(\d+)")


def parse(path):
    sw, marks = [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        m = EVT.search(line)
        if not m:
            continue
        t, name, arg = int(m.group(1)), m.group(2), int(m.group(3))
        if name == "sw":
            sw.append((t, TASKS[arg] if arg < len(TASKS) else "IDLE"))
        elif name in MARKS:
            marks.append((t, name))
    return sw, marks


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")   # консоль Windows (cp1251) не має ≤, ±
    a = sys.argv[1:]
    if len(a) < 2:
        print(__doc__)
        return 2
    log, out = a[0], a[1]
    t0 = int(a[a.index("--from-us") + 1]) if "--from-us" in a else None
    t1 = int(a[a.index("--to-us") + 1]) if "--to-us" in a else None
    title = a[a.index("--title") + 1] if "--title" in a else "Хронологія задач FreeRTOS (trace МК)"
    sw, marks = parse(log)
    if len(sw) < 2:
        print("у логу немає перемикань (name=sw) — увімкніть swtrace on перед фрагментом")
        return 1
    t0 = sw[0][0] if t0 is None else t0
    t1 = sw[-1][0] if t1 is None else t1
    rows = sorted(TASKS, key=lambda n: (-PRIO[n], TASKS.index(n)))
    y = {n: len(rows) - 1 - i for i, n in enumerate(rows)}
    busy = {n: 0 for n in TASKS}
    fig, ax = plt.subplots(figsize=(13, 4.8))
    for (ta, name), (tb, _) in zip(sw, sw[1:]):
        lo, hi = max(ta, t0), min(tb, t1)
        if hi <= lo:
            continue
        busy[name] += hi - lo
        ax.broken_barh([((lo - t0) / 1000.0, (hi - lo) / 1000.0)], (y[name] - 0.4, 0.8),
                       facecolors=COLORS[name], edgecolor="none")
    for t, name in marks:
        if t0 <= t <= t1:
            x = (t - t0) / 1000.0
            ax.axvline(x, color="#555", lw=0.6, ls="--")
            ax.text(x, len(rows) - 0.35, MARKS[name], rotation=90, va="bottom", ha="right", fontsize=7, color="#333")
    ax.set_yticks([y[n] for n in rows])
    ax.set_yticklabels(["%s (%d)" % (n, PRIO[n]) for n in rows])
    ax.set_xlim(0, (t1 - t0) / 1000.0)
    ax.set_ylim(-0.6, len(rows) + 1.2)
    ax.set_xlabel("час від t_us=%d, мс (годинник МК)" % t0)
    ax.set_title(title, fontsize=10)
    ax.grid(axis="x", color="#eee")
    fig.tight_layout()
    fig.savefig(out, dpi=150)
    span = t1 - t0
    print("інтервал %.1f мс, перемикань %d" % (span / 1000.0, sum(1 for t, _ in sw if t0 <= t <= t1)))
    for n in rows:
        if busy[n]:
            print("  %-7s %8.2f мс  %5.1f %%" % (n, busy[n] / 1000.0, 100.0 * busy[n] / span))
    return 0


if __name__ == "__main__":
    sys.exit(main())
