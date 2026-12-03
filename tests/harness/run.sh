#!/bin/bash
# minizip's differential harness, on Linux: minizip.c (this directory) built once with upstream's C minizip
# (upstream/, NOCRYPT as convert/defines.txt has it) and the zlib port's upstream C zlib, and once converted to kpp
# with this port (src/, the library minizip) and the zlib port (its src/, the library zlib), both run on the same
# files: inputs/'s zip files, which Info-ZIP's zip, Python's zipfile and Java's jar wrote (inputs/make.sh). The two
# outputs must be the same bytes.
#   tests/harness/run.sh [OUT]   (OUT: build/harness; ZLIB: the kpp-zlib port's directory, else ../kpp-zlib beside
#                                 this one; KPP: kpp, else the one on PATH; CC: clang, else KPP_CLANG)
# kpp --release as RELEASE=1. Exit code 0 when the outputs are the same.
set -u
here=$(cd "$(dirname "$0")" && pwd)
port=$(cd "$here/../.." && pwd)
OUT=${1:-$port/build/harness}
ZLIB=$(cd "${ZLIB:-$port/../kpp-zlib}" && pwd) || { echo "minizip: no zlib port: ZLIB=DIR names the kpp-zlib port"; exit 2; }
KPP=${KPP:-kpp}
CC=${CC:-${KPP_CLANG:-clang}}
upstream=$(ls -d "$port"/upstream/minizip-ng-*/ | head -1)
zlibUpstream=$(ls -d "$ZLIB"/upstream/zlib-*/ | head -1)
rm -rf "$OUT"; mkdir -p "$OUT/c" "$OUT/driver" "$OUT/run-c" "$OUT/run-kpp"
OUT=$(cd "$OUT" && pwd)
# The inputs: one list, the same for both builds.
ls "$here"/inputs/*.zip > "$OUT/inputs.txt"
# C: upstream's minizip (its CMake's sources on Linux: no iowin32.c) and zlib, and the driver, -O2 as a release build.
for f in crypt ioapi ioapi_buf ioapi_mem unzip zip; do
  "$CC" -O2 -DNDEBUG -DNOCRYPT -w -I"$upstream" -I"$zlibUpstream" -c "$upstream/$f.c" -o "$OUT/c/minizip-$f.o" ||
    { echo "minizip: C build of $f.c failed"; exit 1; }
done
for f in "$zlibUpstream"*.c; do
  "$CC" -O2 -DNDEBUG -include unistd.h -w -I"$zlibUpstream" -c "$f" -o "$OUT/c/zlib-$(basename "$f" .c).o" ||
    { echo "minizip: C build of zlib's $f failed"; exit 1; }
done
"$CC" -O2 -DNDEBUG -DNOCRYPT -w -I"$upstream" -I"$zlibUpstream" "$here/minizip.c" "$OUT"/c/*.o -o "$OUT/c-harness" ||
  { echo "minizip: C driver build failed"; exit 1; }
# kpp: the driver converted by C's rules, minizip's and zlib's names written qualified (minizip::unzOpen64,
# zlib::crc32), built with both ports.
cp "$here/minizip.c" "$OUT/driver/"
# (converted for this host's platform, Linux or FreeBSD, with the predefined macros of the clang that builds the C:
# the converter's default is Windows', whose long is 32 bits)
case "$(uname -s)" in
  Linux) platform=linux ;;
  FreeBSD) platform=freebsd ;;
  *) echo "minizip: the harness runs on Linux and FreeBSD"; exit 2 ;;
esac
"$CC" -dM -E -x c /dev/null > "$OUT/predefines.txt" || { echo "minizip: $CC -dM -E failed"; exit 1; }
# (the converter gives a C file's main C linkage, which kpp refuses for a program's entry: the driver's main is kpp's)
"$KPP" --no-std --quiet --c-sources --convert-platform $platform --convert-predefines "$OUT/predefines.txt" --convert-library zlib "$ZLIB/src" --convert-library minizip "$port/src" \
  --convert "$OUT/converted" --ext .c "$OUT/driver" > "$OUT/convert.txt" 2>&1 ||
  { echo "minizip: driver conversion failed"; tail -20 "$OUT/convert.txt"; exit 1; }
sed -i 's/^extern "C" int main(/int main(/' "$OUT/converted/driver/minizip.kpp"
"$KPP" --quiet --zero-null-warnings ${RELEASE:+--release} --library-root zlib "$ZLIB/src" --library-root minizip "$port/src" \
  --exe "$OUT/kpp-harness" "$OUT/converted" > "$OUT/kpp-build.txt" 2>&1 ||
  { echo "minizip: kpp build failed"; head -30 "$OUT/kpp-build.txt"; exit 1; }
(cd "$OUT/run-c" && "$OUT/c-harness" "$OUT/inputs.txt" > "$OUT/c-output.txt" 2> "$OUT/c-errors.txt"); cexit=$?
(cd "$OUT/run-kpp" && "$OUT/kpp-harness" "$OUT/inputs.txt" > "$OUT/kpp-output.txt" 2> "$OUT/kpp-errors.txt"); kexit=$?
lines=$(wc -l < "$OUT/c-output.txt")
if cmp -s "$OUT/c-output.txt" "$OUT/kpp-output.txt" && [ $cexit = $kexit ]; then
  echo "minizip: the same $lines lines from C and kpp (exit $cexit), $(wc -l < "$OUT/inputs.txt") input files"
  exit 0
fi
echo "minizip: OUTPUTS DIFFER (exit $cexit and $kexit): $OUT/c-output.txt, $OUT/kpp-output.txt"
diff "$OUT/c-output.txt" "$OUT/kpp-output.txt" | head -20
exit 1
