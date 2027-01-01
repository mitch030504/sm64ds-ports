#!/bin/bash
# port/android/build/apk.sh: the app, packed and signed: sm64ds-$A.apk. The translated game is not in it; what makes it on the phone is (dev.sh). Signed with a key for tests, made here. For a release: VERSION=0.1.0 KEY=FILE.jks (its password in FILE.jks.pass); everybody's next version needs the same key
set -e; . "$(dirname "$0")/env.sh"; B=$SDK/build-tools/36.1.0; J=$SDK/platforms/android-36/android.jar; h=$PORT/android; if [ ! -e "$A/assets/dev.tgz" ]; then "$h/build/dev.sh" > /dev/null
elif [ "${1:-}" != --built ]; then
    "$h/build/native.sh" > /dev/null
    "$h/build/dev.sh" --pack > /dev/null
fi
[ -s $A/assets/LICENSES.txt ] || "$h/build/licences.sh" > /dev/null
p=$A/pack; rm -rf $p; mkdir -p $p/{gen,cls,lib}; cp -r $A/lib $p/lib/$ABI; V=${VERSION:-0.0.1}
"$B/aapt2" compile --dir $h/res -o $p/res.zip
"$B/aapt2" link --manifest $h/AndroidManifest.xml -I "$J" -R $p/res.zip --auto-add-overlay --java $p/gen -A $A/assets -0 tgz --version-name "$V" --version-code "$(IFS=.; set -- $V; echo $(($1 * 10000 + $2 * 100 + $3)))" --replace-version -o $p/app.apk
javac -nowarn -Xlint:-options -source 17 -target 17 -cp "$J" -d $p/cls $(find $h/java $p/gen -name '*.java') 2> $p/javac.log || { cat $p/javac.log; exit 1; }
"$B/d8" --release --min-api 29 --lib "$J" --output $p $(find $p/cls -name '*.class'); (cd $p && zip -q -r app.apk lib classes.dex); "$B/zipalign" -f -P 16 4 $p/app.apk sm64ds-$A.apk
[ -e test.jks ] || { keytool -genkeypair -keystore test.jks -storepass android -keypass android -alias test -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=test" 2> /dev/null; printf android > test.jks.pass; }
k=${KEY:-test.jks}; "$B/apksigner" sign --ks "$k" --ks-pass "file:$k.pass" sm64ds-$A.apk; rm -rf $p; ls -la sm64ds-$A.apk
