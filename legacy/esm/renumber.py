import json
import struct
import sys


def subrecords(data, start, end):
    pos = start
    while pos < end:
        sig = data[pos:pos + 4]
        size = struct.unpack_from("<H", data, pos + 4)[0]
        yield sig, pos + 6, size
        pos += 6 + size


def editor_id(data, start, end):
    for sig, off, size in subrecords(data, start, end):
        if sig == b"EDID":
            return data[off:off + size].rstrip(b"\0").decode("ascii")
    return None


def main(src, targets_path, dst):
    targets = {k: int(v, 16) for k, v in json.load(open(targets_path)).items()}
    data = bytearray(open(src, "rb").read())
    if data[:4] != b"TES4":
        sys.exit("not a plugin")
    tes4_size = struct.unpack_from("<I", data, 4)[0]
    masters = [data[o:o + s].rstrip(b"\0").decode() for sig, o, s in subrecords(data, 24, 24 + tes4_size) if sig == b"MAST"]
    own = len(masters) << 24
    keep = [m for m in masters if m.lower() != "update.esm"]
    new_own = len(keep) << 24

    remap = {}
    records = []
    pos = 24 + tes4_size
    while pos < len(data):
        sig = bytes(data[pos:pos + 4])
        size = struct.unpack_from("<I", data, pos + 4)[0]
        if sig == b"GRUP":
            pos += 24
            continue
        flags, fid = struct.unpack_from("<II", data, pos + 8)
        if flags & 0x40000:
            sys.exit("compressed record, unsupported")
        eid = editor_id(data, pos + 24, pos + 24 + size)
        if eid not in targets:
            sys.exit(f"unexpected record {eid}")
        remap[fid] = new_own | targets[eid]
        records.append((pos, size))
        pos += 24 + size

    missing = set(targets) - {editor_id(data, p + 24, p + 24 + s) for p, s in records}
    if missing:
        sys.exit(f"missing records {sorted(missing)}")

    refs = 0
    for pos, size in records:
        fid = struct.unpack_from("<I", data, pos + 12)[0]
        struct.pack_into("<I", data, pos + 12, remap[fid])
        for off in range(pos + 24, pos + 24 + size - 3):
            v = struct.unpack_from("<I", data, off)[0]
            if v in remap:
                struct.pack_into("<I", data, off, remap[v])
                refs += 1

    struct.pack_into("<I", data, 8, (struct.unpack_from("<I", data, 8)[0] | 0x1) & ~0x200)
    for sig, off, size in subrecords(data, 24, 24 + tes4_size):
        if sig == b"HEDR":
            struct.pack_into("<I", data, off + 8, max(targets.values()) + 1)

    if keep != masters:
        data = drop_masters(data, tes4_size, keep)
    open(dst, "wb").write(data)
    print(f"{len(remap)} records renumbered, {refs} references remapped, masters {keep}")


def drop_masters(data, tes4_size, keep):
    out = bytearray()
    subs = list(subrecords(data, 24, 24 + tes4_size))
    skip_data = False
    for sig, off, size in subs:
        raw = data[off - 6:off + size]
        if sig == b"MAST":
            name = data[off:off + size].rstrip(b"\0").decode()
            skip_data = name not in keep
            if skip_data:
                continue
        elif sig == b"DATA" and skip_data:
            skip_data = False
            continue
        out += raw
    header = bytearray(data[:24])
    struct.pack_into("<I", header, 4, len(out))
    return header + out + data[24 + tes4_size:]


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3])
