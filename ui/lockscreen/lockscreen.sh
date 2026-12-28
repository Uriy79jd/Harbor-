# The lock screen's first look: a theme in the place where the system keeps the one in use, made once. What is chosen later on the phone stays.
t=/data/service/el1/public/themes/100/a
[ -e $t/app/flag ] && exit 0
mkdir -p $t/app $t/system
cp -r /system/resource/themes/theme/default/lock /system/resource/themes/theme/default/home $t/system/
cp /system/etc/harbor/lockscreen.json $t/system/lock/base/config.json
cp /system/etc/harbor/lockscreen_manifest.json $t/system/lock/manifest.json
chown -R 3817:3817 /data/service/el1/public/themes
chmod -R 0775 /data/service/el1/public/themes
: > $t/app/flag
