"""Run from the extracted KURO release on Windows, Linux or macOS."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
PARTS = {"bootloader.bin": "0x0", "partition-table.bin": "0x8000", "kuro_clock.bin": "0x10000"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="verify files offline")
    mode.add_argument("--port", help="write firmware to this serial port")
    args = parser.parse_args()
    hashes = (ROOT / "SHA256SUMS.txt").read_text(encoding="ascii").splitlines()
    for name in PARTS:
        digest = hashlib.sha256((ROOT / name).read_bytes()).hexdigest()
        if f"{digest}  {name}" not in hashes:
            sys.exit("Checksum mismatch: " + name)
    print("SHA-256 OK", flush=True)
    if args.check:
        return
    base = [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", args.port]
    probe = subprocess.run(base + ["--after", "no_reset", "flash_id"],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if probe.returncode or not re.search(r"Detected flash size:\s*8MB\b", probe.stdout):
        print(probe.stdout)
        sys.exit("STOP: expected ESP32-S3 with 8MB flash.")
    print("Waveshare SKU 34211 only. Replaces bootloader, partition table and app.")
    if input("确认已备份并核对板型 / Type KURO to flash: ").strip() != "KURO":
        sys.exit("Cancelled")
    cmd = base + ["--baud", "460800", "write_flash", "--flash_mode", "dio",
                  "--flash_freq", "80m", "--flash_size", "8MB"]
    for name, offset in PARTS.items():
        cmd.extend([offset, str(ROOT / name)])
    sys.exit(subprocess.call(cmd))


if __name__ == "__main__":
    main()
