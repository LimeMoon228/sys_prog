#!/usr/bin/env python3
"""Консоль симуляції Wokwi (VS Code) через TCP RFC2217 (wokwi.toml: rfc2217ServerPort = 4000).

Надсилає команди CLI прошивки за сценарієм і пише все, що приходить з UART, у лог. Час на хості в лог
не потрапляє як вимірювання: усі мітки часу — з МК (EVT t_us=..., STAT ...), методичка ЛР3 п. 5.2.

  python tools/wokwi_console.py LOG [--port 4000] [--idle 2] [--script FILE] [cmd[@wait_s] ...]

Команда «cmd@5» — надіслати й чекати 5 с; без «@» — чекати тиші idle секунд (не довше 60 с). Рядок сценарію
«wait 30» — пауза, «# ...» — коментар (пишеться в лог як мітка), «burst N cmd[@s]» — N копій команди підряд без пауз
(потік по UART), «waitfor TEXT[@s]» — чекати, доки в UART з'явиться TEXT (за замовчуванням не довше 120 с).
"""
import socket
import sys
import time

IAC, SB, SE = 0xFF, 0xFA, 0xF0
WILL, WONT, DO, DONT = 0xFB, 0xFC, 0xFD, 0xFE


class Telnet:
    def __init__(self, port, timeout):
        deadline = time.time() + timeout
        while True:
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), timeout=2)
                break
            except OSError:
                if time.time() > deadline:
                    raise SystemExit("не вдалося підключитися до localhost:%d — симуляція запущена?" % port)
                time.sleep(1)
        self.sock.settimeout(0.2)
        self.state = "data"
        self.last_rx = time.time()
        self.seen = ""

    def _strip(self, buf):
        out = bytearray()
        for b in buf:
            st = self.state
            if st == "data":
                if b == IAC:
                    self.state = "iac"
                else:
                    out.append(b)
            elif st == "iac":
                if b == IAC:
                    out.append(IAC)
                    self.state = "data"
                elif b in (WILL, WONT, DO, DONT):
                    self.state = "opt"
                elif b == SB:
                    self.state = "sb"
                else:
                    self.state = "data"
            elif st == "opt":
                self.state = "data"
            elif st == "sb":
                if b == IAC:
                    self.state = "sb_iac"
            elif st == "sb_iac":
                self.state = "data" if b == SE else "sb"
        return bytes(out)

    def pump(self, seconds, log):
        end = time.time() + seconds
        while time.time() < end:
            try:
                chunk = self.sock.recv(4096)
            except socket.timeout:
                continue
            if not chunk:
                return False
            data = self._strip(chunk)
            if data:
                self.last_rx = time.time()
                self.seen = (self.seen + data.decode("utf-8", "replace"))[-2000000:]
                log.write(data)
                log.flush()
                sys.stdout.write(data.decode("utf-8", "replace"))
                sys.stdout.flush()
        return True

    def wait_for(self, text, log, max_s=120.0):
        start = time.time()
        while text not in self.seen and time.time() - start < max_s:
            if not self.pump(0.2, log):
                return False
        return text in self.seen

    def wait_idle(self, idle, log, max_s=60.0):
        start = time.time()
        while True:
            if not self.pump(0.2, log):
                return
            if time.time() - self.last_rx >= idle or time.time() - start >= max_s:
                return

    def send(self, text):
        self.seen = ""
        self.sock.sendall(text.encode())


def load_script(path):
    steps = []
    for raw in open(path, encoding="utf-8"):
        line = raw.strip()
        if not line:
            continue
        steps.append(line)
    return steps


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    log_path = args.pop(0)
    port, idle, timeout = 4000, 2.0, 120.0
    steps = []
    while args:
        a = args.pop(0)
        if a == "--port":
            port = int(args.pop(0))
        elif a == "--idle":
            idle = float(args.pop(0))
        elif a == "--connect-timeout":
            timeout = float(args.pop(0))
        elif a == "--script":
            steps += load_script(args.pop(0))
        else:
            steps.append(a)

    t = Telnet(port, timeout)
    with open(log_path, "wb") as log:
        t.wait_idle(idle, log, max_s=30)
        for step in steps:
            if step.startswith("#"):
                log.write(("\n%s\n" % step).encode())
                continue
            if step.startswith("wait "):
                t.pump(float(step.split()[1]), log)
                continue
            if step.startswith("waitfor "):
                text, limit = step[len("waitfor "):], 120.0
                if "@" in text:
                    text, lim = text.rsplit("@", 1)
                    limit = float(lim)
                if not t.wait_for(text, log, limit):
                    log.write(("\n# waitfor %s: timeout\n" % text).encode())
                continue
            if step.startswith("burst "):
                _, n, cmd = step.split(" ", 2)
                wait = None
                if "@" in cmd:
                    cmd, w = cmd.rsplit("@", 1)
                    wait = float(w)
                t.send((cmd + "\r") * int(n))
                if wait is None:
                    t.wait_idle(idle, log)
                else:
                    t.pump(wait, log)
                continue
            cmd, wait = step, None
            if "@" in step:
                cmd, w = step.rsplit("@", 1)
                wait = float(w)
            t.send(cmd + "\r")
            if wait is None:
                t.wait_idle(idle, log)
            else:
                t.pump(wait, log)
    return 0


if __name__ == "__main__":
    sys.exit(main())
