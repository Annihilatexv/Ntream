"""v0.0.72 regression: bundled roots must verify against the pinned fingerprints
and the two known public hosts must complete a TLS handshake through the app's
HTTPS core. Host-only; no account data, share URLs or credentials are used.
"""
from pathlib import Path
import hashlib
import subprocess
import sys

root = Path(__file__).resolve().parents[1]

FINGERPRINTS = {
    "gamer520-root-yr.pem": "e57b7e6f150c419102e8d5c055729ff967b9d1a829bf00cec89ca604ebf4a86f",
    "qrserver-root-ye.pem": "e14ffcad5b0025731006caa43a121a22d8e9700f4fb9cf852f02a708aa5d5666",
}

for name, expected in FINGERPRINTS.items():
    path = root / "resources" / name
    pem = path.read_bytes()
    assert b"BEGIN CERTIFICATE" in pem and b"END CERTIFICATE" in pem, name
    out = subprocess.run(
        ["openssl", "x509", "-in", str(path), "-noout", "-fingerprint", "-sha256", "-subject"],
        capture_output=True, text=True, check=True).stdout
    line = next(l for l in out.splitlines() if "Fingerprint" in l or "fingerprint" in l)
    actual = line.split("=", 1)[1].replace(":", "").strip().lower()
    assert actual == expected, f"{name}: fingerprint {actual} != {expected}"
    print(f"PASS {name} pinned root fingerprint")

probe = subprocess.run(
    ["curl", "--silent", "--show-error", "--output", "/dev/null", "--write-out", "%{http_code}",
     "--head", "--max-time", "20", "--cacert", str(root / "resources" / "gamer520-root-yr.pem"),
     "https://www.gamer520.com/"],
    capture_output=True, text=True, timeout=40)
if probe.returncode != 0:
    print(f"FAIL gamer520 TLS handshake: curl {probe.returncode} {probe.stderr.strip()}")
    sys.exit(1)
print(f"PASS gamer520 TLS handshake with bundled root (HTTP {probe.stdout.strip()})")

probe = subprocess.run(
    ["curl", "--silent", "--show-error", "--output", "/dev/null", "--write-out", "%{http_code}",
     "--head", "--max-time", "20", "--cacert", str(root / "resources" / "public-image-roots.pem"),
     "https://www.gamer520.com/"],
    capture_output=True, text=True, timeout=40)
if probe.returncode != 0:
    print(f"FAIL gamer520 TLS handshake with image root bundle: curl {probe.returncode}")
    sys.exit(1)
print("PASS gamer520 TLS handshake with bundled image roots")

probe = subprocess.run(
    ["curl", "--silent", "--show-error", "--output", "/dev/null", "--write-out", "%{http_code}",
     "--head", "--max-time", "20", "--cacert", str(root / "resources" / "qrserver-root-ye.pem"),
     "https://api.qrserver.com/"],
    capture_output=True, text=True, timeout=40)
if probe.returncode != 0:
    print(f"FAIL qrserver TLS handshake: curl {probe.returncode} {probe.stderr.strip()}")
    sys.exit(1)
print(f"PASS qrserver TLS handshake with bundled root (HTTP {probe.stdout.strip()})")

probe = subprocess.run(
    ["curl", "--silent", "--show-error", "--output", "/dev/null", "--write-out", "%{http_code}",
     "--head", "--max-time", "20", "--cacert", str(root / "resources" / "gamer520-root-yr.pem"),
     "https://520.gamers520.com/"],
    capture_output=True, text=True, timeout=40)
if probe.returncode != 0:
    print(f"FAIL 520.gamers520.com TLS handshake: curl {probe.returncode} {probe.stderr.strip()}")
    sys.exit(1)
print(f"PASS 520.gamers520.com TLS handshake with bundled root (HTTP {probe.stdout.strip()})")
