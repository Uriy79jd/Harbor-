import os, struct, sys, shutil, json
root, out = sys.argv[1], sys.argv[2]; seeds = sys.argv[3:]
index = {}
for d, _, fs in os.walk(root + '/system'):
    for f in fs: index.setdefault(f, []).append(os.path.join(d, f))
def resolve(p):
    for _ in range(9):
        if not os.path.islink(p): return p
        t = os.readlink(p); p = root + t if t[0] == '/' else os.path.normpath(os.path.join(os.path.dirname(p), t))
    return p
def dyn(p):
    b = open(p, 'rb').read(); phoff, = struct.unpack_from('<Q', b, 32); n, = struct.unpack_from('<H', b, 56)
    ph = [struct.unpack_from('<IIQQQQQQ', b, phoff + 56*i) for i in range(n)]
    def off(v):
        for t, _, o, va, _, fz, _, _ in ph:
            if t == 1 and va <= v < va + fz: return o + v - va
    names, st = [], 0
    for t, _, o, va, _, fz, _, _ in ph:
        if t == 2:
            for i in range(o, o + fz, 16):
                tag, val = struct.unpack_from('<qQ', b, i)
                if tag == 1: names.append(val)
                if tag == 5: st = off(val)
    return [b[st+n:b.index(b'\0', st+n)].decode() for n in names]
# The order in which HarmonyOS's linker looks (ld-musl-namespace-aarch64.ini). Files with the same name in other folders are something else.
PATHS = ['/system/lib64', '/system/lib64/chipset-pub-sdk', '/system/lib64/chipset-sdk', '/system/lib64/platformsdk', '/system/lib64/module', '/system/lib64/module/data',
         '/system/lib64/module/multimedia', '/system/lib64/module/security', '/system/lib', '/system/lib64/llndk', '/system/lib64/chipset-sdk-sp', '/system/lib64/module/ani', '/system/lib64/ndk']
def order(ps):
    def key(p):
        d = os.path.dirname(p)[len(root):]
        return (PATHS.index(d) if d in PATHS else 99, 'asan' in p, len(p))
    return sorted(ps, key=key)
done, links, total = {}, {}, {}
def visit(p, into):
    r = resolve(p)
    if p != r: links[p[len(root):]] = r[len(root):]
    if r in into: return
    into[r] = os.path.getsize(r)
    for n in dyn(r):
        if n in index: visit(order(index[n])[0], into)
        else: print('missing', n, 'for', r)
for s in seeds:
    c = {}; visit(order(index[s])[0] if s.endswith('.so') else root + '/system/bin/' + s, c); print(f'{s}: {len(c)} files, {sum(c.values())/1e6:.1f} MB'); done.update(c)
print('all:', len(done), sum(done.values())/1e6, 'MB')
for r in done:
    d = out + r[len(root):]; os.makedirs(os.path.dirname(d), exist_ok=True); shutil.copy(r, d)
for l, t in links.items():
    d = out + l; os.makedirs(os.path.dirname(d), exist_ok=True)
    if not os.path.lexists(d): os.symlink(os.path.relpath(t, os.path.dirname(l)), d)
