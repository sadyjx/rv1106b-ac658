#!/usr/bin/env python3
"""链接后检查：ISR 不得调用 Flash；port 里的 Flash 函数不得执行 PICCONCLR。

用法:
  python3 tools/check_flash_ram.py \\
      --elf sdk/app/projects/AB5682C_240/Output/bin/app.rv32 \\
      --map sdk/app/projects/AB5682C_240/Output/bin/map.txt \\
      --objdir sdk/app/projects/AB5682C_240/Output/obj \\
      --src sdk/app/projects/AB5682C_240

退出码 0：port/main 没有违规。SDK 和 functions/ 里的同类问题只打印，不失败。
"""

import argparse
import os
import re
import struct
import subprocess
import sys

FLASH_BASE = 0x10000000
# PICCONCLR，见 platform/header/sfr.h：SFR4_BASE + 0x0c*4。
PICCONCLR = 0x530
CALL_RELOCS = {"R_RISCV_CALL", "R_RISCV_CALL_PLT", "R_RISCV_JAL"}


def run(cmd):
    return subprocess.check_output(cmd, text=True, errors="replace")


def norm(path):
    return path.replace("\\", "/")


def own_port(obj):
    obj = norm(obj)
    return "projects/AB5682C_240/port/" in obj or obj.endswith("projects/AB5682C_240/main.o")


def own_app(obj):
    return "projects/AB5682C_240/" in norm(obj)


def load_elf_segments(path):
    data = open(path, "rb").read()
    phoff = struct.unpack_from("<I", data, 28)[0]
    phentsize = struct.unpack_from("<H", data, 42)[0]
    phnum = struct.unpack_from("<H", data, 44)[0]
    segs = []
    for i in range(phnum):
        off = phoff + i * phentsize
        p_type, p_offset, p_vaddr, _p_paddr, p_filesz, _p_memsz, _flags, _align = struct.unpack_from(
            "<IIIIIIII", data, off
        )
        if p_type == 1 and p_filesz:
            segs.append((p_vaddr, p_offset, p_filesz))
    return data, segs


def vread(data, segs, addr, n):
    for va, off, size in segs:
        if va <= addr < va + size:
            start = off + (addr - va)
            have = min(n, size - (addr - va))
            return data[start : start + have]
    return b""


def parse_elf_syms(path):
    text = run(["readelf", "-s", "-W", path])
    syms = []
    for line in text.splitlines():
        parts = line.split()
        if len(parts) < 8:
            continue
        try:
            addr = int(parts[1], 16)
            size = int(parts[2])
        except ValueError:
            continue
        typ = parts[3]
        name = parts[-1]
        if typ not in ("FUNC", "NOTYPE", "OBJECT") or name.startswith("$"):
            continue
        syms.append((addr, size, typ, name))
    return syms


def parse_map(path):
    """symbol -> (addr, object). 后出现的同名符号另存进 by_obj。"""
    by_name = {}
    by_obj = {}
    current_obj = None
    alloc = re.compile(
        r"^\s*(?:(\S+)\s+)?(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s+(\S+)\s*$"
    )
    sym = re.compile(r"^\s*(0x[0-9a-fA-F]+)\s+(\S+)\s*$")
    for line in open(path, errors="replace"):
        m = alloc.match(line)
        if m and (".o" in m.group(4) or ".a" in m.group(4)):
            current_obj = norm(m.group(4))
            continue
        m = sym.match(line)
        if not m or current_obj is None:
            continue
        name = m.group(2)
        if name.startswith("0x") or name in ("*",):
            continue
        addr = int(m.group(1), 16)
        by_name.setdefault(name, []).append((addr, current_obj))
        by_obj[(current_obj, name)] = addr
    return by_name, by_obj


def parse_obj(path):
    """返回 (section_of_func, edges)。edges 是 (caller, callee, caller_section)。"""
    symtxt = run(["readelf", "-s", "-W", path])
    sectxt = run(["readelf", "-S", "-W", path])
    reltxt = run(["readelf", "-r", "-W", path])
    sec_name = {}
    for line in sectxt.splitlines():
        m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)", line)
        if m:
            sec_name[int(m.group(1))] = m.group(2)
    funcs = []
    defined = set()
    for line in symtxt.splitlines():
        parts = line.split()
        if len(parts) < 8:
            continue
        try:
            value = int(parts[1], 16)
            size = int(parts[2])
            ndx = int(parts[6])
        except ValueError:
            continue
        name = parts[-1]
        if parts[6] != "UND":
            defined.add(name)
        if parts[3] == "FUNC" and size > 0 and ndx in sec_name:
            funcs.append((sec_name[ndx], value, value + size, name))
    edges = []
    current = None
    for line in reltxt.splitlines():
        m = re.match(r"Relocation section '([^']+)'", line)
        if m:
            current = m.group(1)[5:] if m.group(1).startswith(".rela") else m.group(1)
            continue
        if current is None:
            continue
        parts = line.split()
        if len(parts) < 5 or parts[2] not in CALL_RELOCS:
            continue
        try:
            off = int(parts[0], 16)
        except ValueError:
            continue
        callee = parts[4]
        if callee.startswith(".L"):
            continue
        caller = None
        caller_sec = current
        for sec, lo, hi, name in funcs:
            if sec == current and lo <= off < hi:
                caller = name
                caller_sec = sec
                break
        if caller is None and funcs:
            # -ffunction-sections：段里通常只有一个函数，偏移对不上时归到该段唯一函数。
            only = [f for f in funcs if f[0] == current]
            if len(only) == 1:
                caller = only[0][3]
                caller_sec = only[0][0]
        if caller:
            edges.append((caller, callee, caller_sec))
    isr = [name for sec, _lo, _hi, name in funcs if ".com_text.isr" in sec]
    return defined, edges, isr


def registered_handlers(src):
    pats = [
        re.compile(r"sys_irq_init\s*\([^,]+,[^,]+,\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)"),
        re.compile(
            r"extab_user_isr_set\s*\([^,]+,[^,]+,[^,]+,\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)"
        ),
        re.compile(r"bsp_uart_init\s*\([^,]+,[^,]+,\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)"),
    ]
    found = {}
    for dirpath, _dirs, files in os.walk(src):
        for fn in files:
            if not fn.endswith((".c", ".h")):
                continue
            path = os.path.join(dirpath, fn)
            try:
                text = open(path, errors="replace").read()
            except OSError:
                continue
            for pat in pats:
                for name in pat.findall(text):
                    found.setdefault(name, []).append(norm(path))
    return found


def is_sw_imm(word, imm):
    if (word & 0x7F) != 0x23:
        return False
    if ((word >> 12) & 7) != 2:
        return False
    if ((word >> 15) & 0x1F) != 0:
        return False
    enc = ((word >> 7) & 0x1F) | (((word >> 25) & 0x7F) << 5)
    if enc & 0x800:
        enc -= 0x1000
    return enc == imm


def flash_piccon(data, segs, syms):
    hits = []
    for addr, size, typ, name in syms:
        if typ != "FUNC" or size <= 0 or addr < FLASH_BASE:
            continue
        blob = vread(data, segs, addr, size)
        i = 0
        while i + 1 < len(blob):
            half = int.from_bytes(blob[i : i + 2], "little")
            if (half & 3) != 3:
                i += 2
                continue
            if i + 4 > len(blob):
                break
            word = int.from_bytes(blob[i : i + 4], "little")
            if is_sw_imm(word, PICCONCLR):
                hits.append((name, addr + i))
                break
            i += 4
    return hits


def resolve(callee, obj, defined, by_name, by_obj, elf_funcs):
    key_obj = norm(obj)
    if callee in defined and (key_obj, callee) in by_obj:
        return by_obj[(key_obj, callee)], key_obj
    cands = by_name.get(callee, [])
    if len(cands) == 1:
        return cands[0]
    if callee in defined:
        for addr, owner in cands:
            if owner == key_obj:
                return addr, owner
    elf_cands = elf_funcs.get(callee, [])
    if len(elf_cands) == 1:
        return elf_cands[0], ""
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", required=True)
    ap.add_argument("--map", required=True)
    ap.add_argument("--objdir", required=True)
    ap.add_argument("--src", required=True)
    args = ap.parse_args()

    by_name, by_obj = parse_map(args.map)
    data, segs = load_elf_segments(args.elf)
    elf_syms = parse_elf_syms(args.elf)
    elf_funcs = {}
    for addr, _size, typ, name in elf_syms:
        if typ in ("FUNC", "NOTYPE") and addr:
            elf_funcs.setdefault(name, []).append(addr)

    graph = {}  # caller -> list of (callee, addr or None, obj or "", caller_obj, caller_sec)
    isr_roots = {}  # name -> object
    obj_files = []
    for dirpath, _dirs, files in os.walk(args.objdir):
        for fn in files:
            if fn.endswith(".o"):
                obj_files.append(os.path.join(dirpath, fn))
    for obj in obj_files:
        try:
            magic = open(obj, "rb").read(4)
        except OSError:
            continue
        if magic != b"\x7fELF":
            continue
        try:
            defined, edges, isr = parse_obj(obj)
        except subprocess.CalledProcessError as exc:
            print("readelf 失败:", obj, exc)
            return 1
        obj_n = norm(obj)
        for name in isr:
            isr_roots.setdefault(name, obj_n)
        for caller, callee, sec in edges:
            addr_obj = resolve(callee, obj_n, defined, by_name, by_obj, elf_funcs)
            if addr_obj is None:
                graph.setdefault(caller, []).append((callee, None, "", obj_n, sec))
            else:
                graph.setdefault(caller, []).append(
                    (callee, addr_obj[0], addr_obj[1], obj_n, sec)
                )

    reg = registered_handlers(args.src)
    for name, paths in reg.items():
        owners = [obj for _addr, obj in by_name.get(name, [])]
        isr_roots.setdefault(name, owners[0] if owners else paths[0])

    errors = []
    warns = []

    def walk(root, root_obj):
        seen = set()
        stack = [(root, [root])]
        while stack:
            name, chain = stack.pop()
            if name in seen:
                continue
            seen.add(name)
            for callee, addr, obj, _caller_obj, _sec in graph.get(name, []):
                if addr is not None and addr >= FLASH_BASE:
                    line = "%s -> %s @ 0x%08x (%s)" % (
                        " -> ".join(chain),
                        callee,
                        addr,
                        obj or "?",
                    )
                    if own_app(root_obj):
                        errors.append("ISR 调用 Flash: " + line)
                    else:
                        warns.append("ISR 调用 Flash: " + line)
                elif addr is None:
                    if own_app(root_obj):
                        warns.append(
                            "ISR 调用未解析: %s -> %s" % (" -> ".join(chain), callee)
                        )
                else:
                    stack.append((callee, chain + [callee]))

    for name, obj in sorted(isr_roots.items()):
        walk(name, obj)

    pic = flash_piccon(data, segs, elf_syms)
    for name, at in pic:
        owners = by_name.get(name, [])
        owned = ""
        for addr, obj in owners:
            if addr <= at < addr + 0x10000:
                owned = obj
                break
        if not owned and owners:
            owned = owners[0][1]
        msg = "Flash 中执行 PICCONCLR: %s @ 0x%08x (%s)" % (name, at, owned or "?")
        if own_port(owned):
            errors.append(msg)
        else:
            warns.append(msg)

    abs_sym = {}
    for addr, _size, _typ, name in elf_syms:
        if name in ("__sram_size", "__comm_size", "__bss_size"):
            abs_sym[name] = addr
    if len(abs_sym) == 3:
        remain = abs_sym["__sram_size"] - abs_sym["__comm_size"] - abs_sym["__bss_size"]
        print(
            "SRAM total=0x%X comm=0x%X bss=0x%X remain=0x%X"
            % (
                abs_sym["__sram_size"],
                abs_sym["__comm_size"],
                abs_sym["__bss_size"],
                remain,
            )
        )

    print("ISR 根 %d 个，PICCONCLR 在 Flash 的函数 %d 个" % (len(isr_roots), len(pic)))
    proj_warn = [w for w in warns if "projects/AB5682C_240/" in w]
    sdk_warn = [w for w in warns if w not in proj_warn]
    for msg in errors:
        print("ERROR", msg)
    for msg in proj_warn:
        print("WARN", msg)
    if sdk_warn:
        print("WARN SDK/库 同类问题 %d 条（不导致失败），前 12 条：" % len(sdk_warn))
        for msg in sdk_warn[:12]:
            print("WARN", msg)
    if errors:
        print("失败 %d 条" % len(errors))
        return 1
    print("通过（port/main 无违规）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
