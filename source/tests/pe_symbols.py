"""Read nearest PE exports for native fault addresses."""

from pathlib import Path
import struct
import sys


def exports(path):
    data = Path(path).read_bytes()
    nt = struct.unpack_from("<I", data, 0x3C)[0]
    count = struct.unpack_from("<H", data, nt + 6)[0]
    entry = nt + 24 + struct.unpack_from("<H", data, nt + 20)[0]
    sections = []
    for i in range(count):
        size, rva, rawsz, raw = struct.unpack_from("<IIII", data, entry + 40 * i + 8)
        sections.append((rva, raw, rawsz))

    def offset(rva):
        for begin, raw, size in sections:
            if begin <= rva < begin + size:
                return raw + rva - begin
        raise ValueError(rva)

    directory = offset(struct.unpack_from("<I", data, nt + 24 + 112)[0])
    nfunc, nnames, func, names, ordinals = struct.unpack_from(
        "<IIIII", data, directory + 20
    )
    functions = struct.unpack_from(f"<{nfunc}I", data, offset(func))
    result = []
    for i in range(nnames):
        name = offset(struct.unpack_from("<I", data, offset(names) + 4 * i)[0])
        index = struct.unpack_from("<H", data, offset(ordinals) + 2 * i)[0]
        result.append(
            (functions[index], data[name : data.index(0, name)].decode("ascii"))
        )
    return sorted(result)


if __name__ == "__main__":
    symbols = exports(sys.argv[1])
    pc = int(sys.argv[2], 16)
    nearby = [(rva, name) for rva, name in symbols if rva <= pc][-6:]
    for rva, name in nearby:
        print(hex(rva), hex(pc - rva), name)
