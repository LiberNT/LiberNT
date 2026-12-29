/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GSUB vertical-feature loading handles table allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wdm.h>
#include <hostcheck.h>
#include <hostrt.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdint.h>

typedef uint32_t UINT;
typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef char CHAR;

#define GDI_ERROR ((UINT)~0u)

struct gdi_font
{
    void *gsub_table;
};
struct font_backend_funcs
{
    UINT (*get_font_data)(struct gdi_font *, UINT, UINT, void *, UINT);
};

typedef struct
{
    DWORD version;
    WORD ScriptList;
    WORD FeatureList;
    WORD LookupList;
} GSUB_Header;
typedef struct
{
    CHAR FeatureTag[4];
    WORD Feature;
} GSUB_FeatureRecord;
typedef struct
{
    WORD FeatureCount;
    GSUB_FeatureRecord FeatureRecord[1];
} GSUB_FeatureList;
typedef struct
{
    WORD FeatureParams;
    WORD LookupCount;
    WORD LookupListIndex[1];
} GSUB_Feature;
typedef struct
{
    WORD LookupCount;
    WORD Lookup[1];
} GSUB_LookupList;
typedef struct
{
    WORD LookupType;
    WORD LookupFlag;
    WORD SubTableCount;
    WORD SubTable[1];
} GSUB_LookupTable;
typedef struct
{
    WORD CoverageFormat;
    WORD GlyphCount;
    WORD GlyphArray[1];
} GSUB_CoverageFormat1;
typedef struct
{
    WORD Start;
    WORD End;
    WORD StartCoverageIndex;
} GSUB_RangeRecord;
typedef struct
{
    WORD CoverageFormat;
    WORD RangeCount;
    GSUB_RangeRecord RangeRecord[1];
} GSUB_CoverageFormat2;
typedef struct
{
    WORD SubstFormat;
    WORD Coverage;
    WORD DeltaGlyphID;
} GSUB_SingleSubstFormat1;
typedef struct
{
    WORD SubstFormat;
    WORD Coverage;
    WORD GlyphCount;
    WORD Substitute[1];
} GSUB_SingleSubstFormat2;

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define GET_BE_WORD(x) __builtin_bswap16(x)
#define MS_MAKE_TAG(ch1,ch2,ch3,ch4) (((DWORD)ch4 << 24) | ((DWORD)ch3 << 16) | ((DWORD)ch2 << 8) | (DWORD)ch1)
#define MS_GSUB_TAG MS_MAKE_TAG('G','S','U','B')
#define TRACE(...) do { } while (0)

static UINT FontDataCalls;
static BOOLEAN EmitValidTable;
static UINT SecondFontDataResult;

static const BYTE ValidGsubTable[] =
{
    0x00, 0x01, 0x00, 0x00,
    0x00, 0x00,
    0x00, 0x0a,
    0x00, 0x00,
    0x00, 0x01,
    'v', 'r', 't', '2',
    0x00, 0x08,
    0x00, 0x00,
    0x00, 0x00
};

static UINT TestGetFontData(struct gdi_font *font, UINT table, UINT offset, void *buffer, UINT count)
{
    (void)font;
    (void)table;
    (void)offset;
    FontDataCalls++;
    if (buffer == NULL)
        return sizeof(ValidGsubTable);
    if (count >= sizeof(ValidGsubTable))
    {
        if (EmitValidTable)
            memcpy(buffer, ValidGsubTable, sizeof(ValidGsubTable));
        else
            memset(buffer, 0, sizeof(ValidGsubTable));
    }
    return SecondFontDataResult;
}

static const struct font_backend_funcs TestBackend =
{
    TestGetFontData
};
static const struct font_backend_funcs *font_funcs = &TestBackend;

static PVOID W32kFontAlloc(SIZE_T size, BOOLEAN zero)
{
    PVOID block = ExAllocatePoolWithTag(PagedPool, size, 'tnFW');
    if (block != NULL && zero)
        memset(block, 0, size);
    return block;
}

static VOID W32kFontFree(PVOID block)
{
    if (block != NULL)
        ExFreePoolWithTag(block, 'tnFW');
}

#include "font_gsub_oom.h"

static int ExerciseGsubAllocationFailure(void)
{
    struct gdi_font font;

    memset(&font, 0, sizeof(font));
    FontDataCalls = 0;
    EmitValidTable = FALSE;
    SecondFontDataResult = sizeof(ValidGsubTable);
    HostPoolFailAfter = 0;
    return get_GSUB_vert_feature(&font) == NULL && FontDataCalls == 1 ? 0 : 2;
}

static int ExerciseGsubNoFeature(void)
{
    struct gdi_font font;

    memset(&font, 0, sizeof(font));
    FontDataCalls = 0;
    EmitValidTable = FALSE;
    SecondFontDataResult = sizeof(ValidGsubTable);
    HostPoolFailAfter = -1;
    return get_GSUB_vert_feature(&font) == NULL && FontDataCalls == 2 && font.gsub_table == NULL ? 0 : 2;
}

static int ExerciseGsubReadFailure(void)
{
    struct gdi_font font;
    void *feature;

    memset(&font, 0, sizeof(font));
    FontDataCalls = 0;
    EmitValidTable = TRUE;
    SecondFontDataResult = GDI_ERROR;
    HostPoolFailAfter = -1;
    feature = get_GSUB_vert_feature(&font);
    return feature == NULL && FontDataCalls == 2 && font.gsub_table == NULL ? 0 : 2;
}

static int ExerciseGsubValidFeature(void)
{
    struct gdi_font font;
    void *feature;

    memset(&font, 0, sizeof(font));
    FontDataCalls = 0;
    EmitValidTable = TRUE;
    SecondFontDataResult = sizeof(ValidGsubTable);
    HostPoolFailAfter = -1;
    feature = get_GSUB_vert_feature(&font);
    if (feature == NULL || font.gsub_table == NULL || FontDataCalls != 2)
        return 2;
    W32kFontFree(font.gsub_table);
    return 0;
}

static int RunChild(int (*func)(void))
{
    pid_t pid = fork();
    int status;

    if (pid == 0)
        _exit(func());
    if (pid < 0 || waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
}

int main(void)
{
    HOST_CHECK(RunChild(ExerciseGsubAllocationFailure) == 0);
    HOST_CHECK(RunChild(ExerciseGsubNoFeature) == 0);
    HOST_CHECK(RunChild(ExerciseGsubReadFailure) == 0);
    HOST_CHECK(RunChild(ExerciseGsubValidFeature) == 0);
    return HOST_CHECK_DONE();
}
