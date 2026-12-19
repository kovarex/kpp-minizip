# minizip for kpp

minizip 1.2, zip and unzip over zlib (Gilles Vollant's minizip, with Even Rouault's and Mathias Svensson's Zip64 and
Nathan Moinvaziri's 1.2: its branch 1.2 at [zlib-ng/minizip-ng](https://github.com/zlib-ng/minizip-ng/tree/1.2)),
converted to [kpp](https://github.com/kovarex/kpp) by kpp's converter: a port. This is an altered version of minizip,
not the original: its C sources were converted to kpp, as described below. minizip's licence is in
[LICENSE](LICENSE), the port's own files' in [LICENSE-kpp](LICENSE-kpp).

```kpp
// build.kpp
project.use("minizip", "2021.5.26");

// a program
minizip::unzFile zip = minizip::unzOpen64(path.c_str());
for (i32 rc = minizip::unzGoToFirstFile(zip); rc == minizip::UNZ_OK; rc = minizip::unzGoToNextFile(zip))
  ...
```

The library is scoped ([kpp's design.md](https://github.com/kovarex/kpp/blob/master/docs/design.md) 16): a program
writes its names `minizip::zipOpen64`, `minizip::UNZ_OK`, `minizip::zip_fileinfo`. Its C functions keep their C names,
which C code built with the program calls through `include/unzip.h` and `include/zip.h` (the library's C include
directory, `cInclude("include")`), as C code calls C minizip. It uses the zlib port (`use("zlib", "1.3.2")`).

## Its version

minizip's headers say "Version 1.2.0, September 16th, 2017", and its branch 1.2 went on changing until 2021 without a
release: no tag below 2.0.0 (minizip-ng, a new interface). So the port takes the date of the commit it converts, the
branch's last, 8658af7e0a73d6ac4d94e81dde0e9fa95b1aff47 of 2021-05-26: 2021.5.26 ([kpp's
library-registry.md](https://github.com/kovarex/kpp/blob/master/docs/library-registry.md), decision 3). Factorio's copy
is closest to that commit, of all the branch's commits.

## What a release holds, and this repository

A release (`kpp publish`) holds build.kpp, `src/` (the converted kpp), `include/` (upstream's `unzip.h`, `zip.h`,
`ioapi.h`, `ioapi_buf.h`, `ioapi_mem.h`, `crypt.h` and `iowin32.h`, unchanged), this README, LICENSE and LICENSE-kpp.
The repository also keeps:

- `upstream/`: the files of upstream's commit that the conversion reads, and its LICENSE, README.md, ChangeLog and
  CMakeLists.txt, unchanged; `upstream.json`: the repository, branch and commit, and each file's SHA-256. The SHA-256 of
  GitHub's archive of the commit is not there yet, nor `upstream()` in build.kpp, which takes it: GitHub's archives
  cannot be downloaded from where the port was made. `curl -sL
  https://github.com/zlib-ng/minizip-ng/archive/8658af7e0a73d6ac4d94e81dde0e9fa95b1aff47.tar.gz | sha256sum` gives it.
- `convert/`: the recipe of the conversion (kpp's converter reads it: its `--overrides`).
- `tests/`: the library's tests (`kpp --test` here) and its differential harness (`tests/harness/run.sh`).

## How src/ was made

kpp's [tools/ports/convert.py](https://github.com/kovarex/kpp/blob/master/tools/ports/README.md) made it from
`upstream/` and `convert/`, with kpp 0.2.2125 (commit 7b7d2e99, the version build.kpp's `converter` names), run in
kpp's repository with the zlib port beside this one:

```
python tools/ports/convert.py PORT --target linux --target windows-gnu=LLVM_MINGW/bin/clang
```

Its converter (its C rules: `kpp --convert --c-sources`) converted upstream's 7 `.c` and 7 `.h` files three times, as
minizip is built for Windows, Linux and FreeBSD (x86-64), and made the three one text, the code of one platform under
`if constexpr (config::platform == ...)` and `when (...)`; then two passes, from builds for Linux and for Windows
(llvm-mingw's clang): each literal `0` that is a pointer written `nullptr` (one), and every name the unused checks
report kept with `[[maybe_unused]]` (42, most of them parameters of the I/O callbacks). `--check` with the same targets
makes it again and compares: this `src/` is what it gives (with Linux's alone, `iowin32.kpp` differs: no pass then
builds Windows' code). The sources are upstream's CMake library's: `crypt.c`, `ioapi.c`, `ioapi_buf.c`, `ioapi_mem.c`,
`unzip.c` and `zip.c`, and `iowin32.c` on Windows; not the command line tools (`minizip.c`, `miniunz.c`,
`minishared.c`) or `aes/`. The configuration, `convert/`:

- `defines.txt`: `NOCRYPT`, as Factorio builds it: no PKWARE encryption, and no AES (`HAVE_AES` is undefined).
  Upstream's CMake builds both by default.
- `undefined.txt`: the names the `#if` lines test that no build of minizip defines here (other compilers and systems,
  `HAVE_BZIP2`, `HAVE_AES`, ...). The conversion fails on any other undefined name.
- `interface.txt`: upstream's public headers but `crypt.h` (the encryption's internals, whose macros change their
  arguments): `unzip.h`, `zip.h`, `ioapi.h`, `ioapi_buf.h` and `ioapi_mem.h`, whose names a program writes qualified
  (`minizip::fill_memory_filefunc`) and whose macros are constants of the scope (`minizip::UNZ_OK`); `uses.txt`,
  `inputs.txt` and `c-headers.txt`: zlib, a scoped library, its names written `zlib::crc32`;
  `includer-headers.txt`: `crypt.h` tests `ZLIB_VERNUM`, which `zlib.h` defines before it.
- `source-edits.txt`, the one hand edit, made before the converter reads the files: `ioapi.c` defines `snprintf` as
  `_snprintf` on Windows, MSVC's, which does not end a cut text with a 0; the port calls the C library's `snprintf`
  on every platform (the UCRT's is C99's).

## Factorio's copy

The game Factorio used minizip before the port existed: its copy is upstream's branch 1.2 with these changes, which
stay in the game's copy (kpp's library-registry.md, decision 2). They are every difference between the game's copy and
release 2021.5.26#1 (12 files, 547 lines added and 189 taken out, `kpp diff minizip` in the game shows them):

- `#include <zlib/zlib.h>` for `#include "zlib.h"`, in every file.
- `unzOpen64(path, int* error)` says why an archive did not open; `unzGoToFirstFile` and `unzGoToNextFile` take the
  name and info of the entry they go to (`char* filename, uint16_t filename_size, unz_file_info64* info`), as
  `unzGoToFirstFile2` does.
- `unzip.c` reads each 16, 32 and 64-bit number of an archive (the end of central directory records, the local
  headers, the extra fields) in one read, in the CPU's byte order (upstream reads them a byte at a time, little-endian
  on any CPU), and does not set the number to 0 when the read fails, as upstream does. It reads the fixed
  fields of a central directory entry in one read and takes them from memory; when that read fails, the entry's sizes
  and disk are 0.
- `unzGetCurrentFileInfo64` (and each call that reads an entry's info) gives `UNZ_PARAMERROR` for a name, extra field
  or comment as long as the caller's buffer or longer, and stops there, where upstream reads what fits.
- `unzReadCurrentFile` and `zip.c` copy a stored entry with `memcpy`, where upstream copies it a byte at a time.
- `zip.c`: a file name or comment longer than 65,535 bytes is `ZIP_PARAMERROR`, where upstream cuts its length to 16
  bits; `zipGetLastError(file)` is added.
- On Windows, `ioapi.c` opens files through `iowin32.c`'s wide functions (`fill_win32_filefunc64W`): `zipOpen64` and
  `unzOpen64` take a `wchar_t` path there; `iowin32.c` always moves with `SetFilePointerEx`.
- `minishared.c` and `minishared.h`, the command line tools' helpers, are in the copy, unchanged; the C headers its
  converted code needs are imported beside the port's: `utime.h` on Linux and FreeBSD, `direct.h` and `io.h` on
  Windows.
- No line ends in spaces: the C headers in `include/` and the comments that the converted files carry from upstream
  lost theirs.

## Tests

- `kpp --test` here: four tests of the interface as a program calls it: a zip file written and read back (deflated,
  stored and empty entries, comments, `unzLocateFile`), a zip made and read in memory (`ioapi_mem`), the archive of
  Python's zipfile in `tests/harness/inputs/` (another encoder: a UTF-8 name, a directory, Zip64 extra fields), and
  damaged archives. They pass on Linux, debug and release. The zlib they use is the release that `build.lock` pins.
- `tests/harness/run.sh`, the differential harness: `tests/harness/minizip.c` built once with upstream's C minizip and
  C zlib and once converted to kpp for the same platform with this port and the zlib port, run on the same files; the
  two outputs must be the same bytes:
  - minizip's constants;
  - three zip files written with entries stored and deflated at levels 1, 6 and 9 of pseudo-random sizes and
    contents, extra fields and comments, their bytes, and each read back in pieces of pseudo-random sizes, with
    `unzLocateFile` and file positions;
  - the archives of `tests/harness/inputs/`, which Info-ZIP's zip (with an entry streamed from a pipe: a data
    descriptor and Zip64 sizes; one archive with Zip64 fields on every entry; one encrypted, a stored entry of it
    larger than the 64 KB unzip reads at a time, read with its password, a wrong one and none), Python's zipfile and
    Java's jar wrote (`inputs/make.sh` makes them, from contents it writes);
  - the edge cases (`edges()`): an archive read again with each byte of its end record, of a central header and of a
    local header changed; 65,535 and 65,536 entries (past 65,535 the end record is Zip64's) and one more added to the
    larger; entries copied raw into another archive; entries added to archives (`APPEND_STATUS_ADDINZIP`), one of them
    with a global comment of 3,000 bytes, one with bytes put before it (a self-extracting archive made with `cat`),
    and to a file that is not one; an archive written after other bytes (`APPEND_STATUS_CREATEAFTER`); archives split
    into disks (`zipOpen3_64`), one with two entries on its first disk and one of 107 disks; part of each entry read,
    with `unzTell64`, `unzEndOfFile`, `unzGetLocalExtrafield`, `unzSeek64` and `unzSetOffset64`; the global comment
    asked for with no buffer and with buffers of 0 and 2 bytes; archives written and read in memory (`ioapi_mem`) and
    through buffered files (`ioapi_buf`); and writes that fail: an archive written through write functions of which
    one call writes nothing, each of its 57 writes in turn, and one of 120 entries, each write of its `zipClose`.

  On Linux (clang 19, kpp 0.2.2125): the same 539 lines from C and kpp, with kpp's debug and release builds.
- Planted bugs, how much of the conversion the harness checks: kpp's
  [tools/ports/plant.py](https://github.com/kovarex/kpp/blob/master/tools/ports/README.md#planted-bugs) changes one
  operator at a time on a line of `src/` that the harness runs (241 such lines here) and runs the harness. Seed 808's
  40 bugs (`python tools/ports/plant.py PORT 40 808`, in kpp's repository): 32 caught, 8 survived; seed 909's: 33
  caught, 7 survived; each built. Their outputs are in `tests/harness/planted/`. 13 of the 15 survivors cannot change
  what minizip does: a comparison whose two sides, when equal, give the same result either way (9, such as
  `if (max_back > file_size) max_back = file_size;` made `>=`), a write or a copy of nothing (2), bzip2's branch, empty
  here (1), and a flush that returns what it was given or never returns (1). The other 2 need archives the harness
  does not make: one past 4 GB, and one of more than 65,535 entries whose end record says 65,535 without Zip64's.
  The harness's later tests (the encrypted and Zip64 inputs, the damaged records, the failing writes, the global
  comment's buffers, ...) were written for the survivors of earlier samples, on other seeds.

Not checked yet: the harness on Windows and FreeBSD.

## Known gaps

- The converter gives a converted C file's `main` C linkage, which kpp refuses for a program's entry: the harness
  takes it out of the converted driver.
- Upstream's own, which the port keeps (the harness shows them, C and kpp alike): minizip writes an archive of
  exactly 65,535 entries without Zip64's end record, and its reader then refuses it (it takes 65,535 entries as the
  sign of one); a split archive's 100th disk is named `NAME.z10`, the 10th's (`ioapi.c` leaves room for two digits),
  and written over it, so an archive of more than 100 disks reads back wrong; and `unzSeek64` compares the position
  asked for, in the entry, with positions in the archive file when it decides whether it has read that data
  already.
- Upstream's too, which the harness stays clear of: a write that fails through `ioapi_buf` is tried again forever
  (its `fflush_buf` loops until every byte is written), so its writes fail only without `ioapi_buf`.

## Licence

`src/` (minizip converted), `include/` and `upstream/` are minizip's, under its licence, zlib's: [LICENSE](LICENSE),
upstream's file. The port's own files, build.kpp, this README, `convert/` and `tests/`, are under the Apache License
2.0 with LLVM exceptions, as kpp is: [LICENSE-kpp](LICENSE-kpp). So the release's licence is `Zlib AND Apache-2.0
WITH LLVM-exception` ([kpp's library-registry.md](https://github.com/kovarex/kpp/blob/master/docs/library-registry.md),
"Licensing"), and neither asks a program built with it to carry a notice.
