set -eu
mkdir -p root m; sudo mount -o ro,loop x/images/system.img m; sudo cp -a m/. root/; sudo chmod -R a+rX root
rm -rf openharmony
echo "== sizes"; ls root root/vendor root/system 2>/dev/null | head -80; ls -la root/system/bin | awk '{print $5,$9,$10,$11}'; ls root/system/etc root/system/etc/init root/system/etc/param root/system/profile 2>/dev/null
for p in init ueventd sa_main appspawn foundation render_service bootanimation hdf_devmgr hdf_devhost accesstoken_service; do [ -e root/system/bin/$p ] && python3 pick.py root /tmp/size_$p $p 2>/dev/null | grep -v missing | head -1; done
S="toybox sh openssl sqlite3 samgr param begetctl hilog hilogd uname tar libsqliteicu.z.so libsqlitecompressvfs.z.so"
for p in init ueventd sa_main; do [ -e root/system/bin/$p ] && S="$S $p"; done
python3 pick.py root openharmony $S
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
