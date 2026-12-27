set -u
sudo apt-get install -y -qq e2fsprogs erofs-utils android-sdk-libsparse-utils llvm >/dev/null 2>&1
sys=$(find x -name 'system.img' | head -1); file "$sys"
if file "$sys" | grep -qi sparse; then simg2img "$sys" sys.raw; sys=sys.raw; fi
mkdir -p root m
sudo mount -o ro,loop "$sys" m && sudo cp -a m/. root/ && sudo chmod -R a+rX root
echo "== top"; ls -la root root/system 2>/dev/null | head -60
echo "== sizes"; sudo du -sh root/system/* 2>/dev/null | sort -h | tail -20
echo "== bin"; ls root/system/bin | tr '\n' ' '
echo; echo "== lib64 count"; find root/system -name '*.so' | wc -l; ls root/system | head -40
python3 stats.py root
echo "== key files"; for f in toybox sh init appspawn samgr hdcd foundation render_service; do p=$(find root/system -type f \( -name "$f" -o -name "$f.elf" \) | head -1); [ -n "$p" ] && { echo "--- $p"; readelf -lW "$p" | grep -E 'LOAD|INTERP|interpreter|TLS|RELRO'; readelf -dW "$p" | grep NEEDED | awk '{print $NF}' | tr '\n' ' '; echo; }; done
for f in ld-musl-aarch64.so.1 libc.so libc++.so libutils.z.so libbegetutil.z.so; do p=$(find root/system root/lib* -name "$f" 2>/dev/null | head -1); [ -n "$p" ] && { ls -la "$p"; readelf -lW "$(readlink -f "$p" 2>/dev/null || echo "$p")" | grep -E 'LOAD|TLS'; }; done
echo "== links"; find root -maxdepth 2 -type l -exec ls -la {} + | awk '{print $9,$10,$11}' | head -40
echo "== namespace"; find root/system/etc -name 'ld-musl-namespace*' | head; cat $(find root/system/etc -name 'ld-musl-namespace-aarch64.ini' | head -1) | head -40
echo "== notices"; find root/system/etc -iname '*notice*' | head
