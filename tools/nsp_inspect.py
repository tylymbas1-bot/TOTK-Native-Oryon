"""Inspect PFS0/NSP structure without extracting or decrypting contents."""
import argparse
import json
import os
import struct

def inspect(path):
    with open(path, "rb") as f:
        size = os.fstat(f.fileno()).st_size
        header = f.read(16)
        if len(header) != 16 or header[:4] != b"PFS0":
            raise ValueError("Not a PFS0 NSP container")
        count, strings, _ = struct.unpack_from("<III", header, 4)
        if count > 100000 or strings > 16 * 1024 * 1024:
            raise ValueError("Container metadata exceeds inspection limits")
        start = 16 + count * 24 + strings
        if start > size:
            raise ValueError("Truncated container metadata")
        entries = f.read(count * 24)
        names = f.read(strings)
        result = []
        for offset, length, name_offset, _ in struct.iter_unpack("<QQII", entries):
            if name_offset >= len(names):
                raise ValueError("Invalid filename offset")
            end = names.find(b"\0", name_offset)
            if end < 0:
                raise ValueError("Unterminated filename")
            if offset > size - start or length > size - start - offset:
                raise ValueError("Entry extends beyond container")
            name = names[name_offset:end].decode("utf-8", errors="replace")
            result.append({"name": name, "size": length})
        return {"size": size, "entries": result,
                "version_verified": False, "build_id_verified": False}

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nsp", nargs="+")
    args = parser.parse_args()
    try:
        print(json.dumps([inspect(p) for p in args.nsp], indent=2))
    except (OSError, ValueError) as exc:
        parser.exit(1, str(exc) + "\n")
