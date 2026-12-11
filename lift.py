#!/usr/bin/env python3
"""
x86-32 (PE) -> C static recompiler for HTruck.exe

Entrada : orig.exe + orig.asm (objdump -d -M intel,intel-mnemonic --no-show-raw-insn)
Saida   : out/gen_funcs_*.c, out/gen_table.c, out/gen_imports.c, out/report.txt

Modelo: registradores/flags sao globais C (como a CPU), a memoria do guest e a memoria real
nos mesmos enderecos de 32 bits (ImageBase 0x400000), a pilha do guest e uma pilha real baixa.
Cada funcao do binario vira  void f_XXXXXXXX(void). CALL empilha o retorno e chama a funcao C;
RET desempilha e retorna.
"""
import re, sys, struct, os, collections, subprocess

EXE = sys.argv[1] if len(sys.argv) > 1 else "orig.exe"
ASM = sys.argv[2] if len(sys.argv) > 2 else "orig.asm"
OUT = sys.argv[3] if len(sys.argv) > 3 else "out"
os.makedirs(OUT, exist_ok=True)

# ----------------------------------------------------------------- PE
pe = open(EXE, "rb").read()
e_lfanew = struct.unpack_from("<I", pe, 0x3c)[0]
nsec = struct.unpack_from("<H", pe, e_lfanew + 6)[0]
optsz = struct.unpack_from("<H", pe, e_lfanew + 20)[0]
opt = e_lfanew + 24
IMAGEBASE = struct.unpack_from("<I", pe, opt + 28)[0]
ENTRY = IMAGEBASE + struct.unpack_from("<I", pe, opt + 16)[0]
dd = opt + 96
sections = []
so = opt + optsz
for i in range(nsec):
    nm = pe[so + i*40: so + i*40 + 8].rstrip(b"\0").decode()
    vs, va, rs, ro = struct.unpack_from("<IIII", pe, so + i*40 + 8)
    sections.append((nm, IMAGEBASE + va, max(vs, rs), ro, rs if ro else 0))
TEXT = [s for s in sections if s[0] == "BEGTEXT"][0]
TEXT_LO, TEXT_HI = TEXT[1], TEXT[1] + TEXT[2]


def size_ok_call(text, a, nxt):
    return (nxt - a) == 5


def rd32(va):
    for nm, base, vs, ro, rs in sections:
        if base <= va < base + vs:
            off = va - base
            if ro and off + 4 <= rs:
                return struct.unpack_from("<I", pe, ro + off)[0]
            return 0
    return None


# imports: va of IAT slot -> (dll, name)
IMPORTS = {}
imp_rva, imp_sz = struct.unpack_from("<II", pe, dd + 8)
p = imp_rva + IMAGEBASE
while True:
    ilt, _, _, name_rva, iat = (rd32(p), rd32(p+4), rd32(p+8), rd32(p+12), rd32(p+16))
    if not name_rva:
        break
    def cstr(va):
        out = b""
        while True:
            for nm, base, vs, ro, rs in sections:
                if base <= va < base + rs:
                    b = pe[ro + va - base]
                    break
            else:
                return out.decode()
            if b == 0:
                return out.decode()
            out += bytes([b]); va += 1
    dll = cstr(IMAGEBASE + name_rva)
    thunk = IMAGEBASE + (ilt or iat)
    slot = IMAGEBASE + iat
    while True:
        v = rd32(thunk)
        if not v:
            break
        if v & 0x80000000:
            nm = "ord%d" % (v & 0xffff)
        else:
            nm = cstr(IMAGEBASE + v + 2)
        IMPORTS[slot] = (dll, nm)
        thunk += 4; slot += 4
    p += 20

# relocations -> set of absolute dword targets that point into .text
reloc_targets = set()
rrva, rsz = struct.unpack_from("<II", pe, dd + 5*8)
if rrva:
    base_off = None
    for nm, base, vs, ro, rs in sections:
        if nm == ".reloc":
            base_off = ro
    q = base_off
    end = base_off + rsz
    while q < end:
        page, blk = struct.unpack_from("<II", pe, q)
        if blk < 8:
            break
        for k in range((blk - 8) // 2):
            w = struct.unpack_from("<H", pe, q + 8 + 2*k)[0]
            if w >> 12 == 3:
                va = IMAGEBASE + page + (w & 0xfff)
                v = rd32(va)
                if v and TEXT_LO <= v < TEXT_HI:
                    reloc_targets.add(v)
        q += blk

# ----------------------------------------------------------------- disassembly map
INS = {}          # addr -> (addr, text)
ORDER = []
for ln in open(ASM, errors="replace"):
    m = re.match(r"\s+([0-9a-f]+):\t(.*)$", ln)
    if m:
        a = int(m.group(1), 16)
        INS[a] = m.group(2).strip()
        ORDER.append(a)
NEXT = {}
for i, a in enumerate(ORDER[:-1]):
    NEXT[a] = ORDER[i + 1]
ORDER_SET = set(ORDER)


def decode_at(a):
    """Desmonta em 'a' mesmo se a varredura linear estava desalinhada. Retorna (texto, tamanho)."""
    if a in INS and a in NEXT:
        return INS[a], NEXT[a] - a
    off = None
    for nm, base, vs, ro, rs in sections:
        if base <= a < base + rs:
            off = ro + a - base
    if off is None:
        return None, 0
    open("/tmp/_chunk.bin", "wb").write(pe[off:off + 16])
    r = subprocess.run(["objdump", "-D", "-b", "binary", "-mi386", "-M", "intel,intel-mnemonic",
                        "--no-show-raw-insn", "--adjust-vma=0x%x" % a, "/tmp/_chunk.bin"],
                       capture_output=True, text=True).stdout
    for ln in r.splitlines():
        m = re.match(r"\s+([0-9a-f]+):\t(.*)$", ln)
        if m and int(m.group(1), 16) == a:
            # tamanho = proximo endereco listado
            nxt = None
            for ln2 in r.splitlines():
                m2 = re.match(r"\s+([0-9a-f]+):\t", ln2)
                if m2 and int(m2.group(1), 16) > a:
                    nxt = int(m2.group(1), 16); break
            return m.group(2).strip(), (nxt - a if nxt else 1)
    return None, 0


# ----------------------------------------------------------------- operandos
R32 = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"]
R16 = {"ax": "eax", "cx": "ecx", "dx": "edx", "bx": "ebx", "sp": "esp", "bp": "ebp", "si": "esi", "di": "edi"}
R8 = {"al": ("eax", "l"), "cl": ("ecx", "l"), "dl": ("edx", "l"), "bl": ("ebx", "l"),
      "ah": ("eax", "h"), "ch": ("ecx", "h"), "dh": ("edx", "h"), "bh": ("ebx", "h")}
SZ = {"BYTE": 8, "WORD": 16, "DWORD": 32, "QWORD": 64, "TBYTE": 80}
CT = {8: "uint8_t", 16: "uint16_t", 32: "uint32_t"}
MACC = {8: "M8", 16: "M16", 32: "M32", 64: "M64", 80: "M80"}


class Op:
    def __init__(self, kind, size=None, val=None, c=None):
        self.kind, self.size, self.val, self.c = kind, size, val, c


def mem_expr(inner, seg):
    inner = re.sub(r"\beiz\*\d", "0", inner)
    e = re.sub(r"\b(e[a-d]x|e[sd]i|e[sb]p)\b", lambda m: m.group(1) + ".u32", inner)
    e = e.replace("*", "*")
    e = "(uint32_t)(%s)" % e
    if seg == "fs":
        e = "(uint32_t)(FSBASE+%s)" % e
    return e


def parse_op(s, defsize=None):
    s = s.strip()
    m = re.fullmatch(r"st\((\d)\)", s)
    if m:
        return Op("st", val=int(m.group(1)))
    if s == "st":
        return Op("st", val=0)
    SEGSEL = {"es": 0x23, "cs": 0x1b, "ss": 0x23, "ds": 0x23, "fs": 0x3b, "gs": 0x00}
    if s in SEGSEL:
        return Op("seg", 16, s, "((uint16_t)0x%x)" % SEGSEL[s])
    if s in R32:
        return Op("reg", 32, s, "%s.u32" % s)
    if s in R16:
        return Op("reg", 16, s, "%s.u16" % R16[s])
    if s in R8:
        r, h = R8[s]
        return Op("reg", 8, s, "%s.%s" % (r, h))
    if re.fullmatch(r"-?0x[0-9a-f]+", s):
        v = int(s, 16)
        return Op("imm", None, v & 0xffffffff, "0x%xu" % (v & 0xffffffff))
    if re.fullmatch(r"-?\d+", s):
        v = int(s)
        return Op("imm", None, v & 0xffffffff, "0x%xu" % (v & 0xffffffff))
    m = re.fullmatch(r"(?:(BYTE|WORD|DWORD|QWORD|TBYTE|XMMWORD|FWORD|OWORD) PTR )?(?:(cs|ds|es|fs|gs|ss):)?(?:\[(.*)\]|(0x[0-9a-f]+))", s)
    if m:
        sz = SZ.get(m.group(1), defsize)
        seg = m.group(2)
        if m.group(3) is not None:
            ex = mem_expr(m.group(3), seg)
        else:
            ex = mem_expr(m.group(4), seg)
        return Op("mem", sz, None, ex)
    return Op("unk", val=s)


def rval(o, size):
    if o.kind == "reg" or o.kind == "seg":
        return o.c
    if o.kind == "imm":
        return "((%s)%s)" % (CT[size], o.c)
    if o.kind == "mem":
        return "%s(%s)" % (MACC[size or o.size], o.c)
    raise ValueError(o.kind)


def lval(o, size):
    if o.kind == "seg":
        return "SEGSINK"
    if o.kind == "reg":
        return o.c
    if o.kind == "mem":
        return "%s(%s)" % (MACC[size or o.size], o.c)
    raise ValueError("lval " + o.kind)


def osize(ops):
    for o in ops:
        if o.kind in ("reg", "mem") and o.size:
            return o.size
    return 32


def sext(v, bits):
    v &= (1 << bits) - 1
    return v - (1 << bits) if v >> (bits - 1) else v


COND = {"e": "ZF", "z": "ZF", "ne": "!ZF", "nz": "!ZF", "b": "CF", "c": "CF", "nae": "CF", "ae": "!CF", "nb": "!CF",
        "nc": "!CF", "be": "(CF|ZF)", "na": "(CF|ZF)", "a": "!(CF|ZF)", "nbe": "!(CF|ZF)", "s": "SF", "ns": "!SF",
        "l": "(SF!=OF)", "nge": "(SF!=OF)", "ge": "(SF==OF)", "nl": "(SF==OF)", "le": "(ZF|(SF!=OF))",
        "ng": "(ZF|(SF!=OF))", "g": "(!ZF&&(SF==OF))", "nle": "(!ZF&&(SF==OF))", "o": "OF", "no": "!OF",
        "p": "PF", "pe": "PF", "np": "!PF", "po": "!PF"}

ALU = {"add": "add", "adc": "adc", "sub": "sub", "sbb": "sbb", "and": "and_", "or": "or_", "xor": "xor_"}
SHIFT = {"shl": "shl", "sal": "shl", "shr": "shr", "sar": "sar", "rol": "rol", "ror": "ror", "rcl": "rcl", "rcr": "rcr"}
FSZ = {"DWORD": "f32", "QWORD": "f64", "TBYTE": "f80"}

unsupported = collections.Counter()
unsupported_ex = {}


class Lifter:
    def __init__(self, roots):
        self.roots = roots

    # devolve (lista de linhas C, tipo_fluxo, alvos)
    # tipo_fluxo: 'next' | 'ret' | 'jmp' | 'jcc' | 'halt' | 'jtab'
    def lift(self, a, text, size):
        try:
            return self.lift_inner(a, text, size)
        except Exception as ex:
            key = "ERR:" + text.split()[0] if text else "ERR"
            unsupported[key] += 1
            unsupported_ex.setdefault(key, "%x: %s  [%s]" % (a, text, ex))
            return ["UNIMPL(0x%x);" % a], "halt", []

    def lift_inner(self, a, text, size):
        nxt = a + size
        t = re.sub(r"\s+", " ", text.strip())
        # prefixos
        pref = ""
        while True:
            m = re.match(r"(rep|repz|repnz|repe|repne|lock|data16|addr16|cs|ds|es|fs|gs|ss|bnd|notrack) (.*)", t)
            if m and m.group(1) in ("rep", "repz", "repnz", "repe", "repne", "lock", "data16", "bnd", "notrack", "cs", "ds", "es", "ss"):
                pref = m.group(1) if m.group(1) in ("rep", "repz", "repnz", "repe", "repne") else pref
                t = m.group(2)
            else:
                break
        parts = t.split(" ", 1)
        mn = parts[0]
        args = parts[1] if len(parts) > 1 else ""
        ops = [parse_op(x) for x in re.split(r",(?![^\[]*\])", args)] if args and mn not in ("movs", "cmps", "scas", "lods", "stos", "ins", "outs") else []
        L = []

        def U(why=None):
            unsupported[mn] += 1
            unsupported_ex.setdefault(mn, "%x: %s" % (a, text))
            return ["UNIMPL(0x%x);" % a], "halt", []

        # ---- strings
        if mn in ("movs", "cmps", "scas", "lods", "stos"):
            sz = 8 if " BYTE" in " " + args else 16 if " WORD" in " " + args and "DWORD" not in args else 32
            if "BYTE PTR" in args: sz = 8
            elif "DWORD PTR" in args: sz = 32
            elif "WORD PTR" in args: sz = 16
            elif args.startswith(("al,", "al")): sz = 8
            elif args.startswith("ax"): sz = 16
            kind = {"movs": "MOVS", "cmps": "CMPS", "scas": "SCAS", "lods": "LODS", "stos": "STOS"}[mn]
            rp = {"": "0", "rep": "1", "repz": "1", "repe": "1", "repnz": "2", "repne": "2"}[pref]
            return ["%s(%d,%s);" % (kind, sz, rp)], "next", []
        if mn.startswith("movs") and mn[4:] in ("b", "w", "d") or mn in ("movsb", "movsw", "movsd") and not args.count(","):
            pass
        # ---- movimento
        if mn == "mov":
            sz = osize(ops)
            return ["%s = %s;" % (lval(ops[0], sz), rval(ops[1], sz))], "next", []
        if mn == "movzx":
            ssz = ops[1].size or 8
            return ["%s = (%s)%s;" % (lval(ops[0], ops[0].size), CT[ops[0].size], rval(ops[1], ssz))], "next", []
        if mn == "movsx" or mn == "movsxd":
            ssz = ops[1].size or 8
            st = {8: "int8_t", 16: "int16_t", 32: "int32_t"}[ssz]
            return ["%s = (%s)(int32_t)(%s)%s;" % (lval(ops[0], ops[0].size), CT[ops[0].size], st, rval(ops[1], ssz))], "next", []
        if mn == "lea":
            if ops[1].kind != "mem":
                return U()
            return ["%s = (%s)%s;" % (lval(ops[0], ops[0].size), CT[ops[0].size], ops[1].c)], "next", []
        if mn == "xchg":
            sz = osize(ops)
            return ["{ %s t=%s; %s=%s; %s=t; }" % (CT[sz], rval(ops[0], sz), lval(ops[0], sz), rval(ops[1], sz), lval(ops[1], sz))], "next", []
        if mn == "push":
            sz = 32
            if ops[0].kind == "imm":
                return ["PUSH32(%s);" % ops[0].c], "next", []
            return ["PUSH32(%s);" % rval(ops[0], 32)], "next", []
        if mn == "pop":
            return ["%s = POP32();" % lval(ops[0], 32)], "next", []
        if mn == "pusha" or mn == "pushad":
            return ["PUSHA();"], "next", []
        if mn == "popa" or mn == "popad":
            return ["POPA();"], "next", []
        if mn in ("pushf", "pushfd"):
            return ["PUSH32(GETFLAGS());"], "next", []
        if mn in ("popf", "popfd"):
            return ["SETFLAGS(POP32());"], "next", []
        if mn == "leave":
            return ["esp.u32 = ebp.u32; ebp.u32 = POP32();"], "next", []
        if mn == "enter":
            return ["ENTER(%s,%s);" % (ops[0].c, ops[1].c)], "next", []
        if mn in ("aam", "aad"):
            imm = ops[0].c if ops else "10"
            if mn == "aam":
                return ["{ uint8_t _b = (uint8_t)(%s); uint8_t _al = eax.l; eax.h = _b ? _al / _b : 0; eax.l = _b ? _al %% _b : _al; ZF = (eax.l == 0); SF = (eax.l >> 7) & 1; PF = !__builtin_parity(eax.l); CF = OF = AF = 0; }" % imm], "next", []
            return ["{ eax.l = (uint8_t)(eax.l + eax.h * (uint8_t)(%s)); eax.h = 0; ZF = (eax.l == 0); SF = (eax.l >> 7) & 1; PF = !__builtin_parity(eax.l); CF = OF = AF = 0; }" % imm], "next", []
        if mn == "cdq":
            return ["edx.u32 = ((int32_t)eax.u32) < 0 ? 0xffffffffu : 0;"], "next", []
        if mn in ("cwde",):
            return ["eax.u32 = (uint32_t)(int32_t)(int16_t)eax.u16;"], "next", []
        if mn in ("cwd",):
            return ["edx.u16 = ((int16_t)eax.u16) < 0 ? 0xffff : 0;"], "next", []
        if mn == "cbw":
            return ["eax.u16 = (uint16_t)(int16_t)(int8_t)eax.l;"], "next", []
        if mn == "cld":
            return ["DF = 0;"], "next", []
        if mn == "std":
            return ["DF = 1;"], "next", []
        if mn == "clc":
            return ["CF = 0;"], "next", []
        if mn == "stc":
            return ["CF = 1;"], "next", []
        if mn == "cmc":
            return ["CF = !CF;"], "next", []
        if mn == "sahf":
            return ["SAHF();"], "next", []
        if mn == "lahf":
            return ["LAHF();"], "next", []
        if mn == "nop" or mn == "xchg" and False:
            return [";"], "next", []
        if mn in ("wait", "fwait", "fnop"):
            return [";"], "next", []
        if mn == "bswap":
            return ["%s = __builtin_bswap32(%s);" % (ops[0].c, ops[0].c)], "next", []
        if mn == "xlat":
            return ["eax.l = M8((uint32_t)(ebx.u32 + eax.l));"], "next", []
        # ---- ALU
        if mn in ALU:
            sz = osize(ops)
            fn = "%s%d" % (ALU[mn], sz)
            return ["%s = %s(%s,%s);" % (lval(ops[0], sz), fn, rval(ops[0], sz), rval(ops[1], sz))], "next", []
        if mn == "cmp":
            sz = osize(ops)
            return ["(void)sub%d(%s,%s);" % (sz, rval(ops[0], sz), rval(ops[1], sz))], "next", []
        if mn == "test":
            sz = osize(ops)
            return ["(void)and_%d(%s,%s);" % (sz, rval(ops[0], sz), rval(ops[1], sz))], "next", []
        if mn in ("inc", "dec"):
            sz = osize(ops)
            return ["%s = %s%d(%s);" % (lval(ops[0], sz), mn, sz, rval(ops[0], sz))], "next", []
        if mn == "neg":
            sz = osize(ops)
            return ["%s = neg%d(%s);" % (lval(ops[0], sz), sz, rval(ops[0], sz))], "next", []
        if mn == "not":
            sz = osize(ops)
            return ["%s = ~%s;" % (lval(ops[0], sz), rval(ops[0], sz))], "next", []
        if mn in SHIFT:
            sz = osize(ops)
            cnt = "1" if len(ops) == 1 else ("ecx.l" if ops[1].kind == "reg" else ops[1].c)
            return ["%s = %s%d(%s,%s);" % (lval(ops[0], sz), SHIFT[mn], sz, rval(ops[0], sz), cnt)], "next", []
        if mn in ("shld", "shrd"):
            sz = osize(ops)
            cnt = "ecx.l" if ops[2].kind == "reg" else ops[2].c
            return ["%s = %s%d(%s,%s,%s);" % (lval(ops[0], sz), mn, sz, rval(ops[0], sz), rval(ops[1], sz), cnt)], "next", []
        if mn == "mul":
            sz = osize(ops)
            return ["MUL%d(%s);" % (sz, rval(ops[0], sz))], "next", []
        if mn == "imul":
            if len(ops) == 1:
                sz = osize(ops)
                return ["IMUL1_%d(%s);" % (sz, rval(ops[0], sz))], "next", []
            sz = ops[0].size
            if len(ops) == 2:
                return ["%s = imul%d(%s,%s);" % (lval(ops[0], sz), sz, rval(ops[0], sz), rval(ops[1], sz))], "next", []
            imm = sext(ops[2].val, 32) if ops[2].kind == "imm" else 0
            return ["%s = imul%d(%s,(%s)%d);" % (lval(ops[0], sz), sz, rval(ops[1], sz), CT[sz], imm)], "next", []
        if mn in ("div", "idiv"):
            sz = osize(ops)
            return ["%s%d(%s);" % (mn.upper(), sz, rval(ops[0], sz))], "next", []
        if mn in ("bt", "bts", "btr", "btc"):
            sz = osize(ops)
            if ops[0].kind == "mem" and ops[1].kind == "reg":
                return U()
            bit = rval(ops[1], sz)
            L = ["CF = (%s >> (%s & %d)) & 1;" % (rval(ops[0], sz), bit, sz - 1)]
            if mn == "bts": L.append("%s |= (%s)1 << (%s & %d);" % (lval(ops[0], sz), CT[sz], bit, sz - 1))
            if mn == "btr": L.append("%s &= ~((%s)1 << (%s & %d));" % (lval(ops[0], sz), CT[sz], bit, sz - 1))
            if mn == "btc": L.append("%s ^= (%s)1 << (%s & %d);" % (lval(ops[0], sz), CT[sz], bit, sz - 1))
            return L, "next", []
        if mn in ("bsf", "bsr"):
            sz = osize(ops)
            return ["{ %s s=%s; ZF=(s==0); if(s) %s = %s%d(s); }" % (CT[sz], rval(ops[1], sz), lval(ops[0], sz), mn, sz)], "next", []
        if mn.startswith("set") and mn[3:] in COND:
            return ["%s = (%s) ? 1 : 0;" % (lval(ops[0], 8), COND[mn[3:]])], "next", []
        if mn.startswith("cmov") and mn[4:] in COND:
            sz = osize(ops)
            return ["if (%s) %s = %s;" % (COND[mn[4:]], lval(ops[0], sz), rval(ops[1], sz))], "next", []
        if mn == "cpuid":
            return ["CPUID();"], "next", []
        if mn == "rdtsc":
            return ["RDTSC();"], "next", []
        # ---- fluxo
        if mn == "ret" or mn == "retn":
            n = ops[0].val if ops else 0
            return ["RT_CHK(_esp0, 0x%xu); RET(%d); return;" % (a, n)], "ret", []
        if mn == "call":
            if ops[0].kind == "imm":
                tgt = ops[0].val
                if not (TEXT_LO <= tgt < TEXT_HI):
                    return ["TRAP(0x%x);" % a], "halt", []
                w = rd32(tgt)
                if w is not None and (w & 0xff00) == 0xc300 and 0x58 <= (w & 0xff) <= 0x5f and (w & 0xff) != 0x5c:
                    # "call X" onde X = "pop reg; ret" (dados embutidos depois do call): reg = endereco dos dados e a
                    # funcao ATUAL retorna ao seu chamador (o ret de X consome o retorno da funcao atual)
                    r = {0x58: "eax", 0x59: "ecx", 0x5a: "edx", 0x5b: "ebx", 0x5d: "ebp", 0x5e: "esi", 0x5f: "edi"}[w & 0xff]
                    return ["%s.u32 = 0x%xu; RT_CHK(_esp0, 0x%xu); RET(0); return;" % (r, a + 5, a)], "ret", []
                return ["PUSH32(0x%xu); f_%x();" % (nxt if size_ok_call(text, a, nxt) else a + 5, tgt)], "next", [("call", tgt)]
            op = ops[0]
            if op.kind == "reg" or op.kind == "mem":
                return ["{ uint32_t t=%s; PUSH32(0x%xu); CALL_IND(t); }" % (rval(op, 32), nxt)], "next", []
            return U()
        if mn == "jmp":
            if ops[0].kind == "imm":
                return [], "jmp", [("jmp", ops[0].val)]
            op = ops[0]
            m = re.fullmatch(r"\[?(.*)\]?", op.c or "")
            return [], "jind", [("jind", op, a)]
        if mn.startswith("j") and mn[1:] in COND:
            return [], "jcc", [("jcc", ops[0].val, COND[mn[1:]])]
        if mn in ("jecxz", "jcxz"):
            return [], "jcc", [("jcc", ops[0].val, "ecx.u32==0")]
        if mn in ("loop", "loope", "loopne", "loopz", "loopnz"):
            cond = {"loop": "", "loope": "&&ZF", "loopz": "&&ZF", "loopne": "&&!ZF", "loopnz": "&&!ZF"}[mn]
            return ["ecx.u32--;"], "jcc", [("jcc", ops[0].val, "ecx.u32!=0" + cond)]
        if mn in ("int", "int3", "hlt", "cli", "sti", "in", "out", "ud2", "into", "bound", "insb", "insd", "outsb", "outsd", "iret", "sysenter", "syscall", "lds", "les", "arpl", "lgdt", "invd", "wbinvd"):
            unsupported[mn] += 1
            unsupported_ex.setdefault(mn, "%x: %s" % (a, text))
            return ["TRAP(0x%x);" % a], "halt", []
        # ---- x87
        if mn.startswith("f") or mn in ("fwait",):
            r = self.lift_fpu(a, mn, ops, args)
            if r is not None:
                return r, "next", []
        # ---- MMX/SSE basicos: nao suportado ainda
        return U()

    def lift_fpu(self, a, mn, ops, args):
        def ST(o): return "ST(%d)" % o.val
        def mload(o):
            if o.kind != "mem": return None
            t = re.match(r"(BYTE|WORD|DWORD|QWORD|TBYTE)", args)
            sz = SZ[re.match(r"(BYTE|WORD|DWORD|QWORD|TBYTE) PTR", args).group(1)]
            return {32: "ld_f32(%s)", 64: "ld_f64(%s)", 80: "ld_f80(%s)"}[sz] % o.c
        def sizeof(o):
            return o.size
        o = ops
        n = len(o)
        simple = {"fchs": "ST(0) = -ST(0);", "fabs": "ST(0) = fabs(ST(0));", "fsqrt": "ST(0) = sqrt(ST(0));",
                  "fld1": "FPUSH(1.0);", "fldz": "FPUSH(0.0);", "fldpi": "FPUSH(3.14159265358979323846);",
                  "fldl2e": "FPUSH(1.44269504088896340736);", "fldl2t": "FPUSH(3.32192809488736234787);",
                  "fldlg2": "FPUSH(0.301029995663981195214);", "fldln2": "FPUSH(0.693147180559945309417);",
                  "fsin": "ST(0) = sin(ST(0)); C2=0;", "fcos": "ST(0) = cos(ST(0)); C2=0;",
                  "fsincos": "{ double v=ST(0); ST(0)=sin(v); FPUSH(cos(v)); C2=0; }",
                  "fptan": "ST(0) = tan(ST(0)); FPUSH(1.0); C2=0;",
                  "fpatan": "ST(1) = atan2(ST(1), ST(0)); FPOP();",
                  "frndint": "ST(0) = RINT(ST(0));", "f2xm1": "ST(0) = pow(2.0, ST(0)) - 1.0;",
                  "fyl2x": "ST(1) = ST(1) * log2(ST(0)); FPOP();",
                  "fscale": "ST(0) = ldexp(ST(0), (int)trunc(ST(1)));",
                  "fprem": "FPREM();", "fprem1": "FPREM1();", "ftst": "FCOM(ST(0), 0.0);",
                  "finit": "FINIT();", "fninit": "FINIT();", "fnclex": ";", "fclex": ";",
                  "fcompp": "FCOM(ST(0), ST(1)); FPOP(); FPOP();"}
        if mn in simple and n == 0:
            return [simple[mn]]
        if mn == "fld":
            if o[0].kind == "st": return ["FPUSH(%s);" % ST(o[0])]
            return ["FPUSH(%s);" % mload(o[0])]
        if mn in ("fst", "fstp"):
            pop = "FPOP();" if mn == "fstp" else ""
            if o[0].kind == "st": return ["%s = ST(0); %s" % (ST(o[0]), pop)]
            sz = SZ[re.match(r"(\w+) PTR", args).group(1)]
            st = {32: "st_f32(%s,ST(0));", 64: "st_f64(%s,ST(0));", 80: "st_f80(%s,ST(0));"}[sz] % o[0].c
            return [st + " " + pop]
        if mn in ("fild",):
            sz = SZ[re.match(r"(\w+) PTR", args).group(1)]
            t = {16: "int16_t", 32: "int32_t", 64: "int64_t"}[sz]
            return ["FPUSH((double)*(%s*)(uintptr_t)%s);" % (t, o[0].c)]
        if mn in ("fist", "fistp", "fisttp"):
            sz = SZ[re.match(r"(\w+) PTR", args).group(1)]
            t = {16: "int16_t", 32: "int32_t", 64: "int64_t"}[sz]
            conv = "(%s)trunc(ST(0))" if mn == "fisttp" else "(%s)RINT(ST(0))"
            pop = "FPOP();" if mn != "fist" else ""
            return ["*(%s*)(uintptr_t)%s = %s; %s" % (t, o[0].c, conv % t, pop)]
        arith = {"fadd": "+", "fsub": "-", "fmul": "*", "fdiv": "/"}
        base = mn.rstrip("p") if mn.endswith("p") and mn not in ("fxchp",) else mn
        pops = mn.endswith("p") and base != mn
        rev = False
        b = base
        if b in ("fsubr", "fdivr"):
            rev = True; b = b[:-1]
        if b in arith and base[0] == "f":
            op = arith[b]
            def comb(dst, src):
                if op == "/":
                    return ("%s = FDIV(%s, %s);" % (dst, src, dst)) if rev else ("%s = FDIV(%s, %s);" % (dst, dst, src))
                return ("%s = %s %s %s;" % (dst, src, op, dst)) if rev else ("%s = %s %s %s;" % (dst, dst, op, src))
            if n == 2 and o[0].kind == "st" and o[1].kind == "st":
                s = comb(ST(o[0]), ST(o[1]))
                return [s + (" FPOP();" if pops else "")]
            if n == 1 and o[0].kind == "mem":
                return [comb("ST(0)", mload(o[0]))]
            if n == 1 and o[0].kind == "st":
                return [comb("ST(0)", ST(o[0])) + (" FPOP();" if pops else "")]
            if n == 0 and pops:  # faddp sem operandos = st(1)
                return [comb("ST(1)", "ST(0)") + " FPOP();"]
        if mn in ("fiadd", "fisub", "fisubr", "fimul", "fidiv", "fidivr"):
            sz = SZ[re.match(r"(\w+) PTR", args).group(1)]
            t = {16: "int16_t", 32: "int32_t"}[sz]
            bb = mn[2:]
            rv = bb.endswith("r")
            if rv: bb = bb[:-1]
            opc = {"add": "+", "sub": "-", "mul": "*", "div": "/"}[bb]
            src = "(double)*(%s*)(uintptr_t)%s" % (t, o[0].c)
            if opc == "/":
                return ["ST(0) = %s;" % (("FDIV(%s, ST(0))" % src) if rv else ("FDIV(ST(0), %s)" % src))]
            return ["ST(0) = %s;" % (("%s %s ST(0)" % (src, opc)) if rv else ("ST(0) %s %s" % (opc, src)))]
        if mn == "fxch":
            return ["FXCH(%d);" % (o[0].val if n else 1)]
        if mn in ("fcom", "fcomp", "fucom", "fucomp"):
            src = ST(o[0]) if n and o[0].kind == "st" else (mload(o[0]) if n else "ST(1)")
            return ["FCOM(ST(0), %s);%s" % (src, " FPOP();" if mn.endswith("p") else "")]
        if mn in ("fcomi", "fcomip", "fucomi", "fucomip"):
            src = ST(o[1]) if n == 2 else ST(o[0])
            return ["FCOMI(ST(0), %s);%s" % (src, " FPOP();" if mn.endswith("p") else "")]
        if mn in ("fnstsw", "fstsw"):
            if o and o[0].kind == "reg": return ["eax.u16 = FSTSW();"]
            return ["M16(%s) = FSTSW();" % o[0].c]
        if mn in ("fnstcw", "fstcw"):
            return ["M16(%s) = FCW;" % o[0].c]
        if mn == "fldcw":
            return ["FCW = M16(%s);" % o[0].c]
        if mn in ("fnsave", "fsave"):
            return ["FSAVE_(%s);" % o[0].c]
        if mn == "frstor":
            return ["FRSTOR_(%s);" % o[0].c]
        if mn in ("fnstenv", "fldenv"):
            return None
        if mn in ("ffree", "ffreep"):
            return [";"]
        if mn == "fcmovb" or mn.startswith("fcmov"):
            return None
        return None

    # ---------------------------------------------------------------- funcao
    def discover_function(self, entry):
        """Retorna dict addr->(texto,tamanho) das instrucoes alcancaveis a partir de entry."""
        seen = {}
        work = [entry]
        tails = set()
        tables = {}
        while work:
            a = work.pop()
            while True:
                if a in seen:
                    break
                if a != entry and a in self.roots:
                    tails.add(a)
                    break
                text, size = decode_at(a)
                if text is None:
                    seen[a] = ("(bad)", 1)
                    break
                seen[a] = (text, size)
                if text.startswith("(bad)"):
                    break
                lines, flow, tg = self.lift(a, text, size)
                nxt = a + size
                if flow == "next":
                    for kind, *r in tg:
                        if kind == "call":
                            self.new_roots.add(r[0])
                    a = nxt
                    continue
                if flow == "ret" or flow == "halt":
                    break
                if flow == "jmp":
                    work.append(tg[0][1]); break
                if flow == "jcc":
                    work.append(tg[0][1]); a = nxt; continue
                if flow == "jind":
                    ents = self.resolve_jtab(tg[0][1], entry, a)
                    tables[a] = ents
                    for e in ents:
                        work.append(e)
                    break
                break
        return seen, tails, tables

    def resolve_jtab(self, op, entry, at):
        """jmp DWORD PTR [reg*4+TABLE] -> lista de alvos; retorna [] se nao reconhecido"""
        m = re.search(r"\*4\+(0x[0-9a-f]+)\)?$", op.c or "") or re.search(r"\+(0x[0-9a-f]+)\+.*\*4", op.c or "")
        m = re.search(r"(?:\.u32\*4\+|\*4\+)(0x[0-9a-f]+)", op.c or "")
        if not m:
            # jmp [reg+TABELA] com o indice ja multiplicado por 4 (comum no Watcom)
            m = re.fullmatch(r"(?:\(uint32_t\))?\(?\w+\.u32\+(0x[0-9a-f]{6})\)?", (op.c or "").strip())
            if m:
                v0 = rd32(int(m.group(1), 16))
                if v0 is None or not (TEXT_LO <= v0 < TEXT_HI):
                    m = None
        if not m:
            return []
        tbl = int(m.group(1), 16)
        out = []
        lo = entry
        for i in range(0, 512):
            v = rd32(tbl + 4 * i)
            if v is None or not (TEXT_LO <= v < TEXT_HI):
                break
            if v in self.roots and v != entry:
                break
            if abs(v - entry) > 0x20000:
                break
            out.append(v)
        return out


def emit_function(L, entry, seen, tails, tables):
    addrs = sorted(seen)
    targets = set()
    lines = {}
    for a in addrs:
        text, size = seen[a]
        if text.startswith("(bad)"):
            lines[a] = (["TRAP(0x%x);" % a], "halt", [])
            continue
        lines[a] = L.lift(a, text, size)
        ls, flow, tg = lines[a]
        for t in tg:
            if t[0] in ("jmp", "jcc"):
                targets.add(t[1])
    for ents in tables.values():
        targets.update(ents)
    out = ["void f_%x(void) {" % entry, "  uint32_t _esp0 = esp.u32; (void)_esp0;", "  RT_ENTER(0x%xu);" % entry]
    if entry == 0x491558:
        out.append("  { float _x = *(float*)(uintptr_t)(esp.u32+4); if (!(_x >= -1000.0f && _x <= 1000.0f)) M32(esp.u32+4) = 0; }")
    if addrs and addrs[0] != entry:
        out.append("  goto L_%x;" % entry)
    for a in addrs:
        ls, flow, tg = lines[a]
        nxt = a + seen[a][1]
        if a in targets or a == entry:
            out.append("L_%x:;" % a)
        for l in ls:
            out.append("  " + l)
        def jump_to(t):
            if t in seen and t != entry or t == entry:
                return "goto L_%x;" % t
            if t in L.roots:
                return "{ f_%x(); return; }" % t
            return "TRAP_JMP(0x%x);" % t
        if flow == "jmp":
            t = tg[0][1]
            out.append("  " + (jump_to(t) if t in seen else ("{ f_%x(); return; }" % t if t in L.roots else "TRAP_JMP(0x%x);" % t)))
        elif flow == "jcc":
            t = tg[0][1]
            if t in seen:
                out.append("  if (%s) goto L_%x;" % (tg[0][2], t))
            elif t in L.roots:
                out.append("  if (%s) { f_%x(); return; }" % (tg[0][2], t))
            else:
                out.append("  if (%s) TRAP_JMP(0x%x);" % (tg[0][2], t))
        elif flow == "jind":
            op = tg[0][1]
            ents = tables.get(a, [])
            if ents:
                out.append("  { uint32_t tv = %s;" % rval(op, 32))
                out.append("    switch (tv) {")
                for e in sorted(set(ents)):
                    out.append("    case 0x%xu: goto L_%x;" % (e, e))
                out.append("    default: JMP_IND(tv); return; } }")
            else:
                if op.kind == "reg" or op.kind == "mem":
                    out.append("  { uint32_t tv = %s; JMP_IND(tv); return; }" % rval(op, 32))
        elif flow == "next":
            if nxt not in seen:
                if nxt in L.roots:
                    out.append("  { f_%x(); return; }" % nxt)
                else:
                    out.append("  TRAP_JMP(0x%x);" % nxt)
            else:
                # proxima instrucao e contigua: so precisa de goto se a ordem de emissao quebrar (nunca: ordenado)
                if nxt != addrs[addrs.index(a) + 1] if addrs.index(a) + 1 < len(addrs) else True:
                    out.append("  goto L_%x;" % nxt)
                    targets.add(nxt)
    out.append("}")
    return "\n".join(out), targets


def main():
    roots = set([ENTRY])
    roots |= reloc_targets
    # chamadas diretas em toda a varredura linear
    for a, t in INS.items():
        m = re.match(r"call\s+(0x[0-9a-f]+)$", t)
        if m:
            v = int(m.group(1), 16)
            if TEXT_LO <= v < TEXT_HI:
                roots.add(v)
    # alvos de jump tables (cases de switch) nao sao funcoes
    jt_targets = set()
    for a, t in INS.items():
        m = re.search(r"\bjmp\s+DWORD PTR (?:cs:)?\[\w+\*4\+(0x[0-9a-f]+)\]", t)
        if not m:
            continue
        tbl = int(m.group(1), 16)
        for i in range(256):
            v = rd32(tbl + 4 * i)
            if v is None or not (TEXT_LO <= v < TEXT_HI) or abs(v - a) > 0x8000:
                break
            jt_targets.add(v)
    direct_calls = set()
    for a, t in INS.items():
        m = re.match(r"call\s+(0x[0-9a-f]+)$", t)
        if m:
            direct_calls.add(int(m.group(1), 16))
    roots -= (jt_targets - direct_calls - {ENTRY})
    print("jump-table targets removidos das raizes:", len(jt_targets - direct_calls))
    # filtra raizes que nao caem em inicio de instrucao valido
    roots = {r for r in roots if TEXT_LO <= r < TEXT_HI}
    L = Lifter(roots)
    done = {}
    pending = sorted(roots)
    all_roots = set(roots)
    body = []
    n = 0
    L.new_roots = set()
    while pending:
        e = pending.pop()
        if e in done:
            continue
        L.new_roots = set()
        seen, tails, tables = L.discover_function(e)
        # raizes novas descobertas durante a travessia
        fresh = [r for r in L.new_roots if r not in all_roots and TEXT_LO <= r < TEXT_HI]
        for r in fresh:
            all_roots.add(r); L.roots.add(r); pending.append(r)
        txt, _ = emit_function(L, e, seen, tails, tables)
        done[e] = txt
        n += 1
    # segunda passagem: se novas raizes surgiram, funcoes ja emitidas podem ter incorporado seu codigo; ok (duplicacao).
    funcs = sorted(done)
    # escrita em arquivos
    CH = 400
    hdr = '#include "recomp.h"\n'
    decls = "\n".join("void f_%x(void);" % f for f in funcs)
    open(os.path.join(OUT, "gen_decls.h"), "w").write(decls + "\n")
    nfiles = 0
    for i in range(0, len(funcs), CH):
        nfiles += 1
        with open(os.path.join(OUT, "gen_funcs_%02d.c" % nfiles), "w") as f:
            f.write(hdr + '#include "gen_decls.h"\n')
            for fa in funcs[i:i + CH]:
                f.write(done[fa] + "\n\n")
    with open(os.path.join(OUT, "gen_table.c"), "w") as f:
        f.write('#include "recomp.h"\n#include "gen_decls.h"\n')
        f.write("const FuncEntry g_funcs[] = {\n")
        for fa in funcs:
            f.write("  {0x%xu, f_%x},\n" % (fa, fa))
        f.write("};\nconst int g_nfuncs = %d;\n" % len(funcs))
        f.write("const uint32_t g_entry = 0x%xu;\n" % ENTRY)
    with open(os.path.join(OUT, "gen_imports.c"), "w") as f:
        f.write('#include "recomp.h"\n')
        f.write("const ImportEntry g_imports[] = {\n")
        for slot in sorted(IMPORTS):
            d, nm = IMPORTS[slot]
            f.write('  {0x%xu, "%s", "%s"},\n' % (slot, d, nm))
        f.write("};\nconst int g_nimports = %d;\n" % len(IMPORTS))
    # relatorio
    with open(os.path.join(OUT, "report.txt"), "w") as f:
        f.write("funcoes geradas: %d\n" % len(funcs))
        f.write("imports: %d\n" % len(IMPORTS))
        tot = sum(unsupported.values())
        f.write("instrucoes nao suportadas (ocorrencias): %d\n" % tot)
        for k, v in unsupported.most_common():
            f.write("  %-10s %6d   ex: %s\n" % (k, v, unsupported_ex[k]))
    print(open(os.path.join(OUT, "report.txt")).read())


main()
