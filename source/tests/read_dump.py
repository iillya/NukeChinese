"""Summarize Windows minidump exception/modules/stack addresses, no private strings."""

from pathlib import Path
import json
import struct
import sys


def read(path):
    data = Path(path).read_bytes()
    if data[:4] != b"MDMP":
        raise ValueError("Expected a Windows MDMP minidump")
    count, directory = struct.unpack_from("<II", data, 8)
    streams = {}
    for i in range(count):
        typ, size, rva = struct.unpack_from("<III", data, directory + 12 * i)
        streams[typ] = (rva, size)

    def string(rva):
        size = struct.unpack_from("<I", data, rva)[0]
        return data[rva + 4 : rva + 4 + size].decode("utf-16-le")

    rva, _ = streams[4]
    modules = []
    for i in range(struct.unpack_from("<I", data, rva)[0]):
        base, size, _, stamp, name = struct.unpack_from(
            "<QIIII", data, rva + 4 + 108 * i
        )
        modules.append((base, size, stamp, string(name)))
    modules.sort()

    def address(value):
        for base, size, stamp, name in modules:
            if base <= value < base + size:
                return {
                    "module": Path(name).name,
                    "rva": hex(value - base),
                    "stamp": stamp,
                }
        return {"address": hex(value)}

    rva, _ = streams[6]
    tid, _, code, flags, record, pc, argc = struct.unpack_from("<IIIIQQI", data, rva)
    params = struct.unpack_from("<15Q", data, rva + 40)[:argc]
    size, ctx = struct.unpack_from("<II", data, rva + 160)
    rsp = struct.unpack_from("<Q", data, ctx + 152)[0]
    registers = {
        name: address(struct.unpack_from("<Q", data, ctx + offset)[0])
        for name, offset in [
            ("rcx", 128),
            ("rdx", 136),
            ("r8", 184),
            ("r9", 192),
            ("rip", 248),
        ]
    }
    stack = []
    trva, _ = streams[3]
    for i in range(struct.unpack_from("<I", data, trva)[0]):
        entry = trva + 4 + 48 * i
        if struct.unpack_from("<I", data, entry)[0] != tid:
            continue
        start, length, loc = struct.unpack_from("<QII", data, entry + 24)
        begin = max(0, rsp - start)
        for offset in range(begin, min(length, begin + 4096), 8):
            value = struct.unpack_from("<Q", data, loc + offset)[0]
            info = address(value)
            if "module" in info:
                stack.append({"slot": hex(start + offset - rsp), **info})
    result = {
        "thread": tid,
        "exception": hex(code),
        "pc": address(pc),
        "parameters": [hex(p) for p in params],
        "registers": registers,
        "stack_candidates": stack[:100],
        "localizer_modules": [name for _, _, _, name in modules if "Chinese" in name],
    }
    return result


if __name__ == "__main__":
    result = read(sys.argv[1])
    print(json.dumps(result, indent=2))
    if len(sys.argv) > 2:
        Path(sys.argv[2]).write_text(json.dumps(result, indent=2), encoding="utf-8")
