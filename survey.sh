set -eu
mkdir -p root m v; sudo mount -o ro,loop x/images/system.img m; sudo cp -a m/. root/; sudo chmod -R a+rX root
sudo mount -o ro,loop x/images/vendor.img v
echo "== report"
python3 pick.py root /tmp/rs render_service | tail -3
(cd /tmp/rs && find . -type f -printf '%s %p\n' | sort -rn | head -70)
echo "== who needs the big ones"
python3 - <<'PY'
import sys; sys.argv=['x','root','/tmp/none']; 
src=open('pick.py').read().split('done, links')[0]; exec(src)
import os
big={}
seen={}
def go(p,by):
    r=resolve(p)
    if r in seen: return
    seen[r]=by
    for n in dyn(r):
        if n in index: go(order(index[n])[0],r)
go(root+'/system/bin/render_service','')
for r in sorted(seen,key=os.path.getsize,reverse=True)[:25]:
    ch=[]; x=r
    while x: ch.append(os.path.basename(x)); x=seen[x]
    print(os.path.getsize(r),' < '.join(ch))
print('direct:',dyn(root+'/system/bin/render_service'))
for n in ['librender_service.z.so','librender_service_base.z.so','libEGL.so','libGLESv3.so','libvulkan.so','libcomposer.z.so','libsurface.z.so','libskia_canvaskit.z.so']:
    if n in index: p=resolve(order(index[n])[0]); print(n,p,os.path.getsize(p),dyn(p))
PY
echo "== vendor"
sudo find v -type f \( -name "*.so" -o -path "*/bin/*" \) -printf '%s %P\n' | sort -k2 | grep -iE "display|gralloc|composer|egl|gles|gl|vulkan|mesa|gpu|swiftshader|drm|gbm|bin/|buffer|hdf|devhost" | head -120
sudo find v -name "*.hcb" -o -name "*.hcs" | head; ls root/system/app 2>/dev/null | head -80; ls root/system/bin | grep -iE "boot|anim|render|wms|snapshot|hdf"
strings -n 5 root/system/bin/render_service | head -40
for l in $(python3 - <<'PY'
import os
print(' '.join(os.path.join(d,f) for d,_,fs in os.walk('/tmp/rs') for f in fs if f.startswith('librender_service') or f in('libEGL.so','libGLv4.so','libGLESv3.so')))
PY
); do echo "== $l"; strings -n 5 $l | grep -iE "\.so$|/vendor|/dev/|/sys/|const\.|persist\.|debug\.graphic|rosen\." | sort -u | head -90; done
exit 1
