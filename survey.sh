set -eu
mkdir -p root m; sudo mount -o ro,loop x/images/system.img m; sudo cp -a m/. root/; sudo chmod -R a+rX root
rm -rf openharmony
echo "== sizes"; ls root root/vendor root/system 2>/dev/null | head -80; ls -la root/system/bin | awk '{print $5,$9,$10,$11}'; ls root/system/etc root/system/etc/init root/system/etc/param root/system/profile 2>/dev/null
for p in init ueventd sa_main appspawn foundation render_service bootanimation hdf_devmgr hdf_devhost accesstoken_service; do [ -e root/system/bin/$p ] && python3 pick.py root /tmp/size_$p $p 2>/dev/null | grep -v missing | head -1; done
S="toybox sh openssl sqlite3 samgr param begetctl hilog hilogd uname tar libsqliteicu.z.so libsqlitecompressvfs.z.so"
for p in init ueventd sa_main; do [ -e root/system/bin/$p ] && S="$S $p"; done
python3 - > extra.txt <<'PY'
import json,glob,os,subprocess,sys
# Services whose own code is small enough: what each adds to the files that are already in.
base="toybox sh openssl sqlite3 samgr param begetctl hilog hilogd uname tar libsqliteicu.z.so libsqlitecompressvfs.z.so init ueventd sa_main".split()
def closure(seeds):
    r=subprocess.run([sys.executable,'pick.py','root','/tmp/x_'+str(abs(hash(tuple(seeds)))),*seeds],capture_output=True,text=True)
    if r.returncode: print(r.stderr[-300:],file=sys.stderr); return None
    return float(r.stdout.split('all:')[1].split()[1])
have=closure(base); out=[]
for f in sorted(glob.glob('root/system/profile/*.json')):
    try: libs=[s['libpath'] for s in json.load(open(f))['systemability']]
    except Exception: continue
    names=[os.path.basename(l) for l in libs]
    if not names: continue
    c=closure(base+names)
    print('service',os.path.basename(f)[:-5],names[:4],len(names),None if c is None else round(c-have,1),file=sys.stderr)
    if c is not None and c-have<6: out+=names
print(' '.join(dict.fromkeys(out)))
PY
echo "extra: $(cat extra.txt)"
python3 pick.py root openharmony $S $(cat extra.txt) render_service snapshot_display libaccesstoken_json_parse.z.so libsg_config_manager.z.so
echo "== graphics report"
mkdir -p v2; sudo mount -o ro,loop x/images/vendor.img v2
sudo find v2 root/system x/images -iname "*egl*" -o -iname "*gles*" -o -iname "*mesa*" -o -iname "*gallium*" -o -iname "*dri*.so" -o -iname "*swrast*" -o -iname "*virgl*" -o -iname "*lvp*" -o -iname "*vulkan*" -o -iname "*icd*" | xargs -d '\n' sudo ls -ld | awk '{print $5,$9,$10,$11}'
sudo find v2/lib64 -maxdepth 1 -printf '%s %P -> %l\n' | sort -k2 | head -150; sudo find v2/lib64/chipsetsdk v2/lib64/passthrough v2/etc/graphic* v2/etc/display* root/system/etc/graphic* root/system/etc/rosen* -printf '%s %p -> %l\n' 2>/dev/null | sort -k2 | head -120
cat root/system/etc/init/graphic.cfg
for l in v2/lib64/passthrough/*.so v2/lib64/libdisplay_composer_vendor.z.so v2/lib64/libdisplay_composer_vdi_impl.z.so; do echo "== $l"; sudo cat $l > /tmp/l; strings -n 4 /tmp/l | grep -iE "\.so$|/dev/|/sys/|dri|gbm|fb0" | sort -u | head -40; done
mkdir -p openharmony/vendor/lib64/passthrough openharmony/vendor/lib64/chipsetsdk
sudo cp v2/lib64/libdisplay*.so v2/lib64/libcomposer_buffer_cache.z.so openharmony/vendor/lib64/; sudo cp v2/lib64/passthrough/*.so openharmony/vendor/lib64/passthrough/; sudo cp v2/lib64/chipsetsdk/libdrm*.so openharmony/vendor/lib64/chipsetsdk/ || true
sudo cp v2/bin/hdf_devhost openharmony/vendor/ 2>/dev/null || true; sudo umount v2
echo "== end graphics report"
mkdir -p openharmony/system/etc
for d in etc/init etc/param etc/sandbox etc/syspara etc/selinux/targeted/contexts profile; do [ -d root/system/$d ] && { mkdir -p openharmony/system/$d; sudo cp -r root/system/$d/. openharmony/system/$d/; }; done
sudo cp root/system/etc/*.cfg openharmony/system/etc/ 2>/dev/null || true
for i in vendor chip_prod sys_prod updater ramdisk userdata; do [ -f x/images/$i.img ] && ls -la x/images/$i.img; done
if [ -f x/images/vendor.img ]; then mkdir -p v; sudo mount -o ro,loop x/images/vendor.img v && { find v -name "*.cfg" -o -name "*.para*" -o -name "fstab*" | head -80; mkdir -p openharmony/vendor/etc; sudo cp -r v/etc/init v/etc/param v/etc/*.cfg v/etc/fstab* openharmony/vendor/etc/ 2>/dev/null || true; }; fi
cp root/system/bin/init /tmp/i 2>/dev/null; strings -n 6 /tmp/i | grep "/" | sort -u | head -150
(cd root && find system -type l -printf '/%p %l\n' | sort) > openharmony/links.txt; wc -l openharmony/links.txt
mkdir -p openharmony/system/etc; for f in ld-musl-namespace-aarch64.ini passwd group hosts mkshrc profile openssl.cnf resolv.conf; do sudo cp root/system/etc/$f openharmony/system/etc/ 2>/dev/null || true; done
find root -name "mkshrc*" -o -name "openssl.cnf" | head
sudo cp root/system/etc/NOTICE.txt openharmony/NOTICE.txt; cp x/images/LICENSE openharmony/LICENSE; sudo chown -R $USER openharmony
du -sh openharmony; find openharmony -type f -size +2M -exec ls -la {} +
