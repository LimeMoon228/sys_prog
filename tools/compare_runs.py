#!/usr/bin/env python3
"""Таблиця порівняння ЛР3 / ЛР4 (методичка ЛР4 п. 7.3) з логів сценаріїв.

  python tools/compare_runs.py DIR_LR3 DIR_LR4 [--markdown]

У кожному каталозі — логи з однаковими назвами (S1_idle.log, S2_nominal.log, S3_worst.log, ...), записані
tools/wokwi_console.py на тому самому стенді. З останнього блоку stats кожного логу беруться однакові метрики
(розбір — tools/analyze_log.py), порівнюється max з max, min з min. Різниця — абсолютна (ЛР4 − ЛР3) і відносна.
«Краще» — за напрямком метрики (затримки, джитер, втрати — менше краще).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze_log as al  # noqa: E402

# (назва, функція з блоку stats і trace, одиниця, вимога PRD, менше — краще)
def _stat(name, field):
    return lambda b, tr: b["stat"].get(name, {}).get(field)


def _jit(name, field):
    return lambda b, tr: b["jit"].get(name, {}).get(field)


def _load(field):
    return lambda b, tr: b.get("load", {}).get(field)


def _uart(field):
    return lambda b, tr: b.get("uart", {}).get(field)


def _trace(key, field):
    return lambda b, tr: tr.get(key, {}).get(field)


METRICS = [
    ("ctrl: джитер max", _jit("ctrl", "max_us"), "мкс", "± 2 000 (FR-01)", True),
    ("ctrl: джитер min", _jit("ctrl", "min_us"), "мкс", "± 2 000 (FR-01)", False),
    ("ctrl: поза допуском", _jit("ctrl", "out_of_tol"), "шт", "0", True),
    ("ctrl: пропущені слоти", _jit("ctrl", "missed"), "шт", "0", True),
    ("imu: джитер max", _jit("imu", "max_us"), "мкс", "вибірка кожні 100 мс (FR-13)", True),
    ("imu: пропущені слоти", _jit("imu", "missed"), "шт", "0", True),
    ("кнопка: затримка max (bup → breact)", _trace("btn_latency_us", "max"), "мкс", "≤ 100 000 (FR-06)", True),
    ("кнопка: lat_btn max", _stat("lat_btn", "max_us"), "мкс", "≤ 100 000 (FR-06)", True),
    ("CLI: затримка max (CR → старт команди)", _stat("lat_cli", "max_us"), "мкс", "≤ 100 000", True),
    ("встановлення після стрибка сонця (sun → lock) max", _trace("settle_us", "max"), "мкс", "≤ 5 с (FR-03)", True),
    ("задача ctrl: час max", _stat("ctrl", "max_us"), "мкс", "—", True),
    ("задача imu: час max", _stat("imu", "max_us"), "мкс", "—", True),
    ("задача oled: час max", _stat("oled", "max_us"), "мкс", "—", True),
    ("задача cli: час max", _stat("cli", "max_us"), "мкс", "—", True),
    ("задача btn: час max", _stat("btn", "max_us"), "мкс", "—", True),
    ("запис сектора SD max", _stat("sd_write", "max_us"), "мкс", "≤ 5 000 (FR-08)", True),
    ("АЦП 4 канали max", _stat("adc4", "max_us"), "мкс", "—", True),
    ("завантаження CPU avg", _load("avg_pm"), "‰", "—", True),
    ("завантаження CPU max (вікно 1 с)", _load("max_pm"), "‰", "—", True),
    ("UART: втрачено байтів прийому", _uart("rx_drop"), "Б", "0", True),
    ("журнал: втрачено подій", _uart("evq_lost"), "шт", "0", True),
]
SCENARIOS = ["S1_idle", "S1b_idle_chunked", "S2_nominal", "S3_worst"]


def load(path):
    lines = [ln.strip() for ln in open(path, encoding="utf-8", errors="replace").read().replace("\r", "").split("\n")]
    blocks = al.split_stats_blocks(lines)
    ev = al.trace_events(lines)
    tr = {"btn_latency_us": al.summary(al.pair_latency(ev, "bup", "breact")),
          "cli_latency_us": al.summary(al.pair_latency(ev, "rx", "cstart")),
          "settle_us": al.summary(al.pair_latency(ev, "sun", "lock"))}
    return (blocks[-1] if blocks else None), tr


def fmt(v):
    if v is None:
        return "—"
    if isinstance(v, (int, float)):
        return "{:,}".format(v).replace(",", " ")
    return str(v)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")   # консоль Windows (cp1251) не має ≤, ±
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    if len(a) < 2:
        print(__doc__)
        return 2
    rows = []
    for sc in SCENARIOS:
        p3, p4 = os.path.join(a[0], sc + ".log"), os.path.join(a[1], sc + ".log")
        if not (os.path.exists(p3) and os.path.exists(p4)):
            continue
        (b3, t3), (b4, t4) = load(p3), load(p4)
        if b3 is None or b4 is None:
            continue
        for name, fn, unit, req, lower in METRICS:
            v3, v4 = fn(b3, t3), fn(b4, t4)
            if not isinstance(v3, int) or not isinstance(v4, int):
                continue
            if v3 == 0 and v4 == 0 and unit in ("шт", "Б"):
                diff, rel, best = "0", "—", "однаково"
            else:
                d = v4 - v3
                diff = ("+" if d > 0 else "") + fmt(d)
                rel = "—" if v3 == 0 else ("%+.0f %%" % (100.0 * d / abs(v3)))
                if d == 0:
                    best = "однаково"
                elif not lower:   # джитер min: краще — ближче до нуля
                    best = "ЛР4" if abs(v4) < abs(v3) else "ЛР3"
                else:
                    best = "ЛР4" if v4 < v3 else "ЛР3"
            rows.append((name, sc, fmt(v3), fmt(v4), diff, rel, unit, req, best))
    if "--markdown" in sys.argv:
        print("| Метрика | Сценарій | ЛР3 | ЛР4 | Різниця | Відносно | Од. | Вимога | Краще |")
        print("|---|---|---|---|---|---|---|---|---|")
        for r in rows:
            print("| " + " | ".join(r) + " |")
    else:
        for r in rows:
            print("%-44s %-17s %12s %12s %12s %8s %-4s %-26s %s" % r)
    return 0


if __name__ == "__main__":
    sys.exit(main())
