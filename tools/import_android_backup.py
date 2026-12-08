#!/usr/bin/env python3
"""
import_android_backup.py - Backup Contacts, Call Log, and SMS from an Android
phone over ADB and transfer them directly to the PSP Phone (/persist/*.bin).

Saves a full human-readable JSON backup in work/backups/motorola-<timestamp>/ and
queues a compact binary archive in /persist for the phone UI to merge at boot.
"""
import datetime
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADB = "/home/stefano/Android/Sdk/platform-tools/adb"
if not os.path.isfile(ADB):
    ADB = "adb"

P_CONTACTS_MAX = 4096
P_CALLS_MAX = 2048
P_SMS_MAX = 1024


def to_ascii_upper(s: str, max_bytes: int, upper: bool = True) -> bytes:
    if not s:
        return b"\x00" * max_bytes
    norm = unicodedata.normalize("NFKD", s)
    clean = "".join(ch for ch in norm if not unicodedata.combining(ch))
    clean = clean.replace("\r", " ").replace("\n", " ").strip()
    if upper:
        clean = clean.upper()
    out = bytearray()
    for ch in clean:
        o = ord(ch)
        if 32 <= o <= 126:
            out.append(o)
        elif ch in ("’", "‘", "`"):
            out.append(ord("'"))
        elif ch in ("“", "”", "«", "»"):
            out.append(ord('"'))
        elif ch in ("–", "—"):
            out.append(ord("-"))
        elif ch == "€":
            out.extend(b"EUR")
        if len(out) >= max_bytes - 1:
            break
    out = out[: max_bytes - 1]
    return bytes(out) + b"\x00" * (max_bytes - len(out))


def clean_phone(num: str) -> str:
    if not num:
        return ""
    num = num.strip()
    keep = []
    for i, ch in enumerate(num):
        if ch.isdigit() or (ch == "+" and i == 0):
            keep.append(ch)
    return "".join(keep)[:19]


def norm_digits(num: str) -> str:
    d = "".join(ch for ch in (num or "") if ch.isdigit())
    return d[-9:] if len(d) >= 9 else d


def adb_query(serial: str, uri: str, projection: str) -> str:
    cmd = [ADB, "-s", serial, "shell", f"content query --uri {uri} --projection {projection}"]
    res = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=90)
    lines = res.stdout.lstrip().splitlines()
    empty = res.stdout.strip() == "No result found."
    if (res.returncode or res.stderr.strip() or
            not (empty or (lines and lines[0].startswith("Row:")))):
        raise RuntimeError(f"Lettura di {uri} fallita. Controlla le autorizzazioni Android del provider.")
    return res.stdout


def parse_content_rows(raw: str) -> list[dict]:
    rows = []
    cur = None
    for line in raw.splitlines():
        m = re.match(r"^Row:\s+\d+\s+(.*)$", line)
        if m:
            if cur is not None:
                rows.append(cur)
            cur = {}
            rest = m.group(1)
            # Split key=value pairs separated by ", key="
            parts = re.split(r",\s+(?=[A-Za-z0-9_]+=)", rest)
            for p in parts:
                if "=" in p:
                    k, v = p.split("=", 1)
                    cur[k.strip()] = "" if v == "NULL" else v
        elif cur is not None:
            # Multi-line SMS body continuation
            if "body" in cur:
                cur["body"] += "\n" + line
    if cur is not None:
        rows.append(cur)
    return rows


def fmt_ts(ms_str: str) -> str:
    try:
        ts = int(ms_str) / 1000.0
        dt = datetime.datetime.fromtimestamp(ts)
        return dt.strftime("%d/%m %H:%M")
    except Exception:
        return "00:00"


def find_adb_device() -> str:
    out = subprocess.check_output([ADB, "devices"], text=True)
    devices = []
    for line in out.splitlines()[1:]:
        parts = line.strip().split()
        if len(parts) >= 2 and parts[1] == "device":
            devices.append(parts[0])
        if len(parts) >= 2 and parts[1] == "unauthorized":
            raise RuntimeError(f"Dispositivo {parts[0]} collegato ma NON autorizzato: accetta il popup Debug USB sullo schermo del Motorola!")
    if len(devices) == 1:
        return devices[0]
    if devices:
        raise RuntimeError("Collega solo il Motorola per selezionare la sorgente del backup.")
    raise RuntimeError("Nessun telefono Android rilevato da 'adb devices'. Attiva Debug USB sul Motorola.")


def pack_contact(name: str, num: str) -> bytes:
    return to_ascii_upper(name, 24, True) + to_ascii_upper(num, 20, False)


def pack_call(name: str, num: str, time_s: str) -> bytes:
    return to_ascii_upper(name, 24, True) + to_ascii_upper(num, 20, False) + to_ascii_upper(time_s, 12, False)


def pack_sms(peer: str, num: str, time_s: str, text: str) -> bytes:
    return (
        to_ascii_upper(peer, 24, True)
        + to_ascii_upper(num, 20, False)
        + to_ascii_upper(time_s, 12, False)
        + to_ascii_upper(text, 161, True)
    )


def main():
    push_psp = "--no-push" not in sys.argv
    serial = find_adb_device()
    print(f"[+] Telefono Android trovato: {serial}")

    os.umask(0o077)
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    bdir = os.path.join(ROOT, "work", "backups", f"motorola-{stamp}")
    os.makedirs(bdir)

    # 1. Contacts
    print("[+] Lettura rubrica contatti...")
    raw_contacts = adb_query(serial, "content://com.android.contacts/data/phones", "display_name:data1")
    c_rows = parse_content_rows(raw_contacts)
    seen_nums = set()
    contacts = []
    name_by_norm = {}
    for r in c_rows:
        num = clean_phone(r.get("data1", ""))
        name = (r.get("display_name") or "").strip() or num
        if not num:
            continue
        nd = norm_digits(num)
        key = (name.upper(), nd)
        if nd and nd not in name_by_norm:
            name_by_norm[nd] = name
        if key in seen_nums:
            continue
        seen_nums.add(key)
        contacts.append({"name": name, "num": num})
    contacts.sort(key=lambda x: x["name"].upper())
    contacts = contacts[:P_CONTACTS_MAX]

    # 2. Call log
    print("[+] Lettura registro chiamate...")
    raw_calls = adb_query(serial, "content://call_log/calls", "number:name:type:date:duration")
    call_rows = parse_content_rows(raw_calls)
    call_rows.sort(key=lambda r: int(r.get("date") or "0"), reverse=True)
    calls_rx, calls_tx, calls_missed = [], [], []
    for r in call_rows:
        num = clean_phone(r.get("number", "")) or "SCONOSCIUTO"
        nd = norm_digits(num)
        cname = (r.get("name") or "").strip() or name_by_norm.get(nd, "") or num
        t_str = fmt_ts(r.get("date", "0"))
        ctype = r.get("type", "1")
        entry = {"name": cname, "num": num, "time": t_str, "date": r.get("date", "0")}
        if ctype == "1" and len(calls_rx) < P_CALLS_MAX:
            calls_rx.append(entry)
        elif ctype == "2" and len(calls_tx) < P_CALLS_MAX:
            calls_tx.append(entry)
        elif ctype in ("3", "5", "6") and len(calls_missed) < P_CALLS_MAX:
            calls_missed.append(entry)

    # 3. SMS
    print("[+] Lettura messaggi SMS...")
    raw_sms = adb_query(serial, "content://sms", "address:date:type:body")
    sms_rows = parse_content_rows(raw_sms)
    sms_rows.sort(key=lambda r: int(r.get("date") or "0"), reverse=True)
    sms_rx, sms_tx = [], []
    for r in sms_rows:
        num = clean_phone(r.get("address", "")) or (r.get("address") or "INFO")[:19]
        nd = norm_digits(num)
        peer = name_by_norm.get(nd, "") if nd else ""
        if not peer:
            peer = num
        t_str = fmt_ts(r.get("date", "0"))
        body = (r.get("body") or "").strip()
        stype = r.get("type", "1")
        entry = {"peer": peer, "num": num, "time": t_str, "text": body, "date": r.get("date", "0")}
        if stype == "1" and len(sms_rx) < P_SMS_MAX:
            sms_rx.append(entry)
        elif stype == "2" and len(sms_tx) < P_SMS_MAX:
            sms_tx.append(entry)

    # Save full JSON backup on PC
    summary = {
        "android_rows": {"contacts": c_rows, "calls": call_rows, "sms": sms_rows},
        "serial": serial,
        "timestamp": stamp,
        "contacts_count": len(contacts),
        "calls_rx_count": len(calls_rx),
        "calls_tx_count": len(calls_tx),
        "calls_missed_count": len(calls_missed),
        "sms_rx_count": len(sms_rx),
        "sms_tx_count": len(sms_tx),
        "contacts": contacts,
        "calls_rx": calls_rx,
        "calls_tx": calls_tx,
        "calls_missed": calls_missed,
        "sms_rx": sms_rx,
        "sms_tx": sms_tx,
    }
    json_path = os.path.join(bdir, "backup_motorola.json")
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump(summary, f, ensure_ascii=False, indent=2)
    print(
        f"[+] Backup salvato in {json_path}: "
        f"{len(contacts)} contatti, {len(calls_rx)} ricevute, {len(calls_missed)} perse, "
        f"{len(calls_tx)} effettuate, {len(sms_rx)} SMS ricevuti, {len(sms_tx)} SMS inviati."
    )

    groups = [contacts, calls_rx, calls_missed, calls_tx, sms_rx, sms_tx]
    archive = os.path.join(bdir, "motorola.bin")
    with open(archive, "wb") as out:
        out.write(struct.pack("<7I", 0x31444E41, *(len(group) for group in groups)))
        for c in contacts:
            out.write(pack_contact(c["name"], c["num"]))
        for group in (calls_rx, calls_missed, calls_tx):
            for c in group:
                out.write(pack_call(c["name"], c["num"], c["time"]))
        for group in (sms_rx, sms_tx):
            for m in group:
                out.write(pack_sms(m["peer"], m["num"], m["time"], m["text"]))

    if push_psp:
        usb_shell = [sys.executable, os.path.join(ROOT, "tools/usb_shell.py")]
        stage = "/persist/motorola-" + stamp
        pending = "/persist/motorola-pending.bin"
        with open(archive, "rb") as src:
            digest = hashlib.sha256(src.read()).hexdigest()
        subprocess.run(usb_shell + [f"umask 077 && mkdir {stage}"], check=True, stdout=subprocess.DEVNULL)
        subprocess.run(usb_shell + ["--push", archive, stage + "/motorola.bin"],
                       check=True, stdout=subprocess.DEVNULL)
        # Keep the existing phone stores and a pre-import snapshot. Publishing
        # the hard link makes a complete, verified archive visible in one step.
        command = (f"cd {stage} && echo '{digest}  motorola.bin' | sha256sum -c - && "
                   "chmod 600 motorola.bin && mkdir precedenti && "
                   "for f in contacts.bin missed.bin comms.bin; do "
                   'if [ -e "/persist/$f" ]; then cp -p "/persist/$f" "precedenti/$f" || exit 1; fi; '
                   f"done && ln motorola.bin {pending} && sync")
        subprocess.run(usb_shell + [command], check=True, stdout=subprocess.DEVNULL)
        print(f"[+] Archivio verificato in {stage}. Il nuovo firmware lo importa al primo avvio.")


if __name__ == "__main__":
    main()
