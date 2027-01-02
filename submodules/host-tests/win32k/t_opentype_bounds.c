/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A damaged font file never makes its table and name readers leave the file
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/fontdrvhost/opentype.c"
#include <hostcheck.h>
#include <sys/mman.h>
#include <unistd.h>

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...)
{
    (VOID)Class; (VOID)Channel; (VOID)File; (VOID)Function; (VOID)Line; (VOID)Format;
    return 0;
}
unsigned char __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel) { (VOID)Channel; return 0; }

#define TABLES 4
#define DIRECTORY (sizeof(struct ttc_sfnt_v1) + TABLES * sizeof(struct tt_tablerecord))
#define NAME_SIZE (offsetof(struct tt_name_v0, nameRecord) + 2 * sizeof(struct tt_namerecord) + 8)
#define FONT_SIZE (DIRECTORY + 8 + 8 + sizeof(struct tt_os2_v1) + NAME_SIZE)

/* The file ends at a page without access, so a read behind it stops the test */
static UCHAR *Region;
static size_t Page;
static const UCHAR *FileStart, *FileEnd;
static ULONG Names;

static BOOL CountName(LANGID Langid, struct opentype_name *Name, void *User)
{
    const UCHAR *Bytes = Name->bytes;
    volatile UCHAR Sum = 0;
    ULONG Index;

    (VOID)Langid;
    (VOID)User;
    HOST_CHECK(Bytes >= FileStart && Bytes <= FileEnd && Name->length <= (size_t)(FileEnd - Bytes));
    for (Index = 0; Index < Name->length; Index++)
        Sum += Bytes[Index];
    Names++;
    return FALSE;
}

static VOID Build(UCHAR *Font)
{
    static const ULONG Tags[TABLES] = { MS_HEAD_TAG, MS_HHEA_TAG, MS_OS_2_TAG, MS_NAME_TAG };
    const ULONG Lengths[TABLES] = { 8, 8, sizeof(struct tt_os2_v1), NAME_SIZE };
    struct ttc_sfnt_v1 *Header = (struct ttc_sfnt_v1 *)Font;
    struct tt_tablerecord *Record = (struct tt_tablerecord *)(Header + 1);
    struct tt_name_v0 *Name;
    ULONG Offset = DIRECTORY, Index;

    memset(Font, 0, FONT_SIZE);
    Header->version = 0x00000100;
    Header->numTables = GET_BE_WORD(TABLES);
    for (Index = 0; Index < TABLES; Index++)
    {
        Record[Index].tag = Tags[Index];
        Record[Index].offset = GET_BE_DWORD(Offset);
        Record[Index].length = GET_BE_DWORD(Lengths[Index]);
        Offset += Lengths[Index];
    }
    Name = (struct tt_name_v0 *)(Font + FONT_SIZE - NAME_SIZE);
    Name->count = GET_BE_WORD(2);
    Name->stringOffset = GET_BE_WORD(NAME_SIZE - 8);
    for (Index = 0; Index < 2; Index++)
    {
        Name->nameRecord[Index].platformID = GET_BE_WORD(OPENTYPE_PLATFORM_WIN);
        Name->nameRecord[Index].encodingID = GET_BE_WORD(TT_NAME_WIN_ENCODING_UNICODE_BMP);
        Name->nameRecord[Index].languageID = GET_BE_WORD(0x0409);
        Name->nameRecord[Index].nameID = GET_BE_WORD(OPENTYPE_NAME_FAMILY);
        Name->nameRecord[Index].length = GET_BE_WORD(4);
        Name->nameRecord[Index].offset = GET_BE_WORD(Index * 4);
    }
}

static BOOL Parse(const UCHAR *Font, size_t Size, ULONG Face)
{
    UCHAR *Copy = Region + Page - Size;
    const struct ttc_sfnt_v1 *Sfnt;
    const struct tt_name_v0 *Name;
    UINT32 NameSize;
    DWORD Count;

    memmove(Copy, Font, Size);
    FileStart = Copy;
    FileEnd = Copy + Size;
    Names = 0;
    if (!opentype_get_ttc_sfnt_v1(Copy, Size, Face, &Count, &Sfnt) || !opentype_get_tt_name_v0(Copy, Size, Sfnt, &Name, &NameSize))
        return FALSE;
    HOST_CHECK((const UCHAR *)Name >= FileStart && NameSize <= (size_t)(FileEnd - (const UCHAR *)Name));
    opentype_enum_family_names(Name, NameSize, CountName, NULL);
    opentype_enum_full_names(Name, NameSize, CountName, NULL);
    return TRUE;
}

int main(void)
{
    static const USHORT Edges[] = { 0, 1, 7, 8, 0x7fff, 0x8000, 0xfffe, 0xffff };
    static const ULONG Faces[] = { 0, 1, 0x3fffffff, 0x7ffffffe, 0xfffffffe };
    static UCHAR Font[FONT_SIZE], Changed[FONT_SIZE];
    struct ttc_header_v1 Collection;
    ULONG Index, Edge;
    USHORT Value;
    size_t Size;

    Page = (size_t)sysconf(_SC_PAGESIZE);
    Region = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    HOST_CHECK(Region != MAP_FAILED);
    HOST_CHECK(mprotect(Region + Page, Page, PROT_NONE) == 0);
    Build(Font);
    HOST_CHECK(Parse(Font, sizeof(Font), 0));
    HOST_CHECK_MSG(Names == 2, "the whole font has %u names", (unsigned)Names);

    for (Size = 0; Size < sizeof(Font); Size++)
        HOST_CHECK_MSG(!Parse(Font, Size, 0), "%u bytes are taken for the whole font", (unsigned)Size);

    for (Index = 0; Index + 1 < sizeof(Font); Index += 2)
        for (Edge = 0; Edge < RTL_NUMBER_OF(Edges); Edge++)
        {
            memcpy(Changed, Font, sizeof(Font));
            Value = GET_BE_WORD(Edges[Edge]);
            memcpy(Changed + Index, &Value, sizeof(Value));
            Parse(Changed, sizeof(Changed), 0);
        }

    memset(&Collection, 0, sizeof(Collection));
    memcpy(Collection.TTCTag, "ttcf", 4);
    Collection.numFonts = 0xffffffff;
    for (Index = 0; Index < RTL_NUMBER_OF(Faces); Index++)
        for (Edge = 0; Edge < 2; Edge++)
        {
            Collection.OffsetTable[0] = GET_BE_DWORD(Edge ? 0xfffffff8 : 4);
            HOST_CHECK(!Parse((const UCHAR *)&Collection, sizeof(Collection), Faces[Index]));
        }
    return HOST_CHECK_DONE();
}
