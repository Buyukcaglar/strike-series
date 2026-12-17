# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare the 386 core with Unicorn: random instructions, random registers and memory.

    python tests/x86_unicorn.py LIBRARY [COUNT]
"""
import ctypes
import random
import struct
import sys

import capstone
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UcError
from unicorn import x86_const as u

lib = ctypes.CDLL(sys.argv[1])
lib.t_mem.restype = ctypes.POINTER(ctypes.c_uint8)
SIZE = 68 << 14
mem = ctypes.cast(lib.t_mem(), ctypes.POINTER(ctypes.c_uint8 * SIZE)).contents
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
uc = Uc(UC_ARCH_X86, UC_MODE_16)
uc.mem_map(0, 0x200000)
REGS = [u.UC_X86_REG_EAX, u.UC_X86_REG_ECX, u.UC_X86_REG_EDX, u.UC_X86_REG_EBX, u.UC_X86_REG_ESP, u.UC_X86_REG_EBP,
        u.UC_X86_REG_ESI, u.UC_X86_REG_EDI, u.UC_X86_REG_ES, u.UC_X86_REG_CS, u.UC_X86_REG_SS, u.UC_X86_REG_DS,
        u.UC_X86_REG_FS, u.UC_X86_REG_GS, u.UC_X86_REG_IP, u.UC_X86_REG_EFLAGS]
SKIP = {'hlt', 'in', 'out', 'insb', 'insw', 'insd', 'outsb', 'outsw', 'outsd', 'int', 'int1', 'int3', 'into', 'iret',
        'iretd', 'bound', 'arpl', 'lcall', 'ljmp', 'enter', 'popf', 'popfd', 'pushf', 'pushfd', 'lmsw', 'smsw', 'salc',
        'wait', 'sysenter', 'les', 'lds'}
OK = set('''aaa aad aam aas adc add and bsf bsr bt btc btr bts call cbw cdq clc cld cli cmc cmp cmpsb cmpsd cmpsw cwd cwde
 daa das dec div idiv imul inc jmp lahf lea leave les lds lfs lgs lodsb lodsd lodsw loop loope loopne mov movsb movsd movsw
 movsx movzx mul neg nop not or pop popal popaw push pushal pushaw rcl rcr ret retf rol ror sahf sar sbb scasb scasd scasw
 shl shld shr shrd stc std sti stosb stosd stosw sub test xchg xlatb xor jcxz jecxz'''.split())
CF, PF, AF, ZF, SF, OF = 1, 4, 16, 64, 128, 2048
UNDEF = {'mul': AF | ZF | SF | PF, 'imul': AF | ZF | SF | PF, 'div': 0x8d5, 'idiv': 0x8d5, 'aam': CF | OF | AF,
         'aad': CF | OF | AF, 'daa': OF, 'das': OF, 'aaa': OF | SF | ZF | PF, 'aas': OF | SF | ZF | PF,
         'bsf': 0x895, 'bsr': 0x895, 'bt': OF | SF | AF | PF, 'bts': OF | SF | AF | PF, 'btr': OF | SF | AF | PF,
         'btc': OF | SF | AF | PF, 'shld': AF | OF, 'shrd': AF | OF, 'rcl': OF, 'rcr': OF, 'rol': OF, 'ror': OF,
         'shl': AF | OF, 'shr': AF | OF, 'sar': AF | OF, 'and': AF, 'or': AF, 'xor': AF, 'test': AF}
rnd = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
noise = rnd.randbytes(SIZE)
done, wrong, kinds, skipped = 0, 0, {}, 0
todo = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
while done < todo:
    if done % 2000 == 0:
        noise = rnd.randbytes(SIZE)
    pre = b''.join(rnd.choice([b'', b'', b'', b'\x66', b'\x67', b'\x64', b'\x2e']) for _ in range(2))
    code = pre + rnd.choice([b'', b'', b'', b'\x0f', b'\xf3']) + rnd.randbytes(12)
    i = next(md.disasm(code, 0x100), None)
    if i is None:
        continue
    m = i.mnemonic.split()[-1]
    if m in SKIP or not (m in OK or m.startswith('set') or (m[0] == 'j' and m not in OK)) or 'cr' in i.op_str or 'dr' in i.op_str:
        continue
    if i.mnemonic.startswith(('lock', 'repne')) or (i.mnemonic.startswith('rep') and m[:3] not in ('mov', 'sto', 'lod', 'cmp', 'sca')):
        continue
    if code[:1] in b'\xf3' and not i.mnemonic.startswith('rep'):
        continue
    r = [rnd.choice([rnd.getrandbits(32), rnd.getrandbits(16), rnd.getrandbits(5)]) for _ in range(8)]
    if 0x67 in i.bytes[:4]:
        r = [v & 0x1fff for v in r]
    if 'rep' in i.mnemonic:
        r[1] = rnd.randrange(40)
    r[4] = (r[4] & 0x7ffe) + 0x100
    r += [0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000, 0x100, 2 | rnd.getrandbits(12) & 0x8d5]
    a = (ctypes.c_uint32 * 16)(*r)
    ctypes.memmove(mem, noise, SIZE)
    base = 0x20100
    ctypes.memmove(ctypes.addressof(mem) + base, code, len(code))
    uc.mem_write(0, bytes(noise))
    uc.mem_write(base, code)
    uc.ctl_flush_tb()
    for k, v in zip(REGS, r):
        uc.reg_write(k, v)
    try:

        n = r[1] + 2 if i.mnemonic.startswith('rep') else 1
        uc.emu_start(base, base + i.size if i.mnemonic.startswith('rep') else 0, count=n)
    except UcError:
        skipped += 1
        continue
    if lib.t_run(a, 1):
        skipped += 1
        kinds['bad ' + m] = kinds.get('bad ' + m, 0) + 1
        continue
    b = [uc.reg_read(k) for k in REGS]
    mask = 0x8d5 & ~UNDEF.get(m, 0)
    ok = list(a[:15]) == b[:15] and not ((a[15] ^ b[15]) & mask) and bytes(uc.mem_read(0, SIZE)) == bytes(mem)
    done += 1
    if not ok:
        wrong += 1
        kinds[m] = kinds.get(m, 0) + 1
        if kinds[m] <= 2:
            print('%-24s %s %s' % (i.bytes.hex(), i.mnemonic, i.op_str))
            for n, (x, y, z) in enumerate(zip(r, a, b)):
                if y != z and (n < 15 or (y ^ z) & mask):
                    print('   %s: was %x, here %x, Unicorn %x' % (('ax cx dx bx sp bp si di es cs ss ds fs gs ip fl'.split())[n], x, y, z))
print('%d compared, %d different, %d skipped' % (done, wrong, skipped), kinds)
