#!/usr/bin/env python3
"""Вимірювання за записом логічного аналізатора Wokwi (VCD, шкала 1 нс) — незалежно від вимірювань у прошивці.

  python tools/vcd_measure.py FILE.vcd summary
  python tools/vcd_measure.py FILE.vcd period CTRL 50            період і джитер за фронтами наростання
  python tools/vcd_measure.py FILE.vcd width LONG                 тривалість імпульсів (високий рівень)
  python tools/vcd_measure.py FILE.vcd btn                        відпускання кнопки (BTN 0->1) -> фронт REACT
  python tools/vcd_measure.py FILE.vcd cli                        кінець стоп-біта CR на UART_RX -> фронт REACT
  python tools/vcd_measure.py FILE.vcd ... --from S --to S        лише вікно часу (секунди від початку запису)
  python tools/vcd_measure.py FILE.vcd ... --between "A" "B"      вікно від кінця команди A до початку команди B
                                                                  (команди декодуються з UART_RX, напр. "stats reset" "stats")
  python tools/vcd_measure.py FILE.vcd rx                         команди, надіслані в UART_RX, з часом
  python tools/vcd_measure.py FILE.vcd ... --json                 результат у JSON (для таблиць звіту)
  python tools/vcd_measure.py FILE.vcd crop OUT.vcd T0 T1         вирізати вікно [T0, T1] с (для docs/captures)

Канали — як у diagram.json (ЛР3): BTN (PC13), CTRL (PA8), REACT (PC6), LONG (PC7), UART_RX (PA3), UART_TX (PA2),
SDA (PB9), LED (PA5). Похибка — крок квантування Wokwi 25 нс (у записі), що на 3 порядки менше за вимірювані
інтервали (≥ 10 мкс).
"""
import json
import statistics
import sys


def parse(path):
    ids, names = {}, []
    sig = {}
    t = 0
    with open(path, encoding="ascii", errors="replace") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            if line.startswith("$var"):
                parts = line.split()
                ids[parts[3]] = parts[4]
                names.append(parts[4])
                sig[parts[4]] = []
            elif line[0] == "#":
                t = int(line[1:])
            elif line[0] in "01xz" and line[1:] in ids:
                name = ids[line[1:]]
                v = 1 if line[0] == "1" else 0
                tr = sig[name]
                if not tr or tr[-1][1] != v:
                    tr.append((t, v))
    return sig


def edges(tr, rising=True):
    want = 1 if rising else 0
    return [t for i, (t, v) in enumerate(tr) if v == want and i > 0]


def stats(vals_ns, unit=1000.0):
    if not vals_ns:
        return {"n": 0}
    v = sorted(x / unit for x in vals_ns)
    p99 = v[min(len(v) - 1, int(round(0.99 * (len(v) - 1))))]
    return {"n": len(v), "min": round(v[0], 1), "avg": round(statistics.mean(v), 1),
            "median": round(statistics.median(v), 1), "p99": round(p99, 1), "max": round(v[-1], 1)}


def window(times, t0, t1):
    return [t for t in times if t0 <= t <= t1]


def uart_decode(tr, baud=115200):
    """Мінімальний декодер 8N1 за переходами: повертає (початок старт-біта, кінець стоп-біта, байт), нс."""
    bit = 1e9 / baud
    out = []
    if not tr:
        return out

    def level_at(t):
        lo, hi = 0, len(tr) - 1
        if t < tr[0][0]:
            return 1
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if tr[mid][0] <= t:
                lo = mid
            else:
                hi = mid - 1
        return tr[lo][1]

    i = 0
    busy_until = -1
    while i < len(tr):
        t, v = tr[i]
        if v == 0 and t >= busy_until:
            byte = 0
            for b in range(8):
                if level_at(t + (1.5 + b) * bit):
                    byte |= 1 << b
            end = t + 10 * bit
            out.append((t, int(end), byte))
            busy_until = t + 9.5 * bit
        i += 1
    return out


def rx_lines(sig):
    """Рядки, прийняті МК по UART_RX: (час першого байта, кінець CR, текст), нс"""
    out, cur, t_first = [], "", None
    for t0, t1, b in uart_decode(sig["UART_RX"]):
        if b in (0x0D, 0x0A):
            if cur:
                out.append((t_first, t1, cur))
            cur, t_first = "", None
        else:
            if t_first is None:
                t_first = t0
            cur += chr(b) if 32 <= b < 127 else "?"
    return out


def next_after(times, t, limit_ns):
    lo, hi = 0, len(times)
    while lo < hi:
        mid = (lo + hi) // 2
        if times[mid] < t:
            lo = mid + 1
        else:
            hi = mid
    if lo < len(times) and times[lo] - t <= limit_ns:
        return times[lo]
    return None


def crop(path, out, t0_s, t1_s):
    """Вікно запису: стан усіх каналів на t0 + зміни до t1; час зсувається, щоб вікно починалося з 0"""
    t0, t1 = int(t0_s * 1e9), int(t1_s * 1e9)
    header, ids, state, body = [], [], {}, []
    in_header = True
    t = 0
    with open(path, encoding="ascii", errors="replace") as f:
        for line in f:
            s = line.strip()
            if not s:
                continue
            if in_header:
                header.append(s)
                if s.startswith("$var"):
                    ids.append(s.split()[3])
                if s.startswith("$enddefinitions"):
                    in_header = False
                continue
            if s[0] == "#":
                t = int(s[1:])
                if t > t1:
                    break
            elif s[1:] in ids:
                if t < t0:
                    state[s[1:]] = s[0]
                else:
                    body.append((t - t0, s))
    lines = header + ["#0"] + ["%s%s" % (state.get(i, "0"), i) for i in ids]
    last = None
    for tt, v in body:
        if tt != last:
            lines.append("#%d" % tt)
            last = tt
        lines.append(v)
    lines.append("#%d" % (t1 - t0))
    with open(out, "w", encoding="ascii", newline=chr(10)) as o:
        o.write(chr(10).join(lines) + chr(10))
    return len(body)


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        print(__doc__)
        return 2
    path, cmd = a[0], a[1]
    if cmd == "crop":
        n = crop(path, a[2], float(a[3]), float(a[4]))
        print("crop: %d змін у вікні %s..%s с -> %s" % (n, a[3], a[4], a[2]))
        return 0
    t_from = float(a[a.index("--from") + 1]) * 1e9 if "--from" in a else 0
    t_to = float(a[a.index("--to") + 1]) * 1e9 if "--to" in a else float("inf")
    as_json = "--json" in a
    sig = parse(path)
    res = {"file": path, "cmd": cmd}
    if "--between" in a:
        first, second = a[a.index("--between") + 1], a[a.index("--between") + 2]
        lines = rx_lines(sig)
        start = next((l for l in lines if l[2] == first), None)
        if start is None:
            print("команду %r у UART_RX не знайдено" % first)
            return 1
        t_from = start[1]
        end = next((l for l in lines if l[2] == second and l[0] > t_from), None)
        t_to = end[0] if end else float("inf")
        res["window_s"] = [round(t_from / 1e9, 3), round(t_to / 1e9, 3) if end else None]

    if cmd == "rx":
        res["lines"] = [[round(a0 / 1e9, 4), round(a1 / 1e9, 4), txt] for a0, a1, txt in rx_lines(sig)]
    elif cmd == "summary":
        end = max((tr[-1][0] for tr in sig.values() if tr), default=0)
        res["duration_s"] = round(end / 1e9, 3)
        res["transitions"] = {k: len(v) for k, v in sig.items()}
    elif cmd == "period":
        ch, nominal_ms = a[2], float(a[3])
        r = window(edges(sig[ch], True), t_from, t_to)
        d = [b - x for x, b in zip(r, r[1:])]
        jit = [x - nominal_ms * 1e6 for x in d]
        res.update({"channel": ch, "period_us": stats(d), "jitter_us_min": round(min(jit) / 1e3, 1) if jit else None,
                    "jitter_us_max": round(max(jit) / 1e3, 1) if jit else None,
                    "out_of_2ms": sum(1 for x in jit if abs(x) > 2e6),
                    "missed": sum(int(x // (nominal_ms * 1e6)) - 1 for x in d if x >= 2 * nominal_ms * 1e6)})
    elif cmd == "width":
        ch = a[2]
        tr = sig[ch]
        w = []
        for (t0, v0), (t1, _) in zip(tr, tr[1:]):
            if v0 == 1 and t_from <= t0 <= t_to:
                w.append(t1 - t0)
        res.update({"channel": ch, "width_us": stats(w)})
    elif cmd == "btn":
        rel = window(edges(sig["BTN"], True), t_from, t_to)
        react = edges(sig["REACT"], True)
        lat = []
        for t in rel:
            n = next_after(react, t, 5e9)
            if n is not None:
                lat.append(n - t)
        res.update({"releases": len(rel), "latency_us": stats(lat), "over_100ms": sum(1 for x in lat if x > 1e8),
                    "values_ms": [round(x / 1e6, 3) for x in lat]})
    elif cmd == "cli":
        rx = [b for b in uart_decode(sig["UART_RX"]) if b[2] in (0x0D, 0x0A) and t_from <= b[0] <= t_to]
        react = edges(sig["REACT"], True)
        lat = []
        for _, end, _ in rx:
            n = next_after(react, end, 30e9)
            if n is not None:
                lat.append(n - end)
        res.update({"eol": len(rx), "latency_us": stats(lat), "over_100ms": sum(1 for x in lat if x > 1e8),
                    "values_ms": [round(x / 1e6, 3) for x in lat]})
    else:
        print(__doc__)
        return 2

    if as_json:
        print(json.dumps(res, ensure_ascii=False))
    else:
        for k, v in res.items():
            if k != "values_ms":
                print("%s: %s" % (k, v))
    return 0


if __name__ == "__main__":
    sys.exit(main())
