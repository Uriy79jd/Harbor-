set -eu
mkdir -p root m; sudo mount -o ro,loop x/images/system.img m; sudo cp -a m/. root/; sudo chmod -R a+rX root
rm -rf openharmony
python3 pick.py root openharmony toybox sh openssl sqlite3 samgr param begetctl hilog hilogd uname tar libsqliteicu.z.so libsqlitecompressvfs.z.so
(cd root && find system -type l -printf '/%p %l\n' | sort) > openharmony/links.txt; wc -l openharmony/links.txt
mkdir -p openharmony/system/etc; for f in ld-musl-namespace-aarch64.ini passwd group hosts mkshrc profile openssl.cnf resolv.conf; do sudo cp root/system/etc/$f openharmony/system/etc/ 2>/dev/null || true; done
find root -name "mkshrc*" -o -name "openssl.cnf" | head
sudo cp root/system/etc/NOTICE.txt openharmony/NOTICE.txt; cp x/images/LICENSE openharmony/LICENSE; sudo chown -R $USER openharmony
du -sh openharmony; find openharmony -type f -size +2M -exec ls -la {} +
