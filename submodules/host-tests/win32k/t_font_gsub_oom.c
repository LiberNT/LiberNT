/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GSUB vertical-feature loading handles table allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/font/font.c"
#include <hostrt.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static UINT FontDataCalls;

PVOID W32kFontAlloc(SIZE_T Size, BOOLEAN Zero)
{
    PVOID Block = ExAllocatePoolWithTag(PagedPool, Size, 'tnFW');

    if (Block != NULL && Zero)
        memset(Block, 0, Size);
    return Block;
}

VOID W32kFontFree(PVOID Block)
{
    if (Block != NULL)
        ExFreePoolWithTag(Block, 'tnFW');
}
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
    .get_font_data = TestGetFontData
};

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
    font_funcs = &TestBackend;
    HOST_CHECK(RunChild(ExerciseGsubAllocationFailure) == 0);
    HOST_CHECK(RunChild(ExerciseGsubNoFeature) == 0);
    HOST_CHECK(RunChild(ExerciseGsubReadFailure) == 0);
    HOST_CHECK(RunChild(ExerciseGsubValidFeature) == 0);
    return HOST_CHECK_DONE();
}
