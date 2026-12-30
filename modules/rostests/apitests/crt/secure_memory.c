/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure memory copy functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>

typedef int (CDECL *MEMFN)(void *, size_t, const void *, size_t);
static MEMFN pmemcpy_s, pmemmove_s;

enum
{
    BYTES_UNCHANGED,
    BYTES_COPY3,
    BYTES_COPY8,
    BYTES_ZERO_DEST
};

typedef struct _MEM_ROW {
    const char *Name;
    int Move;
    int NullDest;
    size_t Size;
    int NullSrc;
    size_t Count;
    int Status;
    int Error;
    int Bytes;
} MEM_ROW;

static const MEM_ROW Rows[] =
{
    { "copy-basic", 0, 0, 8, 0, 3, 0, 7, BYTES_COPY3 },
    { "copy-exact", 0, 0, 8, 0, 8, 0, 7, BYTES_COPY8 },
    { "copy-range", 0, 0, 8, 0, 9, ERANGE, ERANGE, BYTES_ZERO_DEST },
    { "copy-small", 0, 0, 4, 0, 5, ERANGE, ERANGE, BYTES_ZERO_DEST },
    { "copy-nullsrc", 0, 0, 8, 1, 4, EINVAL, EINVAL, BYTES_ZERO_DEST },
    { "copy-nulldest", 0, 1, 8, 0, 4, EINVAL, EINVAL, BYTES_UNCHANGED },
    { "copy-nulldest-count0", 0, 1, 8, 0, 0, 0, 7, BYTES_UNCHANGED },
    { "copy-nullboth-count0", 0, 1, 8, 1, 0, 0, 7, BYTES_UNCHANGED },
    { "copy-size0-count0", 0, 0, 0, 0, 0, 0, 7, BYTES_UNCHANGED },
    { "copy-size0-count1", 0, 0, 0, 0, 1, ERANGE, ERANGE, BYTES_UNCHANGED },
    { "copy-nullsrc-count0", 0, 0, 8, 1, 0, 0, 7, BYTES_UNCHANGED },
    { "copy-nullsrc-size0", 0, 0, 0, 1, 1, EINVAL, EINVAL, BYTES_UNCHANGED },
    { "copy-nullsrc-small", 0, 0, 4, 1, 5, EINVAL, EINVAL, BYTES_ZERO_DEST },
    { "move-basic", 1, 0, 8, 0, 3, 0, 7, BYTES_COPY3 },
    { "move-exact", 1, 0, 8, 0, 8, 0, 7, BYTES_COPY8 },
    { "move-range", 1, 0, 8, 0, 9, ERANGE, ERANGE, BYTES_UNCHANGED },
    { "move-small", 1, 0, 4, 0, 5, ERANGE, ERANGE, BYTES_UNCHANGED },
    { "move-nullsrc", 1, 0, 8, 1, 4, EINVAL, EINVAL, BYTES_UNCHANGED },
    { "move-nulldest", 1, 1, 8, 0, 4, EINVAL, EINVAL, BYTES_UNCHANGED },
    { "move-nulldest-count0", 1, 1, 8, 0, 0, 0, 7, BYTES_UNCHANGED },
    { "move-nullboth-count0", 1, 1, 8, 1, 0, 0, 7, BYTES_UNCHANGED },
    { "move-size0-count0", 1, 0, 0, 0, 0, 0, 7, BYTES_UNCHANGED },
    { "move-size0-count1", 1, 0, 0, 0, 1, ERANGE, ERANGE, BYTES_UNCHANGED },
    { "move-nullsrc-count0", 1, 0, 8, 1, 0, 0, 7, BYTES_UNCHANGED },
    { "move-nullsrc-size0", 1, 0, 0, 1, 1, EINVAL, EINVAL, BYTES_UNCHANGED },
    { "move-nullsrc-small", 1, 0, 4, 1, 5, EINVAL, EINVAL, BYTES_UNCHANGED },
};

static void expected_bytes(unsigned char Expected[12], int Mode, size_t Size)
{
    memset(Expected, 0x55, 12);
    if (Mode == BYTES_UNCHANGED)
        return;
    if (Mode == BYTES_ZERO_DEST)
    {
        if (Size > 12)
            Size = 12;
        memset(Expected, 0, Size);
        return;
    }
    memcpy(Expected, "abc", 3);
    if (Mode == BYTES_COPY8)
        memcpy(Expected + 3, "defgh", 5);
}

static void check_bytes(const char *Name, const char *Buffer, int Mode, size_t Size)
{
    unsigned char Expected[12];

    expected_bytes(Expected, Mode, Size);
    ok(memcmp(Buffer, Expected, 12) == 0,
       "%s bytes got=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x expected=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n",
       Name,
       (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2], (unsigned char)Buffer[3],
       (unsigned char)Buffer[4], (unsigned char)Buffer[5], (unsigned char)Buffer[6], (unsigned char)Buffer[7],
       Expected[0], Expected[1], Expected[2], Expected[3], Expected[4], Expected[5], Expected[6], Expected[7]);
}

static void check_row(const MEM_ROW *Row)
{
    char Buffer[12];
    char Source[12];
    MEMFN Fn = Row->Move ? pmemmove_s : pmemcpy_s;
    int Status;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    memcpy(Source, "abcdefghijkl", sizeof(Source));
    errno = 7;
    Status = Fn(Row->NullDest ? NULL : Buffer, Row->Size,
                Row->NullSrc ? NULL : Source, Row->Count);
    Error = errno;
    ok(Status == Row->Status, "%s status %d expected %d\n", Row->Name, Status, Row->Status);
    ok(Error == Row->Error, "%s errno %d expected %d\n", Row->Name, Error, Row->Error);
    check_bytes(Row->Name, Buffer, Row->Bytes, Row->Size);
}

static void check_overlap(const char *Name, MEMFN Fn, int DestOffset, int SrcOffset, const char *Expected)
{
    char Buffer[12];
    int Status;
    int Error;

    memcpy(Buffer, "abcdefghijkl", sizeof(Buffer));
    errno = 7;
    Status = Fn(Buffer + DestOffset, 11, Buffer + SrcOffset, 6);
    Error = errno;
    ok(Status == 0, "%s status %d expected 0\n", Name, Status);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(memcmp(Buffer, Expected, 12) == 0,
       "%s bytes got=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n", Name,
       (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2], (unsigned char)Buffer[3],
       (unsigned char)Buffer[4], (unsigned char)Buffer[5], (unsigned char)Buffer[6], (unsigned char)Buffer[7]);
}

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(x) p##x=(void*)GetProcAddress(m,#x);ok(p##x!=NULL,#x " missing\n")
    G(memcpy_s);G(memmove_s);
#undef G
    return pmemcpy_s && pmemmove_s;
}

START_TEST(secure_memory)
{
    size_t i;

    if (!load()) { skip("secure memory exports missing\n"); return; }

    for (i = 0; i < sizeof(Rows) / sizeof(Rows[0]); i++)
        check_row(&Rows[i]);

    check_overlap("copy-overlap-right", pmemcpy_s, 1, 0, "aabcdefhijkl");
    check_overlap("copy-overlap-left", pmemcpy_s, 0, 1, "bcdefgghijkl");
    check_overlap("copy-overlap-same", pmemcpy_s, 0, 0, "abcdefghijkl");
    check_overlap("move-overlap-right", pmemmove_s, 1, 0, "aabcdefhijkl");
    check_overlap("move-overlap-left", pmemmove_s, 0, 1, "bcdefgghijkl");
    check_overlap("move-overlap-same", pmemmove_s, 0, 0, "abcdefghijkl");
}
