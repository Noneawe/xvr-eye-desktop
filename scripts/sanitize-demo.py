#!/usr/bin/env python3
"""Turns a raw recorder snapshot (xvr-eye-desktop-qt --dump-details FILE) into the fictitious demo data used by --demo:
IP addresses -> documentation range 192.0.2.0/24, account names and descriptions, host name, serial numbers and
camera names are replaced. Refuses to write the result when a forbidden word (given with --forbid) is still present.
usage: sanitize-demo.py RAW.json OUT.json [--forbid word ...]"""
import json, re, socket, struct, sys

raw, out = sys.argv[1], sys.argv[2]
forbid = [w.lower() for w in sys.argv[sys.argv.index("--forbid") + 1:]] if "--forbid" in sys.argv else []
data = json.load(open(raw))

def ip_to_hex(ip): return "0x%08X" % struct.unpack("<I", socket.inet_aton(ip))[0]     # the recorders store addresses as little-endian hex
def hex_to_ip(h): return socket.inet_ntoa(struct.pack("<I", int(h, 16)))
def fake_ip(ip):
    last = int(ip.split(".")[-1]); return "192.0.2.%d" % (1 if last == 1 else 10 + (last % 100))
users = {}
RESERVED = {"admin", "user"}            # built-in account and group names
def fake_user(n):
    if n in RESERVED: return n
    return users.setdefault(n, ["operator", "viewer", "guard", "service", "guest", "auditor"][len(users) % 6])
IPKEYS = {"Address", "GateWay", "HostIP", "SpareAddress"}
V4 = re.compile(r"\b\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}\b")
def walk(n, key=""):
    if isinstance(n, dict):
        r = {k: walk(v, k) for k, v in n.items()}
        if "Name" in n and "Group" in n and "Memo" in r:       # an account record: a neutral description
            r["Memo"] = "Administrator account" if r["Name"] == "admin" else ""
        return r
    if isinstance(n, list): return [walk(v, key) for v in n]
    if not isinstance(n, str): return n
    if key in IPKEYS and re.fullmatch(r"0x[0-9A-Fa-f]{8}", n) and n != "0x00000000": return ip_to_hex(fake_ip(hex_to_ip(n)))
    if key == "ChnName" and n: m = re.search(r"(\d+)$", n); return "Camera %d" % int(m.group(1)) if m else "Camera"
    if key in ("UserName", "Name") and n and not V4.search(n): return fake_user(n)
    if key == "Memo": return "" if not n else ("Read-only integration account" if "integration" in n.lower() else re.sub(r"^\S+ 's", "admin's", n))
    if key == "HostName": return "NVR-DEMO"
    if key in ("SerialNo", "Pid", "SerialNumber") and n: return "DEMO0000000000000000"
    if key in ("MAC", "MacAddr") and n: return "00:00:5e:00:53:01"
    if key == "Language": return "English"
    return V4.sub(lambda m: fake_ip(m.group(0)), n)
clean = [[name, walk(v)] for name, v in data]
text = json.dumps(clean, separators=(",", ":"), ensure_ascii=False)
low = text.lower()
bad = [w for w in forbid + ["192.168."] if w in low]
if bad: sys.exit("forbidden words still present: %s" % bad)
open(out, "w").write(text)
print("written", out, len(text), "bytes; account names:", sorted(set(users.values())))
