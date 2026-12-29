#!/bin/sh
# Tests the watch app's model and what it says to the iPhone, on Linux or a Mac: Swift 5.9 or newer, and GNUstep with clang on Linux.
# `tests/run.sh samples` makes the samples anew first, after a change of ios/wire.m. Otherwise they are only compared.
set -eu
cd "$(dirname "$0")/.."
out=../target/watchos-tests
mkdir -p "$out/samples"
if [ "$(uname)" = Darwin ]; then
    clang -fobjc-arc -Wall -Wextra -o "$out/samples.bin" tests/samples.m ../ios/wire.m -framework Foundation
else
    gcc=$(dirname "$(gcc -print-libgcc-file-name)")
    "${CC:-clang}" -fobjc-runtime=gcc -fconstant-string-class=NSConstantString -fexceptions -fobjc-exceptions -DGNUSTEP -DGNUSTEP_BASE_LIBRARY=1 -DGNU_RUNTIME=1 \
        -isystem /usr/include/GNUstep -idirafter "$gcc/include" -Wall -Wextra -L "$gcc" -o "$out/samples.bin" tests/samples.m ../ios/wire.m -lgnustep-base -lobjc -lm
fi
cp tests/samples/*.txt tests/samples/commands.plist "$out/samples/"
"$out/samples.bin" "$out/samples"
if [ "${1:-}" = samples ]; then
    cp "$out"/samples/*.plist tests/samples/
elif [ "$(uname)" != Darwin ]; then
    # A Mac writes the same in another order.
    diff -r "$out/samples" tests/samples
fi
swift test --scratch-path "$out/swift"
