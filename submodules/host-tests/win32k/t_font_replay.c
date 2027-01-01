/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bound full font scans when replaying a working set after a single miss
 */

#undef NDEBUG
#include <win32k.h>
#include <hostrt.h>
int _wtoi(const WCHAR *String);
#include "subsystems/win/win32k/gdi/ntgdi/utils.c"
#include "subsystems/win/win32k/gdi/ntgdi/freetype.c"

#define FONTS 8

SPIVALUES gspv;
USHORT gusLanguageID = MAKELANGID(LANG_ENGLISH, SUBLANG_DEFAULT);
static SERVERINFO ServerInfo;
PSERVERINFO gpsi = &ServerInfo;
static ULONG Visits;

/* A raster face: it has no tables, and only the text metrics of a font ask for the last one */
void *
FT_Get_Sfnt_Table(FT_Face Face, FT_Sfnt_Tag Tag)
{
    if (Tag == FT_SFNT_POST)
        Visits++;
    return NULL;
}

FT_Error
FT_Get_WinFNT_Header(FT_Face Face, FT_WinFNT_HeaderRec *Header)
{
    memset(Header, 0, sizeof(*Header));
    Header->pixel_height = 16;
    Header->pixel_width = 8;
    Header->ascent = 13;
    Header->avg_width = 8;
    Header->max_width = 8;
    return 0;
}

FT_UInt FT_Get_Sfnt_Name_Count(FT_Face Face) { return 0; }

static ULONG
Lookup(ULONG Key, FONTGDI *Expected)
{
    LOGFONTW Request = { .lfHeight = -11 - (LONG)Key };
    FONTOBJ *Font = NULL;
    ULONG Penalty = MAXULONG;

    FindBestFontFromList(&Font, &Penalty, &Request, &g_FontListHead);
    HOST_CHECK(Font == &Expected->FontObj);
    HOST_CHECK(Penalty != MAXULONG);
    return Penalty;
}

int
main(void)
{
    static FAST_MUTEX Mutex;
    static FT_SizeRec Size;
    static FT_FaceRec FaceRecord = { .family_name = "Test", .style_name = "Regular", .size = &Size };
    static SHARED_FACE Face = { .Face = &FaceRecord };
    static FONTGDI Fonts[2] = { { .SharedFace = &Face }, { .SharedFace = &Face } };
    static FONT_ENTRY Entries[FONTS];
    ULONG Extra, Reverse, Start, Index, Penalty;

    g_FreeTypeLock = &Mutex;
    Mutex.Owner = KeGetCurrentThread();
    InitializeListHead(&g_FontListHead);
    for (Index = 0; Index < FONTS; Index++)
    {
        Entries[Index].Font = &Fonts[0];
        InsertTailList(&g_FontListHead, &Entries[Index].ListEntry);
    }

    for (Extra = 0; Extra <= 1; Extra++)
    {
        for (Reverse = 0; Reverse <= 1; Reverse++)
        {
            for (Start = 0; Start < FONT_MATCH_CACHE_SIZE; Start++)
            {
                g_FontMatchCount = 0;
                g_FontMatchNext = Start;
                Visits = 0;
                for (Index = 1; Index <= FONT_MATCH_CACHE_SIZE + Extra; Index++)
                    Lookup(Index, &Fonts[0]);
                HOST_CHECK(Visits == (FONT_MATCH_CACHE_SIZE + Extra) * FONTS);
                Visits = 0;
                for (Index = 1; Index <= FONT_MATCH_CACHE_SIZE; Index++)
                    Lookup(Reverse ? FONT_MATCH_CACHE_SIZE + 1 - Index : Index, &Fonts[0]);
                /* At most one full scan for the one key too many */
                HOST_CHECK(Visits <= Extra * FONTS);
            }
        }
    }

    /* A font list change drops every old result, including any victim. */
    g_FontMatchCount = 0;
    Entries[0].Font = &Fonts[1];
    Visits = 0;
    Penalty = Lookup(1, &Fonts[1]);
    HOST_CHECK(Visits == FONTS);
    HOST_CHECK(Lookup(1, &Fonts[1]) == Penalty && Visits == FONTS);
    return HOST_CHECK_DONE();
}
