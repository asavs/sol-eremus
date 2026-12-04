"""Offline import of the little-endian, 4256-byte Flaris v4 release ABI. Never replaces a file."""

import argparse
import math
import os
from pathlib import Path
import struct
import tempfile


def fnv(data, basis):
    for byte in data:
        basis = ((basis ^ byte) * 1099511628211) & 0xffffffffffffffff
    return basis


def convert(raw):
    if len(raw) < 24:
        raise ValueError("incomplete v4 header")
    magic, version, stride, count, checksum = struct.unpack_from("<4I Q", raw)
    if (magic, version, stride) != (0x53524646, 4, 4256) or count > 1024 or len(raw) != 24 + stride * count:
        raise ValueError("not a supported little-endian v4 roster")
    if fnv(raw[24:], 1469598103934665603) != checksum:
        raise ValueError("v4 checksum mismatch")
    lines = [f"characters {count}"]
    for i in range(count):
        record = memoryview(raw)[24 + i * stride:24 + (i + 1) * stride]

        def read(fmt, offset):
            return struct.unpack_from("<" + fmt, record, offset)

        def fields(names, values, indent="  "):
            for name, value in zip(names.split(), values, strict=True):
                if isinstance(value, float) and not math.isfinite(value):
                    raise ValueError("nonfinite v4 field")
                lines.append(f"{indent}{name} {value}")

        def array(name, values):
            if any(isinstance(v, float) and not math.isfinite(v) for v in values):
                raise ValueError("nonfinite v4 array")
            lines.append(" ".join((f"  {name}", str(len(values)), *map(str, values))))

        kind, n = read("II", 0)
        guest, = read("Q", 72)
        if kind not in (0, 1, 2) or n > 64 or (kind == 1 and not n) or (kind == 2 and not guest):
            raise ValueError("invalid v4 identity")
        if read("III", 4240) != (1, 0, 0):
            raise ValueError("v4 record is not a checkpoint with relative timers")
        fields("kind", (kind,))
        array("player", record[8:8 + n])
        fields("guest", (guest,))
        lines.append("  position")
        fields("x y z", read("3f", 80), "    ")
        fields("yaw", read("f", 92))
        fields("level job sex hp max_hp", read("5i", 468))
        fields("xp stat_points skill_points str sta dex intl", read("q6i", 488))
        array("skill", read("4i", 520))
        fields("mp fp tutorial", read("3i", 536))
        fields("penya", read("i", 552))
        for name, slots, offset in (("bag", 42, 556), ("gear", 31, 96), ("bank", 126, 1096)):
            ids = read(f"{slots}I", offset)
            quantities = read(f"{slots}i", offset + 4 * slots)
            hp = read(f"{slots}i", offset + 8 * slots)
            lines.append(f"  {name} {sum(bool(item) for item in ids)}")
            for slot, item in enumerate(ids):
                if item:
                    fields("slot item count hitpoint", (slot, item, quantities[slot], hp[slot]), "    ")
        array("bank_penya", read("3i", 1084))
        fields("bank_pin", read("I", 4224))
        array("cooldown_remaining", read("4f", 1060))
        array("maintain_remaining", read("2f", 1076))
        quests, done = read("2I", 2616)
        if quests > 100 or done > 300:
            raise ValueError("invalid v4 quest count")
        lines.append(f"  quests {quests}")
        for j in range(quests):
            fields("id state patrol time kills0 kills1",
                   (read("H", 2624 + 2*j)[0], read("b", 2824 + j)[0], read("B", 2924 + j)[0],
                    read("H", 3024 + 2*j)[0], read("h", 3224 + 2*j)[0], read("h", 3424 + 2*j)[0]), "    ")
        array("completed", read(f"{done}H", 3624))
        fields("rng", read("Q", 4232))
    body = ("\n".join(lines) + "\n").encode("ascii")
    return f"type FfRosterFile\nversion 5\ngenerated {fnv(body, 0xcbf29ce484222325):016x}\n---\n".encode() + body


def migrate(source, dest):
    if dest.suffix != ".hzt" or dest.exists() or Path(str(dest) + ".bak").exists():
        raise ValueError("choose a new .hzt path with no existing roster or backup")
    if source.stat().st_size > 24 + 1024 * 4256:
        raise ValueError("oversized v4 file")
    result = convert(source.read_bytes())
    fd, temp = tempfile.mkstemp(dir=dest.parent)
    try:
        with os.fdopen(fd, "wb") as out:
            out.write(result)
            out.flush()
            os.fsync(out.fileno())
        os.link(temp, dest)
    finally:
        os.unlink(temp)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("dest", type=Path)
    args = parser.parse_args()
    try:
        migrate(args.source, args.dest)
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
