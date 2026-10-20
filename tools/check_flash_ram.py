#!/usr/bin/env python3
"""链接后检查：ISR 不得调用 Flash；关中断区间不得调用 Flash。

用法:
  python3 tools/check_flash_ram.py \\
      --elf sdk/app/projects/AB5682C_240/Output/bin/app.rv32 \\
      --map sdk/app/projects/AB5682C_240/Output/bin/map.txt \\
      --objdir sdk/app/projects/AB5682C_240/Output/obj \\
      --src sdk/app/projects/AB5682C_240

退出码 0：port/main 没有违规。SDK 和 functions/ 里的同类问题只打印，不失败。

关中断检查：函数里出现对 PICCONCLR(0x530) 的 sw 之后、对 PICCON(0x540)
的 sw 之前，直接调用以及这些调用再调出去的函数，地址 >= 0x10000000 即违规。
SRAM 里关中断、再调用 Flash（含被调函数自己不关中断）也会失败。
"""

import argparse
import bisect
import os
import re
import struct
import subprocess
import sys

FLASH_BASE = 0x10000000
# PICCONCLR / PICCON，见 platform/header/sfr.h：SFR4_BASE + 0x0c*4 / 0x10*4。
PICCONCLR = 0x530
PICCON = 0x540
# 编译器用 tp 指向 ROM 里的 __riscv_save/restore。见链接结果 tp = 0x84800。
TP_BASE = 0x84800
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


def orphan_alloc_sections(elf, script):
    """ELF 里占地址、链接脚本却没写的段。孤立段由链接器随手放，可能落到 Flash 地址。"""
    text = open(script, encoding="utf-8", errors="replace").read()
    defined = set(re.findall(r"(?m)^\s*(\.[A-Za-z_][\w.]*)\b[^;=:\n]*:", text))
    out = []
    for line in run(["readelf", "-S", "-W", elf]).splitlines():
        m = re.match(r"\s*\[\s*\d+\]\s+(.*)", line)
        if not m:
            continue
        # Name Type Addr Off Size ES [Flg] Lk Inf Al，Flg 可以为空
        parts = m.group(1).split()
        if len(parts) not in (9, 10):
            continue
        flags = parts[6] if len(parts) == 10 else ""
        if "A" in flags and parts[0] not in defined:
            out.append((parts[0], parts[1], int(parts[2], 16), int(parts[4], 16)))
    return out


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
    """symbol -> (addr, object). 后出现的同名符号另存进 by_obj。

    ranges 是链接脚本分配行 (addr, size, object)，用来给 static 函数找归属。
    """
    by_name = {}
    by_obj = {}
    ranges = []
    current_obj = None
    alloc = re.compile(
        r"^\s*(?:(\S+)\s+)?(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)\s+(\S+)\s*$"
    )
    sym = re.compile(r"^\s*(0x[0-9a-fA-F]+)\s+(\S+)\s*$")
    for line in open(path, errors="replace"):
        m = alloc.match(line)
        if m and (".o" in m.group(4) or ".a" in m.group(4)):
            current_obj = norm(m.group(4))
            addr = int(m.group(2), 16)
            size = int(m.group(3), 16)
            if size:
                ranges.append((addr, size, current_obj))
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
    ranges.sort()
    return by_name, by_obj, ranges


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


def _sext(val, bits):
    sign = 1 << (bits - 1)
    return (val & (sign - 1)) - (val & sign)


def _j_imm(word):
    imm = ((word >> 21) & 0x3FF) << 1
    imm |= ((word >> 20) & 1) << 11
    imm |= ((word >> 12) & 0xFF) << 12
    imm |= ((word >> 31) & 1) << 20
    return _sext(imm, 21)


def _b_imm(word):
    imm = ((word >> 8) & 0xF) << 1
    imm |= ((word >> 25) & 0x3F) << 5
    imm |= ((word >> 7) & 1) << 11
    imm |= ((word >> 31) & 1) << 12
    return _sext(imm, 13)


def _cj_imm(half):
    imm = ((half >> 3) & 0x7) << 1
    imm |= ((half >> 11) & 0x1) << 4
    imm |= ((half >> 2) & 0x1) << 5
    imm |= ((half >> 7) & 0x1) << 6
    imm |= ((half >> 6) & 0x1) << 7
    imm |= ((half >> 9) & 0x3) << 8
    imm |= ((half >> 8) & 0x1) << 10
    imm |= ((half >> 12) & 0x1) << 11
    return _sext(imm, 12)


def _cb_imm(half):
    imm = ((half >> 3) & 0x3) << 1
    imm |= ((half >> 10) & 0x3) << 3
    imm |= ((half >> 2) & 0x1) << 5
    imm |= ((half >> 5) & 0x3) << 6
    imm |= ((half >> 12) & 0x1) << 8
    return _sext(imm, 9)


# 调用会冲掉除被调用者保存寄存器以外的值。s0–s11 可以带着 PICCON 地址穿过 memcpy。
_CALLER_SAVED = frozenset([1, 5, 6, 7] + list(range(10, 18)) + list(range(28, 32)))


def _c_defs(half):
    """压缩指令写了哪些寄存器。认不出就返回 None，调用方丢掉全部地址常数。"""
    op = half & 3
    funct3 = (half >> 13) & 7
    rd = (half >> 7) & 0x1F
    if op == 0:
        if funct3 == 6:
            return frozenset()
        if funct3 in (0, 2):
            return frozenset([8 + ((half >> 2) & 7)])
        return None
    if op == 1:
        if funct3 == 0:
            return frozenset([rd]) if rd else frozenset()
        if funct3 == 1:
            return frozenset([1])
        if funct3 in (2, 3):
            return frozenset([rd]) if rd else frozenset()
        if funct3 == 4:
            return frozenset([8 + ((half >> 7) & 7)])
        if funct3 in (5, 6, 7):
            return frozenset()
        return None
    if op == 2:
        rs2 = (half >> 2) & 0x1F
        if funct3 == 6:
            return frozenset()
        if funct3 in (0, 2):
            return frozenset([rd]) if rd else frozenset()
        if funct3 == 4:
            link = (half >> 12) & 1
            if rs2 == 0 and rd != 0 and link == 0:
                return frozenset()
            if rs2 == 0 and rd != 0 and link == 1:
                return frozenset([1])
            if rd == 0:
                return frozenset()
            return frozenset([rd])
        return None
    return None


def _i_defs(word):
    op = word & 0x7F
    rd = (word >> 7) & 0x1F
    if op in (0x23, 0x63):
        return frozenset()
    if op in (0x03, 0x13, 0x17, 0x33, 0x37, 0x6F, 0x67):
        return frozenset([rd]) if rd else frozenset()
    return None


def _cs_imm(half):
    """c.lw / c.sw 的偏移。"""
    imm = ((half >> 10) & 0x7) << 3
    imm |= ((half >> 6) & 0x1) << 2
    imm |= ((half >> 5) & 0x1) << 6
    return imm


def _store_imm(word):
    imm = ((word >> 7) & 0x1F) | (((word >> 25) & 0x7F) << 5)
    return _sext(imm, 12)


def decode_func(blob, base):
    """指令边界上的控制流。jalr 用紧挨着的 auipc，或 tp 相对 ROM。

    每条指令是 (长度, kind, info, defs)。defs 为 None 表示认不出写了哪些寄存器。
    """
    ins = {}
    i = 0
    while i + 1 < len(blob):
        pc = base + i
        half = int.from_bytes(blob[i : i + 2], "little")
        if (half & 3) != 3:
            op = half & 3
            funct3 = (half >> 13) & 7
            kind, info = "op", None
            if op == 0 and funct3 == 6:
                # c.sw rs2', imm(rs1')。crit_rearm_tx 用它把 PICCON 写回 s1。
                kind, info = "sw", (8 + ((half >> 7) & 7), _cs_imm(half))
            elif op == 1 and funct3 in (1, 5):
                target = (pc + _cj_imm(half)) & 0xFFFFFFFF
                kind = "call" if funct3 == 1 else "tail"
                info = target
            elif op == 1 and funct3 in (6, 7):
                kind, info = "br", (pc + _cb_imm(half)) & 0xFFFFFFFF
            elif op == 2 and funct3 == 4:
                rs1 = (half >> 7) & 0x1F
                rs2 = (half >> 2) & 0x1F
                link = (half >> 12) & 1
                if rs2 == 0 and rs1 != 0:
                    if link == 0 and rs1 == 1:
                        kind = "ret"
                    elif link == 0:
                        kind = "tail_reg"
                    else:
                        kind = "call_reg"
                elif link == 0 and rs1 != 0 and rs2 != 0:
                    kind, info = "mv", (rs1, rs2)
            ins[pc] = (2, kind, info, _c_defs(half))
            i += 2
            continue
        if i + 4 > len(blob):
            break
        word = int.from_bytes(blob[i : i + 4], "little")
        op = word & 0x7F
        rd = (word >> 7) & 0x1F
        funct3 = (word >> 12) & 7
        rs1 = (word >> 15) & 0x1F
        kind, info = "op", None
        if op == 0x13 and funct3 == 0 and rs1 == 0:
            kind, info = "seti", (rd, _sext(word >> 20, 12))
        elif op == 0x13 and funct3 == 0:
            kind, info = "addi", (rd, rs1, _sext(word >> 20, 12))
        elif op == 0x17:
            imm = word & 0xFFFFF000
            if imm & 0x80000000:
                imm -= 0x100000000
            kind, info = "auipc", (rd, (pc + imm) & 0xFFFFFFFF)
        elif op == 0x6F:
            target = (pc + _j_imm(word)) & 0xFFFFFFFF
            kind, info = ("tail", target) if rd == 0 else ("call", target)
        elif op == 0x67:
            imm = _sext(word >> 20, 12)
            if rs1 == 1 and imm == 0 and rd == 0:
                kind = "ret"
            else:
                kind, info = "jalr_raw", (rd, rs1, imm)
        elif op == 0x63:
            kind, info = "br", (pc + _b_imm(word)) & 0xFFFFFFFF
        elif op == 0x23 and funct3 == 2:
            kind, info = "sw", (rs1, _store_imm(word))
        ins[pc] = (4, kind, info, _i_defs(word))
        i += 4
    for pc, (n, kind, info, defs) in list(ins.items()):
        if kind != "jalr_raw":
            continue
        rd, rs1, imm = info
        target = None
        if rs1 == 4:
            target = (TP_BASE + imm) & 0xFFFFFFFF
        else:
            prev = pc - 4
            if prev in ins:
                _pn, pk, pinfo, _pd = ins[prev]
                if pk == "auipc" and pinfo[0] == rs1:
                    target = (pinfo[1] + imm) & 0xFFFFFFFF
        ins[pc] = (n, "tail" if rd == 0 else "call", target, defs)
    return ins


def _drop_regs(consts, regs):
    if regs is None:
        return ()
    return tuple((r, v) for r, v in consts if r not in regs)


def _set_reg(consts, rd, val):
    consts = [(r, v) for r, v in consts if r != rd]
    if val in (PICCON, PICCONCLR):
        consts.append((rd, val))
    consts.sort()
    return tuple(consts)


def calls_while_off(ins, base, size, entry_off):
    """entry_off 为真表示进入函数时中断已经关掉。返回 (pc, target 或 None)。

    consts 记下哪个寄存器里是 PICCON / PICCONCLR 的地址。gcc 会把 0x540 放进 s2，
    恢复时写 sw rs, 0(s2)，而不是 sw rs, 0x540(x0)。
    """
    end = base + size
    found = []
    seen_on = set()
    seen_off = set()
    stack = [(base, bool(entry_off), ())]
    while stack:
        pc, gie, consts = stack.pop()
        if pc not in ins:
            continue
        if gie:
            if (pc, consts) in seen_on:
                continue
            seen_on.add((pc, consts))
        else:
            # 这一点已经在中断关闭时走过，再按开着走不会多发现调用。
            if (pc, consts) in seen_on or (pc, consts) in seen_off:
                continue
            seen_off.add((pc, consts))
        n, kind, info, defs = ins[pc]
        fall = pc + n
        cmap = dict(consts)
        if kind == "seti":
            rd, imm = info
            consts = _set_reg(consts, rd, imm)
        elif kind == "addi" and info[2] == 0:
            consts = _set_reg(consts, info[0], cmap.get(info[1]))
        elif kind == "mv":
            consts = _set_reg(consts, info[0], cmap.get(info[1]))
        elif kind == "sw":
            rs1, imm = info
            if rs1 == 0:
                addr = imm
            elif rs1 in cmap:
                addr = cmap[rs1] + imm
            else:
                addr = None
            if addr == PICCONCLR:
                gie = True
            elif addr == PICCON:
                gie = False
            consts = _drop_regs(consts, defs)
        elif kind in ("call", "tail", "call_reg", "tail_reg"):
            consts = _drop_regs(consts, set(defs or ()) | set(_CALLER_SAVED))
        else:
            consts = _drop_regs(consts, defs)

        def go(nxt, gie_now=gie, consts_now=consts):
            stack.append((nxt, gie_now, consts_now))

        if kind == "ret":
            continue
        if kind in ("call", "tail", "j"):
            inside = isinstance(info, int) and base <= info < end
            if kind == "j" or (kind == "tail" and inside):
                if inside:
                    go(info)
                elif gie:
                    found.append((pc, info if isinstance(info, int) else None))
                continue
            if inside and kind == "call":
                go(info)
                go(fall)
                continue
            if gie:
                found.append((pc, info if isinstance(info, int) else None))
            if kind == "call":
                go(fall)
            continue
        if kind == "br":
            go(fall)
            if isinstance(info, int) and base <= info < end:
                go(info)
            continue
        if kind == "tail_reg":
            if gie:
                found.append((pc, None))
            continue
        if kind == "call_reg":
            if gie:
                found.append((pc, None))
            go(fall)
            continue
        go(fall)
    return found


def gie_flash_calls(funcs, owner_of):
    """funcs: addr -> (size, name, ins)。关中断区间（含被调的 SRAM 函数）碰到 Flash 就记一条。"""
    addrs = sorted(funcs)
    errors = []
    warns = []

    def lookup(target):
        i = bisect.bisect_right(addrs, target) - 1
        if i < 0:
            return None
        addr = addrs[i]
        size, _name, _ins = funcs[addr]
        if addr <= target < addr + size:
            return addr
        return None

    def callee_name(target):
        hit = lookup(target)
        if hit is not None:
            return funcs[hit][1]
        return "0x%08x" % target

    for addr in addrs:
        size, name, ins = funcs[addr]
        direct = calls_while_off(ins, addr, size, False)
        if not direct:
            continue
        root_obj = owner_of(addr)
        queue = []
        for pc, tgt in direct:
            queue.append((tgt, [name], pc))
        seen_body = set()
        reported = set()
        while queue:
            tgt, chain, pc = queue.pop()
            key = (tuple(chain), tgt, pc)
            if key in reported:
                continue
            reported.add(key)
            if tgt is None:
                if own_port(root_obj):
                    warns.append(
                        "关中断区间跳转未解析: %s @ 0x%08x (%s)"
                        % (" -> ".join(chain), pc, root_obj or "?")
                    )
                continue
            if tgt >= FLASH_BASE:
                msg = "关中断区间调用 Flash: %s -> %s @ 0x%08x (%s)" % (
                    " -> ".join(chain),
                    callee_name(tgt),
                    tgt,
                    root_obj or "?",
                )
                if own_port(root_obj):
                    errors.append(msg)
                else:
                    warns.append(msg)
                continue
            body = lookup(tgt)
            if body is None or body in seen_body:
                continue
            seen_body.add(body)
            csize, cname, cins = funcs[body]
            for npc, ntgt in calls_while_off(cins, body, csize, True):
                queue.append((ntgt, chain + [cname], npc))
    return errors, warns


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
    ap.add_argument("--ld-script", help="预处理后的链接脚本，缺省 <objdir>/ram.o")
    args = ap.parse_args()

    by_name, by_obj, ranges = parse_map(args.map)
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

    script = args.ld_script or os.path.join(args.objdir, "ram.o")
    if os.path.exists(script):
        for name, typ, addr, size in orphan_alloc_sections(args.elf, script):
            errors.append(
                "孤立段 %s (%s) @ 0x%08x size 0x%x：链接脚本没写，位置由链接器决定" % (name, typ, addr, size)
            )
    else:
        print("WARN 找不到链接脚本 %s，跳过孤立段检查" % script)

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

    def owner_of(addr):
        i = bisect.bisect_right(ranges, (addr, 1 << 64, "")) - 1
        while i >= 0:
            start, size, obj = ranges[i]
            if start <= addr < start + size:
                return obj
            if start + size <= addr:
                break
            i -= 1
        return ""

    gie_funcs = {}
    for addr, size, typ, name in elf_syms:
        if typ != "FUNC" or size <= 0 or not addr:
            continue
        blob = vread(data, segs, addr, size)
        if len(blob) < 2:
            continue
        gie_funcs[addr] = (len(blob), name, decode_func(blob, addr))
    gie_err, gie_warn = gie_flash_calls(gie_funcs, owner_of)
    errors.extend(gie_err)
    warns.extend(gie_warn)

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
