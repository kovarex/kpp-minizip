#!/bin/bash
# Makes this directory's zip files, the harness's archives from other encoders, from contents this script writes
# (words and pseudo-random bytes, nobody's files): Info-ZIP's zip (deflated, stored, and one entry streamed from a
# pipe, with a data descriptor and Zip64 sizes; an archive with Zip64 forced, its central directory's sizes in
# Zip64 extra fields and its end record Zip64's; and one encrypted, its password kpp-harness, the minizip.c
# harness's), Python's zipfile (levels 1 and 9, stored, an empty file, a directory, comments, a UTF-8 name, Zip64
# extra fields) and Java's jar (data descriptors). Their dates are fixed, but for the piped entry's (the time this
# runs); and the encrypted archive's headers hold random bytes: those two differ each time this runs.
#   tests/harness/inputs/make.sh   (needs zip, python3 and jar)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 -I - "$work/files" <<'PY'
import os, random, sys
root = sys.argv[1]
words = ["inserter ", "belt ", "iron-plate ", "copper ", "=", "{", "}\n", "0", "1", "assembler ", "\t"]
r = random.Random(12345)
def text(n):
    out = []
    size = 0
    while size < n:
        w = r.choice(words)
        out.append(w)
        size += len(w)
    return "".join(out)[:n].encode()
files = {
    "text/small.txt": text(700),
    "text/medium.txt": text(40000),
    "text/large.txt": text(150000),
    "data/random.bin": bytes(r.getrandbits(8) for _ in range(10000)),
    "data/zeros.bin": bytes(100000),
    "empty.txt": b"",
}
for name, data in files.items():
    path = os.path.join(root, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
PY
find "$work/files" -exec touch -d "2024-05-06 07:08:10" {} +
rm -f "$here"/*.zip
# Info-ZIP: deflated at -9, then one file stored (-0) added, and one entry from a pipe (no size known in advance).
(cd "$work/files" && TZ=UTC zip -X -q -9 -r "$here/info-zip.zip" text data empty.txt && TZ=UTC zip -X -q -0 "$here/info-zip.zip" data/random.bin)
(cd "$work/files" && cat text/medium.txt | TZ=UTC zip -X -q -9 | cat > "$here/info-zip-pipe.zip")
# Info-ZIP with Zip64 forced (-fz), and encrypted (-P: deflated entries, then a stored one larger than the 64 KB
# that unzip reads and decrypts at a time).
(cd "$work/files" && TZ=UTC zip -X -q -9 -fz "$here/info-zip-zip64.zip" text/medium.txt data/zeros.bin empty.txt)
(cd "$work/files" && TZ=UTC zip -X -q -9 -P kpp-harness "$here/info-zip-crypt.zip" text/small.txt data/random.bin &&
  TZ=UTC zip -X -q -0 -P kpp-harness "$here/info-zip-crypt.zip" text/large.txt)
# Python's zipfile.
python3 -I - "$work/files" "$here/python.zip" <<'PY'
import sys, zipfile
root, out = sys.argv[1], sys.argv[2]
def read(name):
    with open(root + "/" + name, "rb") as f:
        return f.read()
date = (2024, 5, 6, 7, 8, 10)
with zipfile.ZipFile(out, "w") as z:
    z.comment = b"python's zipfile"
    for name, method, level in [("text/large.txt", zipfile.ZIP_DEFLATED, 1), ("text/medium.txt", zipfile.ZIP_DEFLATED, 9),
                                ("data/random.bin", zipfile.ZIP_STORED, None), ("empty.txt", zipfile.ZIP_DEFLATED, 6)]:
        info = zipfile.ZipInfo(name, date)
        info.compress_type = method
        info.comment = ("entry " + name).encode()
        z.writestr(info, read(name), compresslevel=level)
    z.writestr(zipfile.ZipInfo("folder/", date), b"")
    info = zipfile.ZipInfo("text/názov.txt", date)
    info.compress_type = zipfile.ZIP_DEFLATED
    z.writestr(info, read("text/small.txt"))
    info = zipfile.ZipInfo("data/zeros-zip64.bin", date)
    info.compress_type = zipfile.ZIP_DEFLATED
    with z.open(info, "w", force_zip64=True) as f:
        f.write(read("data/zeros.bin"))
PY
# Java's jar: deflated entries with data descriptors, and its manifest.
(cd "$work/files" && TZ=UTC jar --create --file "$here/jar.zip" --date 2024-05-06T07:08:10Z text data empty.txt)
ls -l "$here"/*.zip
