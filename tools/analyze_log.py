#!/usr/bin/env python3
"""Розбір логів UART прошивки (ЛР3, ЛР4): рядки STAT/JIT/HIST/LOAD/UART/MEM (команда stats), EVT (команда trace),
LOG (команда log dump); ЛР4 — ще TASK/STACK/HEAP/OS і STAT tick/ctx/i2c_wait (команда tasks і кінець stats).
Усі часи — з МК (TIM14, мкс), час прибуття на хості не використовується.

  python tools/analyze_log.py LOG                 зведення останнього блоку stats + затримки з trace
  python tools/analyze_log.py LOG --all-stats     усі блоки stats по порядку (кожна фаза сценарію)
  python tools/analyze_log.py LOG --json          те саме в JSON
  python tools/analyze_log.py LOG --logcheck      цілісність журналу з виводу log dump: CRC, розриви seq

Затримки з trace: відпускання кнопки (bup) -> реакція (breact); прийом CR (rx) -> початок команди (cstart);
команда sun (стрибок сонця) -> перший lock після неї (час встановлення, FR-03).
"""
import json
import re
import statistics
import sys

KV = re.compile(r"(\w+)=(\S+)")


def kv(line):
    return {k: v for k, v in KV.findall(line)}


def num(v):
    try:
        return int(v)
    except ValueError:
        return v


def split_stats_blocks(lines):
    blocks, cur = [], None
    for ln in lines:
        if ln.startswith("STATS "):
            cur = {"header": {k: num(v) for k, v in kv(ln).items()}, "stat": {}, "jit": {}, "hist": {}}
            blocks.append(cur)
        elif cur is None:
            continue
        elif ln.startswith("STAT "):
            d = {k: num(v) for k, v in kv(ln).items()}
            cur["stat"][d.pop("name")] = d
        elif ln.startswith("JIT "):
            d = {k: num(v) for k, v in kv(ln).items()}
            cur["jit"][d.pop("name")] = d
        elif ln.startswith("HIST "):
            d = kv(ln)
            cur["hist"][d["name"]] = {"over": int(d["over"]), "bins": [int(x) for x in d["n"].split(",")]}
        elif ln.startswith(("LOAD ", "UART ", "MEM ")):
            cur[ln.split()[0].lower()] = {k: num(v) for k, v in kv(ln).items()}
    return blocks


OS_STAT = ("tick", "ctx", "i2c_wait")


def os_blocks(lines):
    """ЛР4: блоки звіту ОС — рядки TASK (кожна задача), STACK, HEAP, OS, STAT tick/ctx/i2c_wait."""
    blocks, cur = [], None
    for ln in lines:
        if ln.startswith("TASK "):
            d = {k: num(v) for k, v in kv(ln).items()}
            if cur is None or d.get("name") == "ctrl":
                cur = {"tasks": {}, "stat": {}}
                blocks.append(cur)
            cur["tasks"][d.pop("name")] = d
        elif cur is not None and ln.startswith(("STACK ", "HEAP ", "OS ")):
            cur[ln.split()[0].lower()] = {k: num(v) for k, v in kv(ln).items()}
        elif cur is not None and ln.startswith("STAT ") and kv(ln).get("name") in OS_STAT:
            d = {k: num(v) for k, v in kv(ln).items()}
            cur["stat"][d.pop("name")] = d
        elif cur is not None and ln and not ln.startswith("STAT "):
            cur = None
    for b in blocks:   # частка CPU кожної задачі у вікні від stats reset (прошивка друкує run_us і window_us)
        win = b.get("os", {}).get("window_us")
        for d in b["tasks"].values():
            if isinstance(win, int) and win >= 1000 and isinstance(d.get("run_us"), int):
                d.setdefault("cpu_pm", d["run_us"] * 1000 // win)
    return blocks


def trace_events(lines):
    ev = []
    for ln in lines:
        if ln.startswith("EVT "):
            d = kv(ln)
            ev.append((int(d["t_us"]), d["name"], int(d.get("arg", 0))))
    return ev


def pair_latency(ev, start, end, limit_us=30_000_000):
    out, t0 = [], None
    for t, name, _ in ev:
        if name == start:
            t0 = t
        elif name == end and t0 is not None:
            if t - t0 <= limit_us:
                out.append(t - t0)
            t0 = None
    return out


def summary(vals):
    if not vals:
        return {"n": 0}
    s = sorted(vals)
    p99 = s[min(len(s) - 1, int(round(0.99 * (len(s) - 1))))]
    return {"n": len(s), "min": s[0], "median": statistics.median(s), "p99": p99, "max": s[-1]}


def logcheck(lines):
    seqs, bad = [], []
    for ln in lines:
        if ln.startswith("LOG seq="):
            d = kv(ln)
            s = int(d["seq"])
            if d.get("bad") == "crc":
                bad.append(s)
            else:
                seqs.append(s)
    seqs_all = sorted(set(seqs + bad))
    gaps = [(a, b) for a, b in zip(seqs_all, seqs_all[1:]) if b != a + 1]
    return {"records": len(seqs) + len(bad), "crc_ok": len(seqs), "crc_bad": bad, "seq_gaps": gaps,
            "first": seqs_all[0] if seqs_all else None, "last": seqs_all[-1] if seqs_all else None}


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")   # консоль Windows (cp1251) не має ≤, ±
    a = sys.argv[1:]
    if not a:
        print(__doc__)
        return 2
    lines = [ln.strip() for ln in open(a[0], encoding="utf-8", errors="replace").read().replace("\r", "").split("\n")]
    if "--logcheck" in a:
        print(json.dumps(logcheck(lines), ensure_ascii=False))
        return 0
    blocks = split_stats_blocks(lines)
    ev = trace_events(lines)
    res = {
        "stats": blocks if "--all-stats" in a else (blocks[-1:] if blocks else []),
        "trace": {
            "events": len(ev),
            "btn_latency_us": summary(pair_latency(ev, "bup", "breact")),
            "cli_latency_us": summary(pair_latency(ev, "rx", "cstart")),
            "settle_us": summary(pair_latency(ev, "sun", "lock")),
        },
    }
    osb = os_blocks(lines)
    if osb:
        res["os"] = osb if "--all-stats" in a else osb[-1:]
    if "--json" in a:
        print(json.dumps(res, ensure_ascii=False))
        return 0
    for b in res["stats"]:
        h = b["header"]
        print("== stats build=%s ctrl_ms=%s oledmode=%s tlm=%s" % (h.get("build"), h.get("ctrl_ms"),
                                                                     h.get("oledmode"), h.get("tlm")))
        for name, d in b["stat"].items():
            if d.get("n"):
                print("  %-12s n=%-7s min=%-8s avg=%-8s max=%s" % (name, d["n"], d["min_us"], d["avg_us"], d["max_us"]))
        for name, d in b["jit"].items():
            print("  JIT %-6s n=%s jitter=%s..%s us out_of_tol=%s missed=%s" % (
                name, d["n"], d["min_us"], d["max_us"], d["out_of_tol"], d["missed"]))
        for k in ("load", "uart", "mem"):
            if k in b:
                print("  %s %s" % (k.upper(), b[k]))
    for b in res.get("os", []):
        print("== os %s" % b.get("os", {}))
        for name, d in b["tasks"].items():
            used = d.get("stack_words", 0) - d.get("free_min_words", 0)
            print("  TASK %-7s prio=%s cpu_pm=%-4s run_us=%-10s stack=%s used_max=%s free_min=%s" % (
                name, d.get("prio"), d.get("cpu_pm"), d.get("run_us"), d.get("stack_words"), used,
                d.get("free_min_words")))
        for k in ("stack", "heap"):   # STACK — ранні збірки ЛР4; далі MSP у рядку HEAP
            if k in b:
                print("  %s %s" % (k.upper(), b[k]))
        for name, d in b["stat"].items():
            print("  STAT %-8s n=%s min=%s avg=%s max=%s" % (name, d.get("n"), d.get("min_us"), d.get("avg_us"),
                                                           d.get("max_us")))
    print("== trace", res["trace"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
