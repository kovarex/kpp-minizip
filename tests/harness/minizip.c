/* minizip's differential harness (run.sh): built once with upstream's C minizip and C zlib, and once
   converted to kpp with this port and the zlib port (the scoped library it uses), it must print the
   same bytes. It runs:
   - unzip.h's, zip.h's and ioapi.h's macros, the converted minizip's constants (interface());
   - a zip written with zipOpen64, files stored and deflated at levels 1, 6 and 9 of pseudo-random
     sizes and contents (one empty), with extra fields, comments and a global comment, the bytes
     of the archive printed as its length and CRC; then read back with unzip: every entry's info,
     its data in pieces of pseudo-random sizes checked against what was written, unzLocateFile,
     file positions and the global comment;
   - every zip file the list file names (inputs/: other encoders' archives): each entry's name, sizes,
     method, CRC, and its data read in pieces and checked against that CRC, an encrypted entry's read again with
     its password, with a wrong one and with none;
   - the edge cases (edges()): an archive read again with each byte of its end record, of a central header and of
     a local header changed; 65,535 and 65,536 entries (past 65,535 the end record is Zip64's); entries copied raw
     into another archive; entries added to an archive (APPEND_STATUS_ADDINZIP; also to one whose end record is
     3,000 bytes before its end, to one with bytes put before it, and to a file that is not one) and an archive
     written after other bytes (APPEND_STATUS_CREATEAFTER); archives split into disks (zipOpen3_64), one of them into
     107; part of an entry read, with unzTell64, unzEndOfFile, unzGetLocalExtrafield, unzSeek64 and unzSetOffset64;
     archives written and read in memory (ioapi_mem) and through buffered files (ioapi_buf); and an archive written
     through write functions that fail once, at each of its writes in turn (and one of 120 entries, at each write of
     its zipClose).

     minizip LISTFILE > output.txt (run.sh builds and compares both); its archives are written beside LISTFILE */
#include "unzip.h"
#include "zip.h"
#include "ioapi_buf.h"
#include "ioapi_mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long state = 0x9E3779B97F4A7C15ull;
static unsigned int nextRandom(void)
{
  state ^= state << 13;
  state ^= state >> 7;
  state ^= state << 17;
  return (unsigned int)(state >> 16);
}

/* An entry read in pieces: its CRC, its bytes in *data when data is given (malloc'd), the count. */
static uint32_t readEntry(unzFile zip, const char* password, unsigned char** data, uint64_t* count, int* rc)
{
  unsigned char buffer[70000];
  uint32_t crc = crc32(0, Z_NULL, 0);
  uint64_t total = 0, capacity = 0;
  if (data)
    *data = NULL;
  *rc = password ? unzOpenCurrentFilePassword(zip, password) : unzOpenCurrentFile(zip);
  if (*rc != UNZ_OK)
  {
    *count = 0;
    return 0;
  }
  for (;;)
  {
    uint32_t piece = 1 + nextRandom() % sizeof(buffer);
    int got = unzReadCurrentFile(zip, buffer, piece);
    if (got < 0)
    {
      *rc = got;
      break;
    }
    if (got == 0)
      break;
    crc = crc32(crc, buffer, (uInt)got);
    if (data)
    {
      if (total + got > capacity)
      {
        capacity = (total + got) * 2;
        *data = (unsigned char*)realloc(*data, (size_t)capacity);
      }
      memcpy(*data + total, buffer, got);
    }
    total += got;
  }
  int closed = unzCloseCurrentFile(zip);
  if (*rc == UNZ_OK)
    *rc = closed;
  *count = total;
  return crc;
}

static void writeAndRead(const char* path)
{
  enum { entries = 12 };
  unsigned char* contents[entries];
  uint32_t sizes[entries];
  char names[entries][32];
  zipFile zip = zipOpen64(path, APPEND_STATUS_CREATE);
  if (!zip)
  {
    printf("zipOpen64 failed\n");
    return;
  }
  for (int k = 0; k < entries; ++k)
  {
    sizes[k] = k == 3 ? 0 : 1 + nextRandom() % (k % 4 == 0 ? 300000 : 20000);
    contents[k] = (unsigned char*)malloc(sizes[k] + 1);
    for (uint32_t b = 0; b < sizes[k]; ++b)
      contents[k][b] = (unsigned char)(k % 3 == 0 ? nextRandom() : "entity inserter belt\n"[(b + nextRandom() % 3) % 21]);
    snprintf(names[k], sizeof(names[k]), "dir%d/entry-%d.dat", k % 3, k);
    zip_fileinfo info;
    memset(&info, 0, sizeof(info));
    info.dos_date = 0x5A215C2F + k;
    info.external_fa = 0x20;
    static const int levels[] = {0, 1, 6, 9};
    int level = levels[k % 4];
    char extra[8] = {0x55, 0x54, 4, 0, 1, 2, 3, (char)k};
    int rc = zipOpenNewFileInZip(zip, names[k], &info, extra, sizeof(extra), extra, sizeof(extra), k % 2 ? "an entry's comment" : NULL,
                                 level ? Z_DEFLATED : 0, level);
    uint32_t written = 0;
    while (written < sizes[k])
    {
      uint32_t piece = 1 + nextRandom() % 9000;
      if (piece > sizes[k] - written)
        piece = sizes[k] - written;
      rc |= zipWriteInFileInZip(zip, contents[k] + written, piece);
      written += piece;
    }
    rc |= zipCloseFileInZip(zip);
    if (rc != ZIP_OK)
      printf("writing %s: %d\n", names[k], rc);
  }
  int closed = zipClose(zip, "the archive's comment");

  FILE* f = fopen(path, "rb");
  if (!f)
  {
    printf("written: %s not there\n", path);
    return;
  }
  fseek(f, 0, SEEK_END);
  long length = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char* archive = (unsigned char*)malloc(length);
  fread(archive, 1, length, f);
  fclose(f);
  printf("written: close %d, %ld bytes, crc %08lx\n", closed, length, crc32(0, archive, (uInt)length));
  free(archive);

  unzFile in = unzOpen64(path);
  if (!in)
  {
    printf("unzOpen64 failed\n");
    return;
  }
  unz_global_info64 global;
  unzGetGlobalInfo64(in, &global);
  char comment[64] = "";
  int commentLength = unzGetGlobalComment(in, comment, sizeof(comment));
  printf("read: %llu entries, comment %d \"%s\"\n", (unsigned long long)global.number_entry, commentLength, comment);
  int k = 0;
  unz64_file_pos positions[entries];
  for (int rc = unzGoToFirstFile(in); rc == UNZ_OK; rc = unzGoToNextFile(in), ++k)
  {
    unz_file_info64 info;
    char name[64], entryComment[64];
    unsigned char extra[32];
    unzGetCurrentFileInfo64(in, &info, name, sizeof(name), extra, sizeof(extra), entryComment, sizeof(entryComment));
    if (k < entries)
      unzGetFilePos64(in, &positions[k]);
    unsigned char* data;
    uint64_t count;
    int readRc;
    uint32_t crc = readEntry(in, NULL, &data, &count, &readRc);
    int same = k < entries && count == sizes[k] && (count == 0 || memcmp(data, contents[k], (size_t)count) == 0);
    printf("  %s: method %u, %llu -> %llu, crc %08x %08x, date %08x, extra %u, comment \"%s\", read %d, %s\n", name, info.compression_method,
           (unsigned long long)info.uncompressed_size, (unsigned long long)info.compressed_size, info.crc, crc, info.dos_date,
           info.size_file_extra, info.size_file_comment ? entryComment : "", readRc, same ? "same" : "DIFFERENT");
    free(data);
  }
  int located = unzLocateFile(in, "dir2/entry-5.dat", NULL);
  unz_file_info64 info;
  char name[64];
  unzGetCurrentFileInfo64(in, &info, name, sizeof(name), NULL, 0, NULL, 0);
  int moved = unzGoToFilePos64(in, &positions[1]);
  char second[64];
  unzGetCurrentFileInfo64(in, &info, second, sizeof(second), NULL, 0, NULL, 0);
  printf("locate %d %s, position %d %s, close %d\n", located, name, moved, second, unzClose(in));
  remove(path);
  for (int e = 0; e < entries; ++e)
    free(contents[e]);
}

static void zipFileListed(const char* path)
{
  unzFile in = unzOpen64(path);
  if (!in)
  {
    printf("%s: unzOpen64 failed\n", path);
    return;
  }
  unz_global_info64 global;
  unzGetGlobalInfo64(in, &global);
  printf("%s: %llu entries\n", path, (unsigned long long)global.number_entry);
  for (int rc = unzGoToFirstFile(in); rc == UNZ_OK; rc = unzGoToNextFile(in))
  {
    unz_file_info64 info;
    char name[512];
    unzGetCurrentFileInfo64(in, &info, name, sizeof(name), NULL, 0, NULL, 0);
    uint64_t count;
    int readRc;
    uint32_t crc = readEntry(in, NULL, NULL, &count, &readRc);
    printf("  %s: method %u, %llu -> %llu, crc %08x, read %llu %08x %d%s", name, info.compression_method, (unsigned long long)info.uncompressed_size,
           (unsigned long long)info.compressed_size, info.crc, (unsigned long long)count, crc, readRc, crc == info.crc ? "" : " CRC DIFFERS");
    if (info.flag & 1)
    {
      /* inputs/make.sh's password, then a wrong one */
      static const char* passwords[] = {"kpp-harness", "kpp-harnesz"};
      for (int p = 0; p < 2; ++p)
      {
        crc = readEntry(in, passwords[p], NULL, &count, &readRc);
        printf(", password %d: read %llu %08x %d%s", p, (unsigned long long)count, crc, readRc, crc == info.crc ? "" : " CRC DIFFERS");
      }
    }
    printf("\n");
  }
  unzClose(in);
}

/* The directory the harness writes its archives in: the list file's, else the current one. */
static char directory[4096] = "";

static const char* beside(char* path, size_t size, const char* name)
{
  snprintf(path, size, "%s%s", directory, name);
  return path;
}

/* A file's length and CRC (-1 when it cannot be read). */
static long fileCrc(const char* path, uint32_t* crc)
{
  *crc = 0;
  FILE* f = fopen(path, "rb");
  if (!f)
    return -1;
  unsigned char buffer[8192];
  long length = 0;
  size_t got;
  while ((got = fread(buffer, 1, sizeof(buffer), f)) > 0)
  {
    *crc = (uint32_t)crc32(*crc, buffer, (uInt)got);
    length += (long)got;
  }
  fclose(f);
  return length;
}

/* An entry the edge cases write: its name, size, level (0: stored) and contents (1: words, 0: pseudo-random bytes,
   2: pseudo-random bytes holding an end record's signature at 10; from a generator of their own: the same for the
   same entry wherever it is written). */
typedef struct
{
  const char* name;
  uint32_t size;
  int level;
  int text;
} Entry;

static void fill(unsigned char* data, uint32_t size, unsigned seed, int text)
{
  unsigned long long s = 0x9E3779B97F4A7C15ull ^ (seed * 0x2545F4914F6CDD1Dull);
  for (uint32_t b = 0; b < size; ++b)
  {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    data[b] = text == 1 ? (unsigned char)"inserter belt assembler\n"[(s >> 20) % 24] : (unsigned char)(s >> 24);
  }
  if (text == 2 && size >= 14)
    memcpy(data + 10, "PK\x05\x06", 4);
}

/* entries[0..count) written in pieces, the second with extra fields, each odd one with a comment: the results
   ORed. */
static int writeEntries(zipFile zip, const Entry* entries, int count)
{
  int rc = ZIP_OK;
  for (int k = 0; k < count; ++k)
  {
    unsigned char* data = (unsigned char*)malloc(entries[k].size + 1);
    fill(data, entries[k].size, (unsigned)k + 1, entries[k].text);
    zip_fileinfo info;
    memset(&info, 0, sizeof(info));
    info.dos_date = 0x5A215C2F + (uint32_t)k;
    info.external_fa = 0x20;
    char extra[9] = {0x55, 0x54, 5, 0, 1, 2, 3, 4, (char)k};
    int extras = k == 1 ? (int)sizeof(extra) : 0;
    rc |= zipOpenNewFileInZip(zip, entries[k].name, &info, extras ? extra : NULL, (uint16_t)extras, extras ? extra : NULL, (uint16_t)extras,
                              k % 2 ? "a comment" : NULL, entries[k].level ? Z_DEFLATED : 0, entries[k].level);
    for (uint32_t written = 0; written < entries[k].size;)
    {
      uint32_t piece = 1 + (written * 7 + 1234) % 4000;
      if (piece > entries[k].size - written)
        piece = entries[k].size - written;
      rc |= zipWriteInFileInZip(zip, data + written, piece);
      written += piece;
    }
    rc |= zipCloseFileInZip(zip);
    free(data);
  }
  return rc;
}

/* A name as printed: its bytes outside 32..126 as '?'. */
static const char* printable(char* name)
{
  for (char* c = name; *c; ++c)
    if (*c < 32 || *c > 126)
      *c = '?';
  return name;
}

/* An archive's global info and comment, and each entry's info and data (read in pieces, its CRC), on one line; the
   archive is closed. */
static void listArchive(const char* what, unzFile in)
{
  if (!in)
  {
    printf("%s: open failed\n", what);
    return;
  }
  unz_global_info64 global;
  memset(&global, 0, sizeof(global));
  int g = unzGetGlobalInfo64(in, &global);
  char comment[32] = "";
  int c = unzGetGlobalComment(in, comment, sizeof(comment) - 1);
  printf("%s: %d, %llu entries, disk %u, comment %d \"%s\"", what, g, (unsigned long long)global.number_entry, global.number_disk_with_CD, c,
         c > 0 ? printable(comment) : "");
  int n = 0;
  int rc;
  for (rc = unzGoToFirstFile(in); rc == UNZ_OK && n < 12; rc = unzGoToNextFile(in), ++n)
  {
    unz_file_info64 info;
    memset(&info, 0, sizeof(info));
    char name[64] = "";
    int i = unzGetCurrentFileInfo64(in, &info, name, sizeof(name) - 1, NULL, 0, NULL, 0);
    uint64_t count;
    int readRc;
    uint32_t crc = readEntry(in, NULL, NULL, &count, &readRc);
    printf("; %d %s %u/%u/%u %u %u %u %u %08x %08x %llu %llu %u %u %u %u %u %08x: %d %llu %08x", i, printable(name), info.version, info.version_needed, info.flag,
           info.compression_method, info.dos_date, info.internal_fa, info.external_fa, info.crc, crc, (unsigned long long)info.compressed_size,
           (unsigned long long)info.uncompressed_size, info.size_filename, info.size_file_extra, info.size_file_comment, info.size_file_extra_internal,
           info.disk_num_start, (unsigned)info.disk_offset, readRc, (unsigned long long)count, crc);
  }
  printf("; end %d, close %d\n", rc, unzClose(in));
}

/* An archive written (a stored entry, a deflated one with extra fields and comments), then read again with each
   byte of its end record, of the second entry's central header and of its local header changed: +1, then ^0x80. */
static void damaged(void)
{
  char path[4200];
  beside(path, sizeof(path), "minizip-damaged.zip");
  static const Entry entries[] = {{"stored.txt", 300, 0, 1}, {"deflated.txt", 2000, 6, 1}};
  zipFile zip = zipOpen64(path, APPEND_STATUS_CREATE);
  if (!zip)
  {
    printf("damaged: zipOpen64 failed\n");
    return;
  }
  int rc = writeEntries(zip, entries, 2);
  rc |= zipClose(zip, "global");
  FILE* f = fopen(path, "rb");
  if (!f)
    return;
  static unsigned char archive[8192], copy[8192];
  long length = (long)fread(archive, 1, sizeof(archive), f);
  fclose(f);
  long local = -1, central = -1, end = -1;
  for (long i = 0; i + 4 <= length; ++i)
  {
    if (archive[i] != 'P' || archive[i + 1] != 'K')
      continue;
    if (archive[i + 2] == 3 && archive[i + 3] == 4 && i > 0 && local < 0)
      local = i;
    if (archive[i + 2] == 1 && archive[i + 3] == 2)
      central = i;
    if (archive[i + 2] == 5 && archive[i + 3] == 6)
      end = i;
  }
  printf("damaged: written %d, %ld bytes, crc %08lx, local header at %ld, central at %ld, end at %ld\n", rc, length,
         crc32(0, archive, (uInt)length), local, central, end);
  if (local < 0 || central < 0 || end < 0)
    return;
  struct
  {
    const char* name;
    long start, count;
  } parts[] = {{"local", local, 30 + 12 + 9}, {"central", central, 46 + 12 + 9 + 9}, {"end", end, 22 + 6}};
  for (int part = 0; part < 3; ++part)
    for (long i = 0; i < parts[part].count; ++i)
      for (int pattern = 0; pattern < 2; ++pattern)
      {
        memcpy(copy, archive, (size_t)length);
        unsigned char* b = copy + parts[part].start + i;
        *b = pattern ? (unsigned char)(*b ^ 0x80) : (unsigned char)(*b + 1);
        f = fopen(path, "wb");
        if (!f)
          return;
        fwrite(copy, 1, (size_t)length, f);
        fclose(f);
        char what[64];
        snprintf(what, sizeof(what), "%s %ld %s", parts[part].name, i, pattern ? "^80" : "+1");
        listArchive(what, unzOpen64(path));
      }
  remove(path);
}

/* Archives of 65,535 and 65,536 empty entries: past 65,535 the end record is Zip64's. */
static void manyEntries(void)
{
  char path[4200];
  beside(path, sizeof(path), "minizip-many.zip");
  for (int round = 0; round < 2; ++round)
  {
    uint32_t count = round ? 65536 : 65535;
    zipFile zip = zipOpen64(path, APPEND_STATUS_CREATE);
    if (!zip)
    {
      printf("many: zipOpen64 failed\n");
      return;
    }
    zip_fileinfo info;
    memset(&info, 0, sizeof(info));
    int rc = ZIP_OK;
    for (uint32_t k = 0; k < count; ++k)
    {
      char name[16];
      snprintf(name, sizeof(name), "f%05u", k);
      rc |= zipOpenNewFileInZip(zip, name, &info, NULL, 0, NULL, 0, NULL, 0, 0);
      rc |= zipCloseFileInZip(zip);
    }
    rc |= zipClose(zip, NULL);
    uint32_t fileCrc32;
    long length = fileCrc(path, &fileCrc32);
    printf("%u entries: written %d, %ld bytes, crc %08x", count, rc, length, fileCrc32);
    unzFile in = unzOpen64(path);
    if (!in)
    {
      printf(", unzOpen64 failed\n");
      continue;
    }
    unz_global_info64 global;
    unzGetGlobalInfo64(in, &global);
    uint32_t seen = 0, names = 0;
    int r;
    for (r = unzGoToFirstFile(in); r == UNZ_OK; r = unzGoToNextFile(in), ++seen)
    {
      char name[16] = "";
      unzGetCurrentFileInfo64(in, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0);
      names = (uint32_t)crc32(names, (const Bytef*)name, (uInt)strlen(name));
    }
    int located = unzLocateFile(in, "f65534", NULL);
    printf("; read %llu entries, %u seen (%d), names %08x, locate %d, close %d\n", (unsigned long long)global.number_entry, seen, r, names, located,
           unzClose(in));
  }
  /* one more entry added to the archive of 65,536 (its end record Zip64's) */
  zipFile zip = zipOpen64(path, APPEND_STATUS_ADDINZIP);
  zip_fileinfo info;
  memset(&info, 0, sizeof(info));
  int rc = zip ? zipOpenNewFileInZip(zip, "one more", &info, NULL, 0, NULL, 0, NULL, 0, 0) : -1000;
  rc |= zip ? zipWriteInFileInZip(zip, "one more", 8) : 0;
  rc |= zip ? zipCloseFileInZip(zip) : 0;
  rc |= zip ? zipClose(zip, NULL) : 0;
  unzFile in = unzOpen64(path);
  unz_global_info64 global;
  memset(&global, 0, sizeof(global));
  if (in)
    unzGetGlobalInfo64(in, &global);
  int located = in ? unzLocateFile(in, "one more", NULL) : -1000;
  printf("one more added: %d; %llu entries, locate %d, close %d\n", rc, (unsigned long long)global.number_entry, located, in ? unzClose(in) : -1000);
  remove(path);
}

/* Each entry of an archive copied raw (unzOpenCurrentFile2 and zipOpenNewFileInZip2 with raw set,
   zipCloseFileInZipRaw64) into another, which is then read as usual. */
static void rawCopy(void)
{
  char from[4200], to[4200];
  beside(from, sizeof(from), "minizip-raw-from.zip");
  beside(to, sizeof(to), "minizip-raw-to.zip");
  static const Entry entries[] = {{"a.txt", 9000, 6, 1}, {"b.bin", 3000, 0, 0}, {"c.txt", 40000, 9, 1}, {"d", 0, 1, 1}};
  zipFile zip = zipOpen64(from, APPEND_STATUS_CREATE);
  if (!zip)
  {
    printf("raw: zipOpen64 failed\n");
    return;
  }
  int rc = writeEntries(zip, entries, 4);
  rc |= zipClose(zip, NULL);
  unzFile in = unzOpen64(from);
  zipFile out = zipOpen64(to, APPEND_STATUS_CREATE);
  if (!in || !out)
  {
    printf("raw: open failed\n");
    return;
  }
  for (int r = unzGoToFirstFile(in); r == UNZ_OK; r = unzGoToNextFile(in))
  {
    unz_file_info64 info;
    memset(&info, 0, sizeof(info));
    char name[64] = "";
    unzGetCurrentFileInfo64(in, &info, name, sizeof(name) - 1, NULL, 0, NULL, 0);
    int method = -1, level = -1;
    int opened = unzOpenCurrentFile2(in, &method, &level, 1);
    unsigned char* raw = (unsigned char*)malloc((size_t)info.compressed_size + 1);
    uint64_t got = 0;
    for (;;)
    {
      uint32_t piece = 1 + nextRandom() % 3000;
      int n = unzReadCurrentFile(in, raw + got, piece < info.compressed_size + 1 - got ? piece : (uint32_t)(info.compressed_size + 1 - got));
      if (n <= 0)
        break;
      got += (uint64_t)n;
    }
    int closed = unzCloseCurrentFile(in);
    zip_fileinfo zi;
    memset(&zi, 0, sizeof(zi));
    zi.dos_date = info.dos_date;
    int written = zipOpenNewFileInZip2(out, name, &zi, NULL, 0, NULL, 0, NULL, (uint16_t)method, level, 1);
    written |= zipWriteInFileInZip(out, raw, (uint32_t)got);
    written |= zipCloseFileInZipRaw64(out, info.uncompressed_size, info.crc);
    printf("raw %s: open %d, method %d, level %d, %llu of %llu bytes, close %d, written %d\n", name, opened, method, level, (unsigned long long)got,
           (unsigned long long)info.compressed_size, closed, written);
    free(raw);
  }
  unzClose(in);
  int closed = zipClose(out, "copied raw");
  uint32_t crc;
  long length = fileCrc(to, &crc);
  printf("raw: written %d, close %d, %ld bytes, crc %08x\n", rc, closed, length, crc);
  listArchive("raw copy", unzOpen64(to));
  remove(from);
  remove(to);
}

/* An archive written with two entries (the second's bytes holding an end record's signature), then two more added
   (APPEND_STATUS_ADDINZIP); one with a global comment of 3,000 bytes, added to; a file that is not an archive, opened
   to add to and to read; one written after other bytes (APPEND_STATUS_CREATEAFTER, as a self-extracting archive
   is); and one with bytes put before it, its offsets not moved, read and added to. */
static void appended(void)
{
  char path[4200];
  beside(path, sizeof(path), "minizip-appended.zip");
  static const Entry first[] = {{"one.txt", 1500, 6, 1}, {"two.bin", 700, 0, 2}};
  static const Entry second[] = {{"three.txt", 2500, 9, 1}, {"four.bin", 0, 1, 0}};
  zipFile zip = zipOpen64(path, APPEND_STATUS_CREATE);
  int rc = zip ? writeEntries(zip, first, 2) : -1000;
  rc |= zip ? zipClose(zip, "the first comment") : 0;
  zip = zipOpen64(path, APPEND_STATUS_ADDINZIP);
  rc |= zip ? writeEntries(zip, second, 2) : -2000;
  rc |= zip ? zipClose(zip, NULL) : 0;
  uint32_t crc;
  long length = fileCrc(path, &crc);
  printf("added: written %d, %ld bytes, crc %08x\n", rc, length, crc);
  listArchive("added", unzOpen64(path));
  /* a global comment of 3,000 bytes: the end record is not in the last 1,028 bytes, which zip and unzip search first */
  char comment[3001];
  for (int b = 0; b < 3000; ++b)
    comment[b] = "inserter belt assembler "[b % 24];
  comment[3000] = 0;
  zip = zipOpen64(path, APPEND_STATUS_CREATE);
  rc = zip ? writeEntries(zip, first, 1) : -1000;
  rc |= zip ? zipClose(zip, comment) : 0;
  zip = zipOpen64(path, APPEND_STATUS_ADDINZIP);
  rc |= zip ? writeEntries(zip, second, 1) : -2000;
  rc |= zip ? zipClose(zip, NULL) : 0;
  length = fileCrc(path, &crc);
  printf("long comment: written %d, %ld bytes, crc %08x\n", rc, length, crc);
  listArchive("long comment", unzOpen64(path));
  FILE* f = fopen(path, "wb");
  if (!f)
    return;
  for (int line = 0; line < 50; ++line)
    fprintf(f, "#!/bin/sh: line %02d of what comes first\n", line);
  fclose(f);
  /* those 1,950 bytes, which hold no end record, opened to add to and to read */
  zip = zipOpen64(path, APPEND_STATUS_ADDINZIP);
  printf("not an archive: opened to add to %d\n", zip != NULL);
  if (zip)
    zipClose(zip, NULL);
  length = fileCrc(path, &crc);
  printf("not an archive: %ld bytes, crc %08x\n", length, crc);
  listArchive("not an archive", unzOpen64(path));
  f = fopen(path, "wb");
  if (!f)
    return;
  for (int line = 0; line < 50; ++line)
    fprintf(f, "#!/bin/sh: line %02d of what comes first\n", line);
  fclose(f);
  zip = zipOpen64(path, APPEND_STATUS_CREATEAFTER);
  rc = zip ? writeEntries(zip, first, 2) : -1000;
  rc |= zip ? zipClose(zip, "after other bytes") : 0;
  length = fileCrc(path, &crc);
  printf("after: written %d, %ld bytes, crc %08x\n", rc, length, crc);
  listArchive("after", unzOpen64(path));
  /* an archive with those bytes put before it and its offsets not moved (a self-extracting archive made with cat):
     read, then added to */
  zip = zipOpen64(path, APPEND_STATUS_CREATE);
  rc = zip ? writeEntries(zip, first, 2) : -1000;
  rc |= zip ? zipClose(zip, "with bytes before it") : 0;
  length = fileCrc(path, &crc);
  unsigned char* archive = (unsigned char*)malloc(length > 0 ? (size_t)length : 1);
  f = fopen(path, "rb");
  size_t got = f && length > 0 ? fread(archive, 1, (size_t)length, f) : 0;
  if (f)
    fclose(f);
  f = fopen(path, "wb");
  if (!f)
  {
    free(archive);
    return;
  }
  for (int line = 0; line < 50; ++line)
    fprintf(f, "#!/bin/sh: line %02d of what comes first\n", line);
  fwrite(archive, 1, got, f);
  fclose(f);
  free(archive);
  length = fileCrc(path, &crc);
  printf("prefixed: written %d, %ld bytes, crc %08x\n", rc, length, crc);
  listArchive("prefixed", unzOpen64(path));
  zip = zipOpen64(path, APPEND_STATUS_ADDINZIP);
  rc = zip ? writeEntries(zip, second, 2) : -2000;
  rc |= zip ? zipClose(zip, NULL) : 0;
  length = fileCrc(path, &crc);
  printf("prefixed, added: written %d, %ld bytes, crc %08x\n", rc, length, crc);
  listArchive("prefixed, added", unzOpen64(path));
  remove(path);
}

/* An archive split into disks (zipOpen3_64; its disks NAME.z01, NAME.z02, ... beside it), read back: entries[0..count)
   on disks of diskSize bytes, their files looked for to NAME.z(maxDisk). */
static void splitArchive(const char* what, const Entry* entries, int count, uint64_t diskSize, int maxDisk)
{
  char path[4200];
  beside(path, sizeof(path), "minizip-split.zip");
  zipFile zip = zipOpen3_64(path, APPEND_STATUS_CREATE, diskSize, NULL, NULL);
  if (!zip)
  {
    printf("%s: zipOpen3_64 failed\n", what);
    return;
  }
  int rc = writeEntries(zip, entries, count);
  rc |= zipClose(zip, "split");
  uint32_t crc;
  long length = fileCrc(path, &crc);
  printf("%s: written %d, %ld bytes, crc %08x", what, rc, length, crc);
  char disk[4200];
  size_t dot = strlen(path) - 4;
  int found = 0;
  uint32_t all = 0;
  for (int d = 1; d <= maxDisk; ++d)
  {
    snprintf(disk, sizeof(disk), "%.*s.z%02d", (int)dot, path, d);
    length = fileCrc(disk, &crc);
    if (length < 0)
      break;
    ++found;
    if (maxDisk < 20)
      printf("; disk %d: %ld bytes, crc %08x", d, length, crc);
    all = (uint32_t)crc32(all, (const unsigned char*)&crc, 4);
  }
  printf("; %d disks before the last, their CRCs' crc %08x\n", found, all);
  listArchive(what, unzOpen64(path));
  for (int d = 1; d <= maxDisk; ++d)
  {
    snprintf(disk, sizeof(disk), "%.*s.z%02d", (int)dot, path, d);
    remove(disk);
  }
  remove(path);
}

/* Archives split into disks of 20,000 bytes: two entries on the first disk, then entries across disks; and one of 107
   disks, past the 99 that the two digits of NAME.z01 name (minizip names the 100th NAME.z10, the 10th's name, and
   writes over that disk). */
static void split(void)
{
  static const Entry entries[] = {{"first.txt", 500, 6, 1},  {"random.bin", 30000, 0, 0}, {"text.txt", 50000, 6, 1},
                                  {"small.txt", 1000, 0, 1}, {"more.bin", 12000, 1, 0}};
  splitArchive("split", entries, 5, 20000, 19);
  static const Entry large[] = {{"large.bin", 2100000, 0, 0}};
  splitArchive("split into 107 disks", large, 1, 20000, 120);
}

/* Part of each entry read: unzTell64, unzEndOfFile, unzGetLocalExtrafield, unzSeek64 (stored entries only) and
   unzCloseCurrentFile with the entry's CRC not checked; names and comments read with too little room for the name, or
   none; a read of UINT_MAX bytes; seeks in a stored entry larger than what unzip reads at a time; then unzGetOffset64
   and unzSetOffset64. */
static void positions(void)
{
  char path[4200];
  beside(path, sizeof(path), "minizip-positions.zip");
  static const Entry entries[] = {{"a.txt", 10000, 0, 1}, {"b.txt", 30000, 6, 1}, {"c.bin", 5000, 9, 0}, {"d.bin", 4000, 0, 0},
                                  {"e.bin", 200000, 0, 0}};
  zipFile zip = zipOpen64(path, APPEND_STATUS_CREATE);
  if (!zip)
  {
    printf("positions: zipOpen64 failed\n");
    return;
  }
  int rc = writeEntries(zip, entries, 5);
  rc |= zipClose(zip, NULL);
  unzFile in = unzOpen64(path);
  if (!in)
  {
    printf("positions: written %d, unzOpen64 failed\n", rc);
    return;
  }
  int64_t offsets[4] = {0, 0, 0, 0};
  int k = 0;
  for (int r = unzGoToFirstFile(in); r == UNZ_OK && k < 4; r = unzGoToNextFile(in), ++k)
  {
    offsets[k] = unzGetOffset64(in);
    int opened = unzOpenCurrentFile(in);
    static unsigned char buffer[3000];
    int got = unzReadCurrentFile(in, buffer, 1234);
    uint32_t crc = (uint32_t)crc32(0, buffer, got > 0 ? (uInt)got : 0);
    int64_t tell = unzTell64(in);
    int eof = unzEndOfFile(in);
    int extraSize = unzGetLocalExtrafield(in, NULL, 0);
    unsigned char extra[16];
    memset(extra, 0, sizeof(extra));
    int extraGot = unzGetLocalExtrafield(in, extra, 4);
    int seek = unzSeek64(in, 100, SEEK_SET);
    int again = unzReadCurrentFile(in, buffer, 50);
    uint32_t crcAgain = (uint32_t)crc32(0, buffer, again > 0 ? (uInt)again : 0);
    int seekEnd = unzSeek64(in, 0, SEEK_END);
    int64_t tellEnd = unzTell64(in);
    int eofEnd = unzEndOfFile(in);
    int closed = unzCloseCurrentFile(in);
    printf("part %d: open %d, read %d %08x, tell %lld, eof %d, local extra %d %d %02x%02x%02x%02x, seek %d, read %d %08x, seek to the end %d, tell %lld, "
           "eof %d, close %d\n", k, opened, got, crc, (long long)tell, eof, extraSize, extraGot, extra[0], extra[1], extra[2], extra[3], seek, again,
           crcAgain, seekEnd, (long long)tellEnd, eofEnd, closed);
  }
  /* the names and comments with too little room for the names, or none */
  k = 0;
  for (int r = unzGoToFirstFile(in); r == UNZ_OK; r = unzGoToNextFile(in), ++k)
  {
    char name[4] = "", comment[32] = "", noName[32] = "";
    int small = unzGetCurrentFileInfo64(in, NULL, name, 3, NULL, 0, comment, sizeof(comment) - 1);
    int none = unzGetCurrentFileInfo64(in, NULL, NULL, 0, NULL, 0, noName, sizeof(noName) - 1);
    printf("entry %d's comment: name in 3 bytes %d \"%s\" \"%s\", no name %d \"%s\"\n", k, small, printable(name), printable(comment), none,
           printable(noName));
  }
  /* a read of UINT_MAX bytes into a buffer the entry fits in; a stored read of 100 bytes leaving the byte after them
     alone; seeks outside the 64 KB unzip reads at a time */
  {
    static unsigned char whole[40000];
    int located = unzLocateFile(in, "b.txt", NULL);
    int opened = unzOpenCurrentFile(in);
    int got = unzReadCurrentFile(in, whole, 0xFFFFFFFFu);
    int closed = unzCloseCurrentFile(in);
    printf("a read of UINT_MAX bytes: %d %d %d %08lx, close %d\n", located, opened, got, got > 0 ? crc32(0, whole, (uInt)got) : 0, closed);
    located = unzLocateFile(in, "e.bin", NULL);
    opened = unzOpenCurrentFile(in);
    memset(whole, 0xA5, 200);
    got = unzReadCurrentFile(in, whole, 100);
    printf("a stored read of 100: %d %d %d %08lx, the byte after %02x", located, opened, got, crc32(0, whole, 100), whole[100]);
    got = unzReadCurrentFile(in, whole, 900);
    int far = unzSeek64(in, 150000, SEEK_SET);
    int farGot = unzReadCurrentFile(in, whole, 50);
    uint32_t farCrc = (uint32_t)crc32(0, whole, farGot > 0 ? (uInt)farGot : 0);
    int64_t farTell = unzTell64(in);
    int back = unzSeek64(in, 10, SEEK_SET);
    int backGot = unzReadCurrentFile(in, whole, 50);
    uint32_t backCrc = (uint32_t)crc32(0, whole, backGot > 0 ? (uInt)backGot : 0);
    printf("; seek to 150000 %d, read %d %08x, tell %lld; seek to 10 %d, read %d %08x, close %d\n", far, farGot, farCrc, (long long)farTell, back,
           backGot, backCrc, unzCloseCurrentFile(in));
  }
  int set = unzSetOffset64(in, (uint64_t)offsets[2]);
  char name[64] = "";
  unzGetCurrentFileInfo64(in, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0);
  int next = unzGoToNextFile(in);
  char after[64] = "";
  unzGetCurrentFileInfo64(in, NULL, after, sizeof(after) - 1, NULL, 0, NULL, 0);
  printf("offsets %lld %lld %lld %lld, set %d %s, next %d %s, close %d\n", (long long)offsets[0], (long long)offsets[1], (long long)offsets[2],
         (long long)offsets[3], set, name, next, after, unzClose(in));
  remove(path);
}

/* Archives written and read in memory (ioapi_mem: a buffer that grows) and through buffered files (ioapi_buf: written
   with its 64-bit functions, read with its 32-bit ones). */
static void otherIo(void)
{
  static const Entry entries[] = {{"memory.txt", 150000, 6, 1}, {"memory.bin", 9000, 0, 0}, {"empty", 0, 0, 0}};
  ourmemory_t memory;
  memset(&memory, 0, sizeof(memory));
  memory.grow = 1;
  zlib_filefunc_def functions;
  fill_memory_filefunc(&functions, &memory);
  zipFile zip = zipOpen2("in memory", APPEND_STATUS_CREATE, NULL, &functions);
  int rc = zip ? writeEntries(zip, entries, 3) : -1000;
  rc |= zip ? zipClose(zip, "in memory") : 0;
  printf("memory: written %d, %u bytes (buffer %u), crc %08lx\n", rc, memory.limit, memory.size,
         memory.base ? crc32(0, (const Bytef*)memory.base, memory.limit) : 0);
  ourmemory_t reading;
  memset(&reading, 0, sizeof(reading));
  reading.base = memory.base;
  reading.size = memory.limit;
  zlib_filefunc_def readFunctions;
  fill_memory_filefunc(&readFunctions, &reading);
  listArchive("memory", unzOpen2("in memory", &readFunctions));
  free(memory.base);

  char path[4200];
  beside(path, sizeof(path), "minizip-buffered.zip");
  ourbuffer_t buffered;
  memset(&buffered, 0, sizeof(buffered));
  fill_fopen64_filefunc(&buffered.filefunc64);
  zlib_filefunc64_def functions64;
  fill_buffer_filefunc64(&functions64, &buffered);
  zip = zipOpen2_64(path, APPEND_STATUS_CREATE, NULL, &functions64);
  rc = zip ? writeEntries(zip, entries, 3) : -1000;
  rc |= zip ? zipClose(zip, "buffered") : 0;
  uint32_t crc;
  long length = fileCrc(path, &crc);
  printf("buffered: written %d, %ld bytes, crc %08x\n", rc, length, crc);
  ourbuffer_t buffered32;
  memset(&buffered32, 0, sizeof(buffered32));
  fill_fopen_filefunc(&buffered32.filefunc);
  zlib_filefunc_def functions32;
  fill_buffer_filefunc(&functions32, &buffered32);
  listArchive("buffered", unzOpen2(path, &functions32));
  remove(path);
}

/* Writes that fail once: an archive of three entries and a global comment written in memory through write functions
   of which the Nth call writes nothing and says so (as a full disk would, once), for each N from 1 to the number of
   writes the archive takes: zipOpen2's result, each entry's zipOpenNewFileInZip, zipWriteInFileInZip (its pieces'
   results ORed) and zipCloseFileInZip, zipClose's, and the bytes in memory, their count and CRC; the calls go on after
   a failure, as a program that ignores one would. (Through ioapi_buf a write that writes nothing is retried forever:
   its fflush_buf loops until every byte is written.) Then the archive without failures read back, its global comment
   asked for with no buffer, with one of 0 bytes and one of 2. */
static write_file_func memoryWrite;
static int writeCalls = 0, failingCall = 0;

static uint32_t ZCALLBACK failingWrite(voidpf opaque, voidpf stream, const void* buf, uint32_t size)
{
  if (++writeCalls == failingCall)
    return 0;
  return memoryWrite(opaque, stream, buf, size);
}

static void failingWrites(void)
{
  static const Entry entries[] = {{"failing.txt", 30000, 6, 1}, {"failing.bin", 5000, 0, 0}, {"failing.empty", 0, 0, 0}};
  int writes = 0;
  for (failingCall = 0; failingCall <= writes; ++failingCall)
  {
    ourmemory_t memory;
    memset(&memory, 0, sizeof(memory));
    memory.grow = 1;
    zlib_filefunc_def functions;
    fill_memory_filefunc(&functions, &memory);
    memoryWrite = functions.zwrite_file;
    functions.zwrite_file = failingWrite;
    writeCalls = 0;
    zipFile zip = zipOpen2("failing", APPEND_STATUS_CREATE, NULL, &functions);
    char results[200];
    int n = snprintf(results, sizeof(results), "%d", zip != NULL);
    for (int k = 0; k < 3 && zip; ++k)
    {
      unsigned char* data = (unsigned char*)malloc(entries[k].size + 1);
      fill(data, entries[k].size, (unsigned)k + 7, entries[k].text);
      zip_fileinfo info;
      memset(&info, 0, sizeof(info));
      info.dos_date = 0x5A215C2F;
      int opened = zipOpenNewFileInZip(zip, entries[k].name, &info, NULL, 0, NULL, 0, k == 0 ? "the first" : NULL,
                                       entries[k].level ? Z_DEFLATED : 0, entries[k].level);
      int wrote = 0;
      for (uint32_t written = 0; written < entries[k].size; written += 7000)
        wrote |= zipWriteInFileInZip(zip, data + written, entries[k].size - written < 7000 ? entries[k].size - written : 7000);
      int closed = zipCloseFileInZip(zip);
      n += snprintf(results + n, sizeof(results) - (size_t)n, ", %d %d %d", opened, wrote, closed);
      free(data);
    }
    int closed = zip ? zipClose(zip, "failing writes") : -1000;
    if (failingCall == 0)
    {
      writes = writeCalls;
      printf("failing writes: the archive takes %d writes\n", writes);
    }
    printf("failing write %d: %s, close %d, %u bytes, crc %08lx\n", failingCall, results, closed, memory.limit,
           memory.base ? crc32(0, (const Bytef*)memory.base, memory.limit) : 0);
    if (failingCall == 0)
    {
      ourmemory_t reading;
      memset(&reading, 0, sizeof(reading));
      reading.base = memory.base;
      reading.size = memory.limit;
      zlib_filefunc_def readFunctions;
      fill_memory_filefunc(&readFunctions, &reading);
      unzFile in = unzOpen2("failing", &readFunctions);
      char zeroRoom[4] = "xyz", twoRoom[4] = "xyz";
      int length = in ? unzGetGlobalComment(in, NULL, 0) : -1000;
      int zero = in ? unzGetGlobalComment(in, zeroRoom, 0) : -1000;
      int got = in ? unzGetGlobalComment(in, twoRoom, 2) : -1000;
      printf("global comment: %d with no buffer, %d \"%s\" with 0 bytes, %d \"%s\" with 2\n", length, zero, zeroRoom, got, twoRoom);
      listArchive("failing writes, none failing", in);
    }
    free(memory.base);
  }
  failingCall = 0;
}

/* Writes that fail once in zipClose, at each of its writes in turn, of an archive of 120 small stored entries, whose
   central directory takes three of zip.c's blocks of 4,080 bytes: zipClose's result and the bytes in memory. */
static void failingClose(void)
{
  int before = 0, total = 0;
  for (int round = 0; round == 0 || before + round <= total; ++round)
  {
    failingCall = round == 0 ? 0 : before + round;
    ourmemory_t memory;
    memset(&memory, 0, sizeof(memory));
    memory.grow = 1;
    zlib_filefunc_def functions;
    fill_memory_filefunc(&functions, &memory);
    memoryWrite = functions.zwrite_file;
    functions.zwrite_file = failingWrite;
    writeCalls = 0;
    zipFile zip = zipOpen2("failing close", APPEND_STATUS_CREATE, NULL, &functions);
    for (int k = 0; k < 120 && zip; ++k)
    {
      char name[40];
      snprintf(name, sizeof(name), "directory/entry-%03d.txt", k);
      zip_fileinfo info;
      memset(&info, 0, sizeof(info));
      zipOpenNewFileInZip(zip, name, &info, NULL, 0, NULL, 0, NULL, 0, 0);
      zipWriteInFileInZip(zip, name, (uint32_t)strlen(name));
      zipCloseFileInZip(zip);
    }
    if (round == 0)
      before = writeCalls;
    int closed = zip ? zipClose(zip, "120 entries") : -1000;
    if (round == 0)
    {
      total = writeCalls;
      printf("failing writes in zipClose: %d writes before it, %d in it\n", before, total - before);
    }
    printf("failing write %d in zipClose: close %d, %u bytes, crc %08lx\n", failingCall, closed, memory.limit,
           memory.base ? crc32(0, (const Bytef*)memory.base, memory.limit) : 0);
    free(memory.base);
  }
  failingCall = 0;
}

static void edges(void)
{
  damaged();
  manyEntries();
  rawCopy();
  appended();
  split();
  positions();
  otherIo();
  failingWrites();
  failingClose();
}

/* unzip.h's, zip.h's and ioapi.h's macros, which the converted minizip has as constants of its scope
   (design.md 16): each constant's value, size and signedness. */
static void constant(const char* name, long long value, size_t size, int isSigned)
{
  printf("%s = %lld, %u bytes, %s\n", name, value, (unsigned)size, isSigned ? "signed" : "unsigned");
}

static void interface(void)
{
  constant("UNZ_OK", (long long)UNZ_OK, sizeof(UNZ_OK), UNZ_OK * 0 - 1 < 0);
  constant("UNZ_END_OF_LIST_OF_FILE", (long long)UNZ_END_OF_LIST_OF_FILE, sizeof(UNZ_END_OF_LIST_OF_FILE), UNZ_END_OF_LIST_OF_FILE * 0 - 1 < 0);
  constant("UNZ_ERRNO", (long long)UNZ_ERRNO, sizeof(UNZ_ERRNO), UNZ_ERRNO * 0 - 1 < 0);
  constant("UNZ_EOF", (long long)UNZ_EOF, sizeof(UNZ_EOF), UNZ_EOF * 0 - 1 < 0);
  constant("UNZ_PARAMERROR", (long long)UNZ_PARAMERROR, sizeof(UNZ_PARAMERROR), UNZ_PARAMERROR * 0 - 1 < 0);
  constant("UNZ_BADZIPFILE", (long long)UNZ_BADZIPFILE, sizeof(UNZ_BADZIPFILE), UNZ_BADZIPFILE * 0 - 1 < 0);
  constant("UNZ_INTERNALERROR", (long long)UNZ_INTERNALERROR, sizeof(UNZ_INTERNALERROR), UNZ_INTERNALERROR * 0 - 1 < 0);
  constant("UNZ_CRCERROR", (long long)UNZ_CRCERROR, sizeof(UNZ_CRCERROR), UNZ_CRCERROR * 0 - 1 < 0);
  constant("UNZ_BADPASSWORD", (long long)UNZ_BADPASSWORD, sizeof(UNZ_BADPASSWORD), UNZ_BADPASSWORD * 0 - 1 < 0);
  constant("Z_BZIP2ED", (long long)Z_BZIP2ED, sizeof(Z_BZIP2ED), Z_BZIP2ED * 0 - 1 < 0);
  constant("ZIP_OK", (long long)ZIP_OK, sizeof(ZIP_OK), ZIP_OK * 0 - 1 < 0);
  constant("ZIP_EOF", (long long)ZIP_EOF, sizeof(ZIP_EOF), ZIP_EOF * 0 - 1 < 0);
  constant("ZIP_ERRNO", (long long)ZIP_ERRNO, sizeof(ZIP_ERRNO), ZIP_ERRNO * 0 - 1 < 0);
  constant("ZIP_PARAMERROR", (long long)ZIP_PARAMERROR, sizeof(ZIP_PARAMERROR), ZIP_PARAMERROR * 0 - 1 < 0);
  constant("ZIP_BADZIPFILE", (long long)ZIP_BADZIPFILE, sizeof(ZIP_BADZIPFILE), ZIP_BADZIPFILE * 0 - 1 < 0);
  constant("ZIP_INTERNALERROR", (long long)ZIP_INTERNALERROR, sizeof(ZIP_INTERNALERROR), ZIP_INTERNALERROR * 0 - 1 < 0);
  constant("DEF_MEM_LEVEL", (long long)DEF_MEM_LEVEL, sizeof(DEF_MEM_LEVEL), DEF_MEM_LEVEL * 0 - 1 < 0);
  constant("APPEND_STATUS_CREATE", (long long)APPEND_STATUS_CREATE, sizeof(APPEND_STATUS_CREATE), APPEND_STATUS_CREATE * 0 - 1 < 0);
  constant("APPEND_STATUS_CREATEAFTER", (long long)APPEND_STATUS_CREATEAFTER, sizeof(APPEND_STATUS_CREATEAFTER), APPEND_STATUS_CREATEAFTER * 0 - 1 < 0);
  constant("APPEND_STATUS_ADDINZIP", (long long)APPEND_STATUS_ADDINZIP, sizeof(APPEND_STATUS_ADDINZIP), APPEND_STATUS_ADDINZIP * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_SEEK_CUR", (long long)ZLIB_FILEFUNC_SEEK_CUR, sizeof(ZLIB_FILEFUNC_SEEK_CUR), ZLIB_FILEFUNC_SEEK_CUR * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_SEEK_END", (long long)ZLIB_FILEFUNC_SEEK_END, sizeof(ZLIB_FILEFUNC_SEEK_END), ZLIB_FILEFUNC_SEEK_END * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_SEEK_SET", (long long)ZLIB_FILEFUNC_SEEK_SET, sizeof(ZLIB_FILEFUNC_SEEK_SET), ZLIB_FILEFUNC_SEEK_SET * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_MODE_READ", (long long)ZLIB_FILEFUNC_MODE_READ, sizeof(ZLIB_FILEFUNC_MODE_READ), ZLIB_FILEFUNC_MODE_READ * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_MODE_WRITE", (long long)ZLIB_FILEFUNC_MODE_WRITE, sizeof(ZLIB_FILEFUNC_MODE_WRITE), ZLIB_FILEFUNC_MODE_WRITE * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_MODE_READWRITEFILTER", (long long)ZLIB_FILEFUNC_MODE_READWRITEFILTER, sizeof(ZLIB_FILEFUNC_MODE_READWRITEFILTER), ZLIB_FILEFUNC_MODE_READWRITEFILTER * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_MODE_EXISTING", (long long)ZLIB_FILEFUNC_MODE_EXISTING, sizeof(ZLIB_FILEFUNC_MODE_EXISTING), ZLIB_FILEFUNC_MODE_EXISTING * 0 - 1 < 0);
  constant("ZLIB_FILEFUNC_MODE_CREATE", (long long)ZLIB_FILEFUNC_MODE_CREATE, sizeof(ZLIB_FILEFUNC_MODE_CREATE), ZLIB_FILEFUNC_MODE_CREATE * 0 - 1 < 0);
}

int main(int argc, char** argv)
{
  interface();
  if (argc >= 2)
  {
    snprintf(directory, sizeof(directory), "%s", argv[1]);
    char* slash = strrchr(directory, '/');
    if (!slash || strrchr(directory, '\\') > slash)
      slash = strrchr(directory, '\\');
    *(slash ? slash + 1 : directory) = 0;
  }
  char path[4200];
  beside(path, sizeof(path), "minizip-harness.zip");
  for (int round = 0; round < 3; ++round)
    writeAndRead(path);
  edges();
  if (argc < 2)
    return 0;
  FILE* list = fopen(argv[1], "r");
  if (!list)
  {
    printf("cannot open %s\n", argv[1]);
    return 1;
  }
  char line[4096];
  while (fgets(line, sizeof(line), list))
  {
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
      line[--n] = 0;
    if (n > 0)
      zipFileListed(line);
  }
  fclose(list);
  return 0;
}
