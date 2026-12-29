#!/usr/bin/env python3
"""Capstone x86-32 disassembler & Dec20<->Oct06 symbol annotator for Crack/fr3.exe.

Given a Dec 20 2004 address range or function name (from upstream/fr3-re/docs/functions.csv),
locates the matching code in retail Oct 06 2004 Crack/fr3.exe using byte/prologue anchors
and prints clean annotated disassembly with resolved symbol names and string literals!
"""
import argparse
import csv
import struct
import sys
from pathlib import Path
import capstone
import pefile

sys.stdout.reconfigure(encoding="utf-8", errors="replace")

EXE_PATH = Path(r"E:\AI\FR3-SWITCH\retail_ro\iso_files\Crack\fr3.exe")
DOCS_DIR = Path(r"E:\AI\FR3-SWITCH\upstream\fr3-re\docs")


class PeImage:
    def __init__(self, path: Path):
        self.pe = pefile.PE(str(path), fast_load=True)
        self.img_base = self.pe.OPTIONAL_HEADER.ImageBase
        self.sections = []
        for s in self.pe.sections:
            name = s.Name.rstrip(b"\x00").decode("latin-1")
            va = self.img_base + s.VirtualAddress
            data = s.get_data()
            self.sections.append((name, va, va + len(data), data))
            if name == "AUTO":
                self.code_va, self.code_data = va, data
            elif name == "DGROUP":
                self.data_va, self.data_data = va, data

    def read_bytes(self, va: int, size: int) -> bytes:
        for _, start, end, data in self.sections:
            if start <= va and va + size <= end:
                off = va - start
                return data[off:off + size]
        return b""

    def read_cstr(self, va: int):
        if not (self.data_va <= va < self.data_va + len(self.data_data)):
            return None
        off = va - self.data_va
        end = self.data_data.find(b"\x00", off)
        if end < 0 or end - off == 0 or end - off > 120:
            return None
        raw = self.data_data[off:end]
        if all((0x20 <= b < 0x7f) or b in (9, 10, 13) for b in raw):
            return raw.decode("ascii")
        return None


def load_symbols():
    """Load Dec 20 2004 functions.csv and symbols.csv."""
    funcs = {}      # va -> (size, name, status)
    by_name = {}
    with (DOCS_DIR / "functions.csv").open(encoding="utf-8", errors="replace") as f:
        for row in csv.reader(f):
            if not row or row[0] == "address":
                continue
            va = int(row[0], 16)
            sz = int(row[1])
            name = row[2]
            status = row[3]
            funcs[va] = (sz, name, status)
            by_name[name] = (va, sz, status)

    syms = {}       # va -> (name, kind)
    with (DOCS_DIR / "symbols.csv").open(encoding="utf-8", errors="replace") as f:
        for row in csv.reader(f):
            if not row or row[0] == "address":
                continue
            va = int(row[0], 16)
            syms[va] = (row[1], row[2])
    return funcs, by_name, syms


def find_code_delta(pe: PeImage, dec_va: int, funcs: dict) -> int:
    """Estimate local Oct06 - Dec20 code address delta around dec_va by scanning for
    exact function-boundary (int3/nop padding + prologue) spacing near dec_va."""
    # Find 4 consecutive functions around dec_va in functions.csv
    sorted_vas = sorted(funcs.keys())
    import bisect
    idx = bisect.bisect_left(sorted_vas, dec_va)
    start_idx = max(0, idx - 2)
    sample = sorted_vas[start_idx:start_idx + 6]
    if len(sample) < 3:
        return 0
    # Compute pairwise spacings between aligned function starts
    gaps = [sample[i + 1] - sample[i] for i in range(len(sample) - 1)]

    # Scan Oct06 code in [dec_va - 0x2000, dec_va + 0x2000] on 16-byte boundaries
    # checking where function boundaries (preceded by ret/nop/jmp/int3/zero) align with all gaps
    best_delta = 0
    best_score = -1
    lo = max(pe.code_va, (sample[0] - 0x2000) & ~0xF)
    hi = min(pe.code_va + len(pe.code_data) - sum(gaps) - 16, sample[0] + 0x2000)
    for cand in range(lo, hi, 16):
        score = 0
        for k, va in enumerate(sample):
            pos = cand + (va - sample[0])
            off = pos - pe.code_va
            if off < 2 or off + 4 >= len(pe.code_data):
                continue
            prev = pe.code_data[off - 1]
            cur = pe.code_data[off]
            # Watcom aligns functions to 16B with 0x90/0x00/0xCC or ends prev with C3/C2/EB/E9
            if prev in (0x00, 0x90, 0xCC, 0xC3) and cur in (0x50, 0x51, 0x52, 0x53, 0x55, 0x56, 0x57, 0x81, 0x83, 0x89, 0x8B, 0xA1, 0xB8, 0x31, 0x33, 0xD9, 0xDD, 0xC3, 0xE8, 0xE9):
                score += 1
        if score > best_score:
            best_score = score
            best_delta = cand - sample[0]
    return best_delta


def build_piecewise_code_map(pe: PeImage, funcs: dict):
    """Map every Dec20 function VA -> Oct06 VA via rolling local delta estimation
    across 16-byte aligned blocks (handles inserted code regions cleanly!)."""
    sorted_vas = sorted(funcs.keys())
    # Sample anchor points every 80 functions across the entire binary
    anchors = []  # list of (dec_va, delta)
    for i in range(0, len(sorted_vas), 80):
        va = sorted_vas[i]
        d = find_code_delta(pe, va, funcs)
        anchors.append((va, d))

    import bisect
    anchor_vas = [a[0] for a in anchors]
    dec_to_oct = {}
    oct_to_name = {}
    for va in sorted_vas:
        idx = bisect.bisect_right(anchor_vas, va) - 1
        if idx < 0:
            idx = 0
        delta = anchors[idx][1]
        oct_va = va + delta
        dec_to_oct[va] = oct_va
        oct_to_name[oct_va] = funcs[va][1]
    return dec_to_oct, oct_to_name


def disasm_range(pe: PeImage, funcs, syms, dec_start: int, dec_end: int, delta_override=None, data_delta=0x34):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = False

    dec_to_oct, oct_to_name = build_piecewise_code_map(pe, funcs)
    delta = delta_override if delta_override is not None else find_code_delta(pe, dec_start, funcs)
    print(f"; Range Dec20 0x{dec_start:08x}..0x{dec_end:08x} | local code_delta={delta:+d} (0x{delta:x}) | data_delta={data_delta:+d}")

    target_vas = [va for va in sorted(funcs.keys()) if dec_start <= va < dec_end]
    for va in target_vas:
        sz, name, status = funcs[va]
        oct_va = va + delta
        raw = pe.read_bytes(oct_va, sz)
        print(f"\n; === {name} [Dec20=0x{va:08x} Oct06=0x{oct_va:08x} size={sz} status={status}] ===")
        for insn in md.disasm(raw, oct_va):
            note = []
            # Resolve direct call/jmp targets using global Oct06 -> function name map!
            if insn.mnemonic in ("call", "jmp") and insn.op_str.startswith("0x"):
                try:
                    t_oct = int(insn.op_str, 16)
                    if t_oct in oct_to_name:
                        note.append(f"-> {oct_to_name[t_oct]}")
                    elif (t_oct - delta) in funcs:
                        note.append(f"-> {funcs[t_oct - delta][1]}")
                    elif t_oct in funcs:
                        note.append(f"-> {funcs[t_oct][1]}")
                except ValueError:
                    pass
            # Resolve DGROUP immediate addresses (strings / symbols)
            for tok in insn.op_str.replace("[", " ").replace("]", " ").replace(",", " ").replace("+", " ").split():
                if tok.startswith("0x") and len(tok) >= 8:
                    try:
                        addr = int(tok, 16)
                        if pe.data_va <= addr < pe.data_va + len(pe.data_data):
                            s = pe.read_cstr(addr)
                            if s:
                                note.append(f'"{s}"')
                            d_dec = addr - data_delta
                            if d_dec in syms:
                                note.append(f"sym={syms[d_dec][0]}")
                    except ValueError:
                        pass
            comment = ("  ; " + " | ".join(note)) if note else ""
            print(f"  {insn.address:08x}: {insn.mnemonic:<7s} {insn.op_str}{comment}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--start", required=True, help="Dec20 start VA (hex)")
    ap.add_argument("--end", required=True, help="Dec20 end VA (hex)")
    ap.add_argument("--delta", type=lambda x: int(x, 0), default=None)
    ap.add_argument("--data-delta", type=lambda x: int(x, 0), default=0x34)
    args = ap.parse_args()

    pe = PeImage(EXE_PATH)
    funcs, _, syms = load_symbols()
    disasm_range(pe, funcs, syms, int(args.start, 16), int(args.end, 16), args.delta, args.data_delta)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
