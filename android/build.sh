#!/usr/bin/env bash
set -euo pipefail
umask 077
root=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
sdk=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}
if [[ -z $sdk ]]; then echo 'Set ANDROID_SDK_ROOT (or ANDROID_HOME) to your Android SDK directory.' >&2; exit 2; fi
b="$sdk/build-tools/35.0.0"
jar="$sdk/platforms/android-35/android.jar"
javac=${JAVA_HOME:+"$JAVA_HOME/bin/"}javac
keytool=${JAVA_HOME:+"$JAVA_HOME/bin/"}keytool
if ! command -v "$javac" >/dev/null; then echo 'Install a JDK (11 or later) and set JAVA_HOME or PATH.' >&2; exit 2; fi
if [[ ! -f $jar || ! -x $b/aapt2 || ! -x $b/apksigner || ! -x $b/d8 || ! -x $b/zipalign ]]; then
  echo 'Install Android SDK packages platforms;android-35 and build-tools;35.0.0.' >&2; exit 2
fi
work=${VOLNA_BUILD_DIR:-"$root/build"}
out=${1:-"$work/Volna-Android-2.2.2-local.apk"}
mkdir -p "$work/java" "$work/classes" "$work/dex" "$(dirname "$out")"
work=$(cd "$work" && pwd)

# Local builds use a separate generated identity. An existing release identity
# is used only when its keystore and password file are both supplied explicitly.
alias=${VOLNA_KEY_ALIAS:-volna}
if [[ -n ${VOLNA_KEYSTORE:-} || -n ${VOLNA_KEY_PASS_FILE:-} ]]; then
  key=${VOLNA_KEYSTORE:?Set VOLNA_KEYSTORE and VOLNA_KEY_PASS_FILE together}
  pass=${VOLNA_KEY_PASS_FILE:?Set VOLNA_KEYSTORE and VOLNA_KEY_PASS_FILE together}
  if [[ ! -s $key || ! -s $pass ]]; then echo 'Both signing files must exist and be non-empty.' >&2; exit 2; fi
else
  local_dir=${VOLNA_LOCAL_KEY_DIR:-"$root/.private"}
  mkdir -p "$local_dir"
  key="$local_dir/local-build.p12"
  pass="$local_dir/local-build-password"
  if [[ ! -e $key && ! -e $pass ]]; then
    if ! command -v "$keytool" >/dev/null; then echo 'keytool is required; set JAVA_HOME to your JDK.' >&2; exit 2; fi
    openssl rand -hex 32 > "$pass"
    "$keytool" -J-Xmx64m -genkeypair -alias "$alias" -keyalg RSA -keysize 3072 -sigalg SHA256withRSA -validity 10000 \
      -dname 'CN=Volna Local Build,O=Volna' -storetype PKCS12 -keystore "$key" -storepass:file "$pass"
  elif [[ ! -s $key || ! -s $pass ]]; then
    echo 'The local signing pair is incomplete. Restore both files or use a new VOLNA_LOCAL_KEY_DIR.' >&2; exit 2
  fi
fi

rm -rf -- "$work/java/ru" "$work/classes/ru"
rm -f -- "$work/dex/classes.dex" "$work/flat.zip" "$work/base.apk" "$work/aligned.apk" "$work/signed.apk"
for file in demo1.m4a demo2.m4a sleeve.jpg; do test -s "$root/assets/$file"; done
"$b/aapt2" compile --dir "$root/res" -o "$work/flat.zip"
"$b/aapt2" link -I "$jar" --manifest "$root/AndroidManifest.xml" --java "$work/java" -A "$root/assets" -0 m4a -0 jpg -o "$work/base.apk" "$work/flat.zip"
mapfile -t sources < <(find "$root/src" "$work/java" -name '*.java' -print | sort)
"$javac" -J-Xmx110m -encoding UTF-8 -source 8 -target 8 -classpath "$jar" -Xlint:unchecked -d "$work/classes" "${sources[@]}"
mapfile -t classes < <(find "$work/classes" -name '*.class' -print | sort)
"$b/d8" -JXmx160m --release --min-api 26 --lib "$jar" --output "$work/dex" "${classes[@]}"
(cd "$work/dex" && zip -q -0 "$work/base.apk" classes.dex)
"$b/zipalign" -p -f 4 "$work/base.apk" "$work/aligned.apk"
"$b/apksigner" sign --ks "$key" --ks-key-alias "$alias" --ks-pass "file:$pass" --out "$work/signed.apk" "$work/aligned.apk"
"$b/zipalign" -c -p 4 "$work/signed.apk"
"$b/apksigner" verify --min-sdk-version 26 --verbose --print-certs "$work/signed.apk"
install -m 0644 "$work/signed.apk" "$out"
sha256sum "$out"
