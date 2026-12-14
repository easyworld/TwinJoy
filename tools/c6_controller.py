# SPDX-License-Identifier: GPL-3.0-only
"""Build a private copy of the ESP-IDF 6.1.1 C6 BLE controller for TwinJoy.

The peer lookup and its caller share an object, so --wrap cannot substitute
the lookup. Keep its original entry as an alias for the normal path. Allow
5 ms peripheral connections when a paired console reconnects. The installed
IDF and its libraries are never modified.
"""
import hashlib
import io
from pathlib import Path
import shutil
import subprocess
import sys
from elftools.elf.elffile import ELFFile

EXPECTED = "67e024c95d7098fb45be178f217dd4cd33406400b1de4f60a2ade08770b8a9b0"


def adapt(src, out, ar, objcopy):
    if src.resolve() == out.resolve() or hashlib.sha256(src.read_bytes()).hexdigest() != EXPECTED:
        raise ValueError("Expected the original ESP-IDF 6.1.1 ESP32-C6 libble_app.a")
    out.parent.mkdir(parents=True, exist_ok=True)
    obj = out.parent / "ble_ll_conn.c.o"
    subprocess.run([str(Path(ar).resolve()), "x", src.resolve(), obj.name], cwd=out.parent, check=True)
    data = bytearray(obj.read_bytes())
    elf = ELFFile(io.BytesIO(data))
    check = "r_ble_ll_conn_is_dev_connected"
    symbol, = elf.get_section_by_name(".symtab").get_symbol_by_name(check)
    section = elf.get_section(symbol["st_shndx"]).name
    alias = f"twinjoy_c6_peer_connected={section}:{symbol['st_value']},global,function"

    # CONNECT_IND checks (uint16_t)(interval - min) <= (3200 - min).
    # Reduce min from 6 to 4 in 1.25 ms units and keep the upper limit.
    fn = elf.get_section_by_name(".text.r_ble_ll_conn_slave_start")
    for offset, before, after in [(0x184, 0xFFA70793, 0xFFC70793),
                                  (0x18E, 0xC7A68613, 0xC7C68613)]:
        pos = fn["sh_offset"] + offset
        if data[pos:pos + 4] != before.to_bytes(4, "little"):
            raise ValueError("Unexpected controller interval check")
        data[pos:pos + 4] = after.to_bytes(4, "little")

    raw = obj.with_suffix(".input")
    raw.write_bytes(data)
    subprocess.run([objcopy, "--weaken-symbol", check, "--add-symbol", alias,
                    raw, obj], check=True)
    shutil.copyfile(src, out)
    subprocess.run([ar, "rs", out, obj], check=True)


if __name__ == "__main__":
    adapt(Path(sys.argv[1]), Path(sys.argv[2]), *sys.argv[3:])
