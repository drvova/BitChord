#!/bin/sh
# Builds the desktop app into a folder of its own, target/desktop unless you name one.
set -eu
cd "$(dirname "$0")/.."
out=${1:-target/desktop}
mkdir -p "$out/fonts"
blood build bitchord.desktop.main -o "$out/bitchord"
# The typefaces and models are in assets, for all of the apps.
cp assets/fonts/*.otf "$out/fonts/"

# What runs the models, ONNX Runtime (MIT), comes from its makers, checked against its sum.
# Without it the app mixes by what it measures itself: BITCHORD_NO_ONNXRUNTIME=1 leaves both out.
ort=1.28.0 sum=
case "$(uname -s)-$(uname -m)" in
    Linux-x86_64) kind=linux-x64-$ort.tgz lib=libonnxruntime.so.$ort as=libonnxruntime.so.1 sum=a3e1b79d7bb1bf09696ce675f49e4064e6c81f6202b8225624fff0e93f8d6407 ;;
    Linux-aarch64) kind=linux-aarch64-$ort.tgz lib=libonnxruntime.so.$ort as=libonnxruntime.so.1 sum=e15ff8b5d85afe6c144d97c6fd432254bf76a219daaf17658087d6ecb3e8f0bb ;;
    Darwin-arm64) kind=osx-arm64-$ort.tgz lib=libonnxruntime.$ort.dylib as=libonnxruntime.dylib sum=1268b359718099bde2cedb55787f182a130067bc4f31e8c88478c445b850d3d8 ;;
    MINGW*-x86_64 | MSYS*-x86_64) kind=win-x64-$ort.zip lib=onnxruntime.dll as=onnxruntime.dll sum=abef733dacbe2f571547a7150b479b5cb9cc0df22f96c24983a42cadb1b4f8bc ;;
esac
# A Mac may have a sha256sum of its own, which goes by other rules.
intact() { if [ "$(uname -s)" != Darwin ]; then sha256sum -c --status; else shasum -a 256 -c --status; fi 2> /dev/null; }
runtime() {
    kept=target/onnxruntime file=$kept/onnxruntime-$kind dir=$kept/onnxruntime-${kind%.*}
    mkdir -p "$kept"
    echo "$sum  $file" | intact || curl -fsSL --retry 3 -o "$file" "https://github.com/microsoft/onnxruntime/releases/download/v$ort/onnxruntime-$kind" || return 1
    echo "$sum  $file" | intact || return 1
    # Git's shell has no unzip, but Windows' own tar opens a zip too.
    case $kind in *.zip) if command -v unzip > /dev/null; then unzip -qo "$file" -d "$kept"; else "$(cygpath -u "$SYSTEMROOT")/System32/tar.exe" -xf "$file" -C "$kept"; fi ;; *) tar -xzf "$file" -C "$kept" ;; esac || return 1
    mkdir -p "$out/models"
    # A new file each time: an app that is running has the old one open.
    rm -f "$out/$as"
    cp "$dir/lib/$lib" "$out/$as" && cp "$dir/LICENSE" "$out/models/onnxruntime-LICENSE" && cp "$dir/ThirdPartyNotices.txt" "$out/models/onnxruntime-notices.txt" &&
        cp assets/models/*.onnx "$out/models/"
}
if [ -n "${BITCHORD_NO_ONNXRUNTIME:-}" ]; then :
elif [ -z "$sum" ]; then echo "No ONNX Runtime for this machine: Automix goes without its models" >&2
elif ! runtime; then echo "Couldn't get ONNX Runtime: Automix goes without its models" >&2
fi
echo "$out/bitchord"
