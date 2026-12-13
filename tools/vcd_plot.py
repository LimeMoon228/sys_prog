#!/usr/bin/env python3
"""Часова діаграма з запису логічного аналізатора Wokwi (VCD) — для звіту: кілька записів одне під одним.

  python tools/vcd_plot.py OUT.png FILE.vcd[::ПІДПИС] [FILE2.vcd[::ПІДПИС] ...]
          [--channels CTRL,LONG,BTN,REACT] [--anchor LONG | --anchor-cmd "log dump" --nth 3]
          [--before 0.3] [--after 1.2] [--title "..."]

Для кожного запису вікно відраховується від якоря: --anchor-cmd — кінець n-ї команди з цим текстом, декодованої з
UART_RX (однаковий момент сценарію в обох прошивках); інакше — перший фронт наростання каналу --anchor після --skip
секунд, не коротший за --min-width (у ЛР4 пін LONG ділять дамп і кадр OLED, тож якір за командою надійніший).
Час — від якоря, мс (шкала VCD Wokwi — 1 нс). Розбір VCD — той самий, що у vcd_measure.py.
"""
import os
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vcd_measure as vm  # noqa: E402


def level_at(tr, t):
    v = 0
    for tt, vv in tr:
        if tt > t:
            break
        v = vv
    return v


def first_rise(tr, after_ns, min_width_ns=0):
    prev = 0
    for i, (t, v) in enumerate(tr):
        if v == 1 and prev == 0 and t >= after_ns:
            nxt = next((tt for tt, vv in tr[i + 1:] if vv == 0), None)
            if nxt is None or nxt - t >= min_width_ns:
                return t
        prev = v
    return None


def main():
    a = sys.argv[1:]
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if len(a) < 2:
        print(__doc__)
        return 2

    def opt(name, default):
        return a[a.index(name) + 1] if name in a else default

    out = a[0]
    valued = {"--channels", "--anchor", "--before", "--after", "--skip", "--min-width", "--title", "--anchor-cmd",
              "--nth"}
    files, i = [], 1
    while i < len(a):
        if a[i] in valued:
            i += 2
            continue
        files.append(a[i])
        i += 1
    chans = opt("--channels", "CTRL,LONG,BTN,REACT").split(",")
    anchor = opt("--anchor", "LONG")
    before = float(opt("--before", "0.3"))
    after = float(opt("--after", "1.2"))
    skip = float(opt("--skip", "0"))
    min_w = float(opt("--min-width", "0.5"))   # с: «довгий» імпульс якоря (дамп), а не короткий запис сектора
    title = opt("--title", "")
    anchor_cmd = opt("--anchor-cmd", "")
    nth = int(opt("--nth", "1"))
    fig, axes = plt.subplots(len(files), 1, figsize=(12, 1.0 + 1.25 * len(files) * len(chans) / 4), squeeze=False)
    for ax, spec in zip(axes[:, 0], files):
        path, _, label = spec.partition("::")
        sig = vm.parse(path)
        if anchor_cmd:
            hits = [t1 for _, t1, txt in vm.rx_lines(sig) if txt.strip("?") == anchor_cmd]
            t0 = hits[nth - 1] if len(hits) >= nth else None
        else:
            t0 = first_rise(sig.get(anchor, []), int(skip * 1e9), int(min_w * 1e9))
        if t0 is None:
            print("%s: немає якоря" % path)
            continue
        lo, hi = t0 - int(before * 1e9), t0 + int(after * 1e9)
        for k, ch in enumerate(chans):
            tr = sig.get(ch, [])
            xs, ys = [(lo - t0) / 1e6], [level_at(tr, lo)]
            for t, v in tr:
                if lo < t < hi:
                    xs += [(t - t0) / 1e6, (t - t0) / 1e6]
                    ys += [ys[-1], v]
            xs.append((hi - t0) / 1e6)
            ys.append(ys[-1])
            base = (len(chans) - 1 - k) * 1.5
            ax.plot(xs, [base + 0.9 * y for y in ys], lw=0.8, color="C%d" % k)
            ax.text((lo - t0) / 1e6, base + 0.45, ch + " ", ha="right", va="center", fontsize=8)
        ax.set_yticks([])
        ax.set_xlim((lo - t0) / 1e6, (hi - t0) / 1e6)
        ax.set_title(label or os.path.basename(path), fontsize=9, loc="left")
        ax.grid(axis="x", color="#eee")
    axes[-1, 0].set_xlabel("час від %s, мс (аналізатор Wokwi)" % (("кінця команди «%s» №%d" % (anchor_cmd, nth))
                                                                  if anchor_cmd else "початку " + anchor))
    if title:
        fig.suptitle(title, fontsize=10)
    fig.tight_layout()
    fig.savefig(out, dpi=150)
    print("saved", out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
