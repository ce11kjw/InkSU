#!/bin/bash
set -e
SDK=/root/star/sdk
BT=$SDK/android-37.0
AJ=$SDK/platform/android.jar
SRC=/root/star/app/inksu/manager
OUT=/root/star/app/inksu/out-app

rm -rf "$OUT"
mkdir -p "$OUT/classes"

javac --release 8 -classpath "$AJ" -d "$OUT/classes" $(find "$SRC/src" -name "*.java") 2>&1 | grep -v obsolete | head -10 || true
$BT/d8 --lib "$AJ" --min-api 28 --output "$OUT" $(find "$OUT/classes" -name "*.class")

$BT/aapt2 link -o "$OUT/base.apk" -I "$AJ" \
    --manifest "$SRC/AndroidManifest.xml" \
    --min-sdk-version 28 --target-sdk-version 33

cd "$OUT"
python3 - <<'PY'
import zipfile, shutil
shutil.copy("base.apk", "unsigned.apk")
with zipfile.ZipFile("unsigned.apk", "a", zipfile.ZIP_DEFLATED) as z:
    z.write("classes.dex", "classes.dex")
print("dex 已并入")
PY

$BT/zipalign -f -p 4 unsigned.apk aligned.apk
$BT/apksigner sign --ks /root/star/donor/ks.jks --ks-pass pass:123456 --ks-key-alias k --out inksu.apk aligned.apk
$BT/apksigner verify inksu.apk && echo BUILD_OK
ls -lh inksu.apk
