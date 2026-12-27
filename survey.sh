set -eu
mkdir -p root m; sudo mount -o ro,loop x/images/system.img m; sudo cp -a m/. root/; sudo chmod -R a+rX root
for s in "render_service" "appspawn" "sa_main" "hilogd" "uitest"; do python3 pick.py root /tmp/x_$s $s | tail -1; done
rm -rf openharmony
python3 pick.py root openharmony toybox sh openssl sqlite3 samgr param begetctl hilog hilogd uname tar
mkdir -p openharmony/system/etc; sudo cp root/system/etc/ld-musl-namespace-aarch64.ini openharmony/system/etc/
for f in passwd group hosts mkshrc profile; do sudo cp root/system/etc/$f openharmony/system/etc/ 2>/dev/null || true; done
sudo cp root/system/etc/NOTICE.txt openharmony/NOTICE.txt; cp x/images/LICENSE openharmony/LICENSE; sudo chown -R $USER openharmony
ls root/system/etc | tr '\n' ' '; echo; ls -la root/system/bin | grep -E ' -> ' | awk '{print $NF}' | sort | uniq -c
ls -la openharmony/NOTICE.txt; du -sh openharmony; find openharmony -type f -size +2M -exec ls -la {} +
sudo apt-get install -y -qq llvm >/dev/null 2>&1
for f in $(find openharmony -type f | xargs file | grep ELF | cut -d: -f1); do c=$(llvm-objdump -d --no-show-raw-insn $f 2>/dev/null | grep -cE "[ ,\[][xw]18\b" || true); [ "$c" != 0 ] && echo "x18 $c $f" || true; done
