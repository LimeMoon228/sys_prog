#!/usr/bin/env python3
"""Пам'ять прошивки за компонентами (ЛР4 п. 7.3: «розкласти пам'ять за компонентами»).

  python3 tools/mem_components.py ELF [ELF2 ...] [--markdown]      (у Docker-образі: потрібні arm-none-eabi-nm/size)

Кожен символ з розміром (arm-none-eabi-nm -S -l) віднесено до компонента за файлом джерела з налагоджувальної
інформації: App, Devices, Platform, Rtos (виконавчий шар ОС), ядро FreeRTOS, HAL, Core (main, переривання), CMSIS
і старт, драйвер SD (Middlewares), libgcc/libc. Flash = код і константи (t, r) + початкові значення змінних (d);
RAM = d + b. Таблиця векторів і вирівнювання — рядок «інше» (різниця з підсумком секцій arm-none-eabi-size).
Обмеження: після LTO вбудована (inline) функція рахується у файлі, куди її вбудовано.
"""
import re
import subprocess
import sys

COMPONENTS = [
    ("/App/", "App"), ("/Devices/", "Devices"), ("/Platform/", "Platform"), ("/Rtos/", "Rtos (виконавчий шар)"),
    ("/FreeRTOS/", "ядро FreeRTOS"), ("/STM32C0xx_HAL_Driver/", "HAL"), ("/Core/Src/system_", "CMSIS і старт"),
    ("/CMSIS/", "CMSIS і старт"), ("/Core/", "Core (main, переривання)"), ("/Middlewares/Third_Party/sd_", "драйвер SD"),
    ("/Middlewares/Third_Party/FatFs", "драйвер SD"),
]
NAME_RULES = [
    (re.compile(r"^__(aeabi|udiv|div|mod|gnu|clz|ctz|lshr|ashl|ashr|mul|neg|cmp|ucmp)"), "libgcc/libc"),
    (re.compile(r"^(memcpy|memset|memmove|memcmp|strlen|strcmp|strncmp|strcpy|__libc|_init|_fini|impure)"), "libgcc/libc"),
    (re.compile(r"^(CardType|Stat|PowerFlag)$"), "драйвер SD"),
    (re.compile(r"^(SystemCoreClock|AHBPrescTable|APBPrescTable|g_pfnVectors)$"), "CMSIS і старт"),
    (re.compile(r"^uw(Tick|TickPrio|TickFreq)$"), "HAL"),
]
ORDER = ["App", "Devices", "Platform", "Rtos (виконавчий шар)", "ядро FreeRTOS", "HAL", "Core (main, переривання)",
         "CMSIS і старт", "драйвер SD", "libgcc/libc", "інше"]


def component(name, path):
    if path:
        for key, comp in COMPONENTS:
            if key in path:
                return comp
    for rx, comp in NAME_RULES:
        if rx.search(name):
            return comp
    return "інше"


def analyze(elf):
    out = subprocess.run(["arm-none-eabi-nm", "-S", "-l", elf], capture_output=True, text=True, check=True).stdout
    flash, ram = {}, {}
    for line in out.splitlines():
        parts = line.split("\t")
        f = parts[0].split()
        if len(f) < 4:
            continue
        size, typ, name = int(f[1], 16), f[2], f[3]
        path = parts[1] if len(parts) > 1 else ""
        comp = component(name, path)
        if typ in "tTrRwW":
            flash[comp] = flash.get(comp, 0) + size
        elif typ in "dD":
            flash[comp] = flash.get(comp, 0) + size
            ram[comp] = ram.get(comp, 0) + size
        elif typ in "bB":
            ram[comp] = ram.get(comp, 0) + size
    sz = subprocess.run(["arm-none-eabi-size", "-A", elf], capture_output=True, text=True, check=True).stdout
    sec = {}
    for line in sz.splitlines():
        p = line.split()
        if len(p) >= 3 and p[0].startswith("."):
            sec[p[0]] = int(p[1])
    total_flash = sum(v for k, v in sec.items() if k in (".isr_vector", ".text", ".rodata", ".ARM", ".preinit_array",
                                                          ".init_array", ".fini_array", ".data"))
    total_ram = sec.get(".data", 0) + sec.get(".bss", 0)
    flash["інше"] = flash.get("інше", 0) + total_flash - sum(flash.values())
    ram["інше"] = ram.get("інше", 0) + total_ram - sum(ram.values())
    stack = sec.get("._user_heap_stack", 0)
    return flash, ram, total_flash, total_ram, stack


def main():
    elfs = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not elfs:
        print(__doc__)
        return 2
    res = [analyze(e) for e in elfs]
    md = "--markdown" in sys.argv
    head = ["Компонент"] + ["%s flash, Б" % e for e in elfs] + ["%s RAM, Б" % e for e in elfs]
    if md:
        print("| " + " | ".join(head) + " |")
        print("|" + "---|" * len(head))
    for comp in ORDER:
        row = [comp] + ["%d" % r[0].get(comp, 0) for r in res] + ["%d" % r[1].get(comp, 0) for r in res]
        if all(v == "0" for v in row[1:]):
            continue
        print(("| " + " | ".join(row) + " |") if md else "  ".join("%-26s" % c if i == 0 else "%9s" % c
                                                                     for i, c in enumerate(row)))
    tot = ["усього (секції)"] + ["%d" % r[2] for r in res] + ["%d" % r[3] for r in res]
    print(("| " + " | ".join(tot) + " |") if md else "  ".join("%-26s" % c if i == 0 else "%9s" % c
                                                               for i, c in enumerate(tot)))
    for e, r in zip(elfs, res):
        print("%s: резерв MSP (._user_heap_stack) %d Б; RAM разом із резервом %d Б" % (e, r[4], r[3] + r[4]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
