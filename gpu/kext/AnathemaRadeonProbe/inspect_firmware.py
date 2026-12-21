"""Read-only preflight for the Strix Point graphics and scheduler firmware set."""
import argparse
import hashlib
from pathlib import Path
import struct
import sys
import zlib

# AMD's common envelope, documented in Linux amdgpu_ucode.h.
HEADER = struct.Struct("<IIHHHHIIII")
MAX_BYTES = 16 * 1024 * 1024
# Candidate GC inputs only; neither a complete firmware recipe nor a boot gate.
GC_INPUTS = ("pfp", "me", "mec", "rlc", "mes_2", "mes1")


def inspect(blob, scheduler=False):
    if not HEADER.size <= len(blob) <= MAX_BYTES:
        raise ValueError("image size outside allowed range")
    size, header, major, minor, ipmajor, ipminor, version, count, offset, crc = HEADER.unpack_from(blob)
    if size != len(blob):
        raise ValueError("declared file size differs from actual size")
    if not HEADER.size <= header <= offset <= size or not 0 < count <= size - offset:
        raise ValueError("invalid header or payload extent")
    actual_crc = zlib.crc32(memoryview(blob)[offset:offset + count])
    info = {
        "header": f"{major}.{minor}",
        "ip": f"{ipmajor}.{ipminor}",
        "version": f"0x{version:x}",
        "offset": offset,
        "bytes": count,
        "crc_matches_payload": actual_crc == crc,
        # AMD's shipped images: the header crc covers everything after the 32-byte common header (checked on the six
        # gc_11_5_0 files of linux-firmware 20260916), not just the ucode array
        "crc_matches_after_header": zlib.crc32(memoryview(blob)[HEADER.size:]) == crc,
        "sha256": hashlib.sha256(blob).hexdigest(),
    }

    if scheduler:
        mes_ext = struct.Struct("<10I")
        if (major, minor) != (1, 0) or header < HEADER.size + mes_ext.size:
            raise ValueError("unsupported scheduler header")
        _, code_size, code_offset, _, data_size, data_offset, *_ = mes_ext.unpack_from(blob, HEADER.size)
        end = offset + count
        if not (code_size and data_size and offset <= code_offset <= end
                and code_size <= end - code_offset and offset <= data_offset <= end
                and data_size <= end - data_offset):
            raise ValueError("scheduler section outside declared payload")
        if code_offset < data_offset + data_size and data_offset < code_offset + code_size:
            raise ValueError("overlapping scheduler code and data")
        info.update(code_bytes=code_size, data_bytes=data_size)
    return info


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="directory containing the decompressed .bin files")
    args = parser.parse_args()
    failed = False
    for part in GC_INPUTS:
        path = args.directory / f"gc_11_5_0_{part}.bin"
        try:
            if not path.is_file():
                raise ValueError("missing regular file")
            with path.open("rb") as stream:
                info = inspect(stream.read(MAX_BYTES + 1), scheduler=part.startswith("mes"))
            print(f"{path.name}: " + " ".join(f"{k}={v}" for k, v in info.items()))
        except (OSError, ValueError) as e:
            failed = True
            print(f"{path.name}: {e}", file=sys.stderr)
    print("Common headers only. No signature, engine-specific layout, or GPU startup verified.")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
