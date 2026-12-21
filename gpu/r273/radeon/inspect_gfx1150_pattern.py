"""Validate the locally built, fixed gfx1150 code object; never loads it."""
import argparse
import json
import re
import struct
from pathlib import Path

PAGE = 4096


def inspect(blob, audit):
    if len(blob) < 64 or len(blob) > 1024 * 1024:
        raise ValueError("unexpected ELF size")
    header = struct.unpack_from("<16sHHIQQQIHHHHHH", blob)
    ident, kind, machine, version, _, pho, sho, flags, eh, pe, pn, se, sn, si = header
    if (ident[:9] != b"\x7fELF\x02\x01\x01\x40\x04" or
            (kind, machine, version, flags, eh, pe) != (3, 224, 1, 0x43, 64, 56) or
            not 0 < pn <= 16 or pho < eh or pho > len(blob) or pn * pe > len(blob) - pho):
        raise ValueError("not the supported gfx1150 ELF format")
    # This fixed fixture requires a normal bounded section table. Verify
    # relocation absence in the actual file as well as the tool's audit text.
    if (se != 64 or not 0 < sn <= 128 or not 0 < si < sn or
            sho < eh or sho > len(blob) or sn * se > len(blob) - sho):
        raise ValueError("unsupported section table")
    for i in range(sn):
        _, typ, _, _, offset, size, *_ = struct.unpack_from(
            "<IIQQQQIIQQ", blob, sho + i * se)
        if typ != 8 and (offset > len(blob) or size > len(blob) - offset):
            raise ValueError("truncated section")
        if typ in (4, 9, 19) and size:
            raise ValueError("relocation section is not allowed")
    loads = []
    for i in range(pn):
        typ, access, offset, va, _, filesz, memsz, align = struct.unpack_from(
            "<IIQQQQQQ", blob, pho + i * pe)
        if typ != 1:
            continue
        if (not memsz or filesz > memsz or offset > len(blob) or
                filesz > len(blob) - offset or va >= 1 << 20 or memsz > (1 << 20) - va or
                align != PAGE or (va - offset) % align or access not in (4, 5, 6)):
            raise ValueError("unsafe load segment")
        end = va + memsz
        if any(va < b + n and b < end for b, n, *_ in loads):
            raise ValueError("overlapping segments")
        loads.append((va, memsz, offset, filesz, access))

    def symbol(name, kind):
        pattern = (r"^\s*\d+:\s+([0-9a-fA-F]+)\s+(\d+)\s+" + kind +
                   r"\s+\S+\s+\S+\s+\d+\s+" + re.escape(name) + r"\s*$")
        matches = {(int(a, 16), int(n)) for a, n in re.findall(pattern, audit, re.MULTILINE)}
        if len(matches) != 1:
            raise ValueError("missing or ambiguous symbol " + name)
        return matches.pop()

    def backed(va, size, flags_required):
        for base, _, off, count, flags in loads:
            if flags == flags_required and base <= va and 0 < size <= count - (va - base):
                return off + (va - base)
        raise ValueError("symbol outside a matching file-backed segment")

    if not loads or not any(va == 0 for va, *_ in loads) or "There are no relocations" not in audit:
        raise ValueError("unsupported load layout or relocations")
    kd, kd_size = symbol("pattern.kd", "OBJECT")
    entry, entry_size = symbol("pattern", "FUNC")
    if kd_size != 64 or kd % 64 or entry % 256:
        raise ValueError("bad descriptor or entry alignment")
    kd_file = backed(kd, kd_size, 4)
    backed(entry, entry_size, 5)
    group, private, arg, reserved, entry_delta = struct.unpack_from("<IIIIq", blob, kd_file)
    if (group, private, arg, reserved) != (0, 0, 8, 0) or kd + entry_delta != entry:
        raise ValueError("unexpected kernel descriptor")
    return {
        "descriptor_offset": kd,
        "entry_offset": entry,
        "mapped_bytes": (max(va + memsz for va, memsz, *_ in loads) + PAGE - 1) & -PAGE,
        "kernarg_bytes": arg,
        "segments": [{"va": va, "memsz": m, "offset": o, "filesz": n, "permissions": f}
                     for va, m, o, n, f in loads],
    }


def stage_image(blob, layout):
    """Prepare ordinary CPU bytes only; the output has no hardware mapping."""
    image = bytearray(layout["mapped_bytes"])
    permissions = [0] * (len(image) // PAGE)
    for segment in layout["segments"]:
        start = segment["va"]
        first = start // PAGE
        last = (start + segment["memsz"] - 1) // PAGE
        bits = segment["permissions"]
        for index in range(first, last + 1):
            if permissions[index] not in (0, bits):
                raise ValueError("different permissions share a staging page")
            permissions[index] = bits
        n = segment["filesz"]
        off = segment["offset"]
        image[start:start + n] = blob[off:off + n]
    return image, permissions


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("elf", type=Path)
    p.add_argument("audit", type=Path)
    p.add_argument("--stage-image", type=Path)
    args = p.parse_args()
    blob = args.elf.read_bytes()
    layout = inspect(blob, args.audit.read_text())
    image, perms = stage_image(blob, layout)
    layout["page_permissions"] = perms
    if args.stage_image:
        with args.stage_image.open("xb") as f:
            f.write(image)
    print(json.dumps(layout, indent=2))


if __name__ == "__main__":
    main()
