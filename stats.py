import os, struct, sys, collections
root = sys.argv[1]; st = collections.Counter(); size = 0; ex = {}
need = {}; x18 = collections.Counter(); svc = collections.Counter()
for d, _, fs in os.walk(root):
    for f in fs:
        p = os.path.join(d, f)
        if os.path.islink(p): continue
        try: b = open(p, 'rb').read()
        except Exception: continue
        if b[:4] != b'\x7fELF': continue
        cls, mach = b[4], struct.unpack_from('<H', b, 18)[0]
        st[f'class{cls} machine{mach}'] += 1
        if cls != 2 or mach != 183: continue
        size += len(b)
        phoff, = struct.unpack_from('<Q', b, 32); n = struct.unpack_from('<H', b, 56)[0]
        loads = []
        for i in range(n):
            t, fl, off, va, _, fz, mz, al = struct.unpack_from('<IIQQQQQQ', b, phoff + 56*i)
            if t == 1: loads.append((va, mz, fl, al, off, fz))
        st[f'align {max(l[3] for l in loads):#x}'] += 1
        mixed = False
        for a, c in zip(loads, loads[1:]):
            if (a[0] + a[1] - 1) >> 14 == c[0] >> 14 and a[2] != c[2]: mixed = True
        st['shares 16K pages' if mixed else 'clean 16K pages'] += 1
        ex.setdefault(mixed, p)
        for va, mz, fl, al, off, fz in loads:
            if fl & 1:
                w = memoryview(b)[off:off + (fz & ~3)].cast('I')
                s = w.tolist().count(0xD4000001)
                if s: svc[p[len(root):]] = s
print('== elf stats'); print(dict(st)); print('arm64 bytes', size); print('examples', ex)
print('files with svc:', len(svc), svc.most_common(12))
