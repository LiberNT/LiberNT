/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bound full font scans when replaying a working set after a single miss
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <wchar.h>
typedef unsigned int ULONG, UINT;
typedef int BOOL;
#define TRUE 1
#define FALSE 0
typedef wchar_t WCHAR;
#define VOID void
#define ASSERT assert
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlEqualMemory(a, b, n) (memcmp(a, b, n) == 0)
#define ExAllocatePoolWithTag(t, n, k) malloc(n)
#define ExFreePoolWithTag(p, t) free(p)

#define LF_FACESIZE 32
#define MAXULONG UINT32_MAX
#define ASSERT_FREETYPE_LOCK_HELD()
typedef struct
{
    int lfHeight, lfWidth;
    WCHAR lfFaceName[32];
} LOGFONTW;
typedef struct f
{
    struct f *Flink;
} LIST_ENTRY, *PLIST_ENTRY;
static LIST_ENTRY g_FontListHead;
typedef struct
{
    char *style_name;
} FACE, *FT_Face;
typedef struct
{
    FT_Face Face;
} SHARED;
typedef struct
{
    SHARED *SharedFace;
} FONTGDI, FONTOBJ;
typedef struct
{
    LIST_ENTRY ListEntry;
    FONTGDI *Font;
} FONT_ENTRY, *PFONT_ENTRY;
typedef int OUTLINETEXTMETRICW;
static int visits;
#define CONTAINING_RECORD(p, t, m) ((t *)p)
#define IntRequestFontSize(...)
#define IntIsDefaultMappingFace(...) 0
#define GDIToObj(f, t) (f)
#define IntGetOutlineTextMetrics(f, s, t, k) (++visits, 128U)
#define GetFontPenalty(l, o, f) ((void)(f), 1)

#include "font_replay_code.h"

static void Lookup(int Key, FONTGDI *Expected)
{
    LOGFONTW Request = {.lfHeight = -11 - Key};
    FONTOBJ *Font = NULL;
    ULONG Penalty = MAXULONG;
    FindBestFontFromList(&Font, &Penalty, &Request, &g_FontListHead);
    assert(Font == Expected && Penalty == 1);
}

int main(void)
{
    FACE Face = {0};
    SHARED Shared = {&Face};
    FONTGDI Fonts[] = {{&Shared}, {&Shared}};
    FONT_ENTRY Entries[8];
    g_FontListHead.Flink = &Entries[0].ListEntry;
    for (int i = 0; i < 8; i++)
    {
        Entries[i].ListEntry.Flink = i == 7 ? &g_FontListHead : &Entries[i + 1].ListEntry;
        Entries[i].Font = &Fonts[0];
    }
    for (int Extra = 0; Extra <= 1; Extra++)
        for (int Reverse = 0; Reverse <= 1; Reverse++)
            for (int Start = 0; Start < 32; Start++)
            {
                g_FontMatchCount = 0;
                g_FontMatchNext = Start;
                for (int i = 1; i <= 32 + Extra; i++)
                    Lookup(i, &Fonts[0]);
                visits = 0;
                for (int i = 1; i <= 32; i++)
                    Lookup(Reverse ? 33 - i : i, &Fonts[0]);
                /* Eight faces, two metric calls per face on each full scan. */
                assert(visits <= Extra * 16);
            }
    /* A font list change drops every old result, including any victim. */
    g_FontMatchCount = 0;
    Entries[0].Font = &Fonts[1];
    visits = 0;
    Lookup(1, &Fonts[1]);
    assert(visits == 16);
    return 0;
}
