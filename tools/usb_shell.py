#!/usr/bin/env python3
"""Run commands on the 78P01 through the USB serial debug shell.

The firmware exposes a CDC-ACM port (busybox sh) as part of its composite
gadget "78P01 PSP Phone" (1d6b:0104, serial 78P01PSP).

  tools/usb_shell.py 'dmesg | tail -50'      one command, prints output, exit code = remote $?
  tools/usb_shell.py --wait 60 'uname -a'    wait up to 60 s for the phone to appear
  tools/usb_shell.py                          interactive (raw passthrough, Ctrl-] to quit)
"""
import argparse
import glob
import os
import select
import sys
import termios
import time
import tty
import uuid

SERIAL = "78P01PSP"


def find_port():
    for dev in sorted(glob.glob("/sys/class/tty/ttyACM*")):
        node = os.path.realpath(os.path.join(dev, "device"))
        # interface dir -> its parent is the USB device with idVendor/serial
        usbdev = os.path.dirname(node)
        try:
            with open(os.path.join(usbdev, "serial")) as f:
                if f.read().strip() == SERIAL:
                    return "/dev/" + os.path.basename(dev)
        except OSError:
            pass
    return None


def open_port(path):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
    attrs = termios.tcgetattr(fd)
    tty.setraw(fd)
    attrs = termios.tcgetattr(fd)
    attrs[6][termios.VMIN] = 0
    attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def read_until(fd, marker, timeout):
    buf = b""
    end = time.time() + timeout
    while marker not in buf:
        left = end - time.time()
        if left <= 0:
            raise TimeoutError(buf.decode(errors="replace"))
        r, _, _ = select.select([fd], [], [], left)
        if r:
            chunk = os.read(fd, 65536)
            if chunk:
                # busybox ash line editing asks for the cursor position
                if b"\x1b[6n" in chunk:
                    os.write(fd, b"\x1b[1;1R")
                    chunk = chunk.replace(b"\x1b[6n", b"")
                buf += chunk
    return buf


def run(fd, cmd, timeout):
    tag = uuid.uuid4().hex[:12]
    # A fresh busybox shell may sit on a cursor-position query (ESC[6n):
    # answer it, then silence echo/prompt and sync on a marker. Retry once.
    for attempt in range(3):
        os.write(fd, b"\x1b[1;1R\n")
        time.sleep(0.3)
        try:
            while os.read(fd, 65536):
                pass
        except BlockingIOError:
            pass
        os.write(fd, f"set +o emacs +o vi 2>/dev/null; stty -echo -onlcr 2>/dev/null; PS1=''; PS2=''; echo SYNC_\"\"{tag}\n".encode())
        try:
            read_until(fd, f"SYNC_{tag}".encode(), 5)
            break
        except TimeoutError:
            if attempt == 2:
                raise
    time.sleep(0.2)
    try:
        while os.read(fd, 65536):
            pass
    except BlockingIOError:
        pass
    os.write(fd, f"{cmd}\n__rc=$?; echo; echo END_\"\"{tag} $__rc\n".encode())
    marker = f"END_{tag} ".encode()
    out = read_until(fd, marker, timeout)
    while b"\n" not in out.rpartition(marker)[2]:
        out += read_until(fd, b"\n", 5)
    body, _, status = out.rpartition(f"END_{tag} ".encode())
    body = body.replace(b"\r\n", b"\n")
    if body.startswith(b"\n"):
        body = body[1:]
    if body.endswith(b"\n\n"):
        body = body[:-1]
    sys.stdout.write(body.decode(errors="replace"))
    try:
        return int(status.split()[0])
    except (ValueError, IndexError):
        return 255


def push(fd, local, remote, timeout):
    """Copy a file in base64 lines of ~3 KB (under the 4096-byte tty line
    limit), waiting for the phone's confirmation after each line, so the
    serial gadget's buffers can never overflow."""
    import base64
    data = open(local, "rb").read()
    run(fd, f"rm -f {remote}.b64", 10)       # sync, echo and prompt off
    chunk = 900    # 1200 base64 chars: keeps each tty line short
    t0 = time.time()
    for n, i in enumerate(range(0, len(data), chunk)):
        line = base64.b64encode(data[i:i + chunk]).decode()
        os.write(fd, f"echo {line} >> {remote}.b64; echo C_\"\"{n}_K\n".encode())
        read_until(fd, f"C_{n}_K".encode(), 30)
    rc = run(fd, f"base64 -d {remote}.b64 > {remote} && rm {remote}.b64 && chmod +x {remote}; wc -c < {remote}", timeout)
    print(f"push {local} -> {remote}: {len(data)} byte in {time.time() - t0:.0f} s", file=sys.stderr)
    return rc


def interactive(fd):
    print("78P01 shell - Ctrl-] per uscire", file=sys.stderr)
    old = termios.tcgetattr(0)
    try:
        tty.setraw(0)
        os.write(fd, b"\n")
        while True:
            r, _, _ = select.select([0, fd], [], [])
            if 0 in r:
                data = os.read(0, 1024)
                if b"\x1d" in data:
                    break
                os.write(fd, data)
            if fd in r:
                os.write(1, os.read(fd, 65536))
    finally:
        termios.tcsetattr(0, termios.TCSADRAIN, old)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--wait", type=float, default=0, help="seconds to wait for the phone")
    ap.add_argument("--timeout", type=float, default=60, help="command timeout")
    ap.add_argument("--push", nargs=2, metavar=("LOCALE", "REMOTO"), help="copia un file sul telefono")
    ap.add_argument("cmd", nargs="*")
    a = ap.parse_args()
    deadline = time.time() + a.wait
    port = find_port()
    while not port and time.time() < deadline:
        time.sleep(0.5)
        port = find_port()
    if not port:
        sys.exit("78P01 non trovato (nessuna porta ttyACM con seriale %s)" % SERIAL)
    fd = open_port(port)
    if a.push:
        rc = push(fd, a.push[0], a.push[1], a.timeout)
        if rc or not a.cmd:
            sys.exit(rc)
    if not a.cmd:
        interactive(fd)
        return
    sys.exit(run(fd, " ".join(a.cmd), a.timeout))


if __name__ == "__main__":
    main()
