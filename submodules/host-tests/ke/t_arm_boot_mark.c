/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin where the ARMv7 kernel draws its boot milestones and which framebuffers it refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID;
#define NTAPI
#define _In_
#define ASSERT assert
#define C_ASSERT(e) _Static_assert(e, #e)
#define RTL_SIZEOF_THROUGH_FIELD(t, f) (offsetof(t, f) + sizeof(((t *)0)->f))
typedef struct { ULONGLONG FrameBufferBase; ULONG FrameBufferSize, HorizontalResolution, VerticalResolution, PixelsPerScanLine; } LOADER_PARAMETER_FRAMEBUFFER;
typedef struct { ULONG Size; LOADER_PARAMETER_FRAMEBUFFER GopFramebuffer; } LOADER_PARAMETER_EXTENSION, *PLOADER_PARAMETER_EXTENSION;
typedef struct { PLOADER_PARAMETER_EXTENSION Extension; struct { struct { ULONG_PTR FramebufferAddress; } Arm; } u; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
#include "arm_boot_mark_enum.h"
#include "arm_boot_mark.h"
static uint32_t *Screen(ULONG Pitch, ULONG Height, LOADER_PARAMETER_BLOCK *Block, LOADER_PARAMETER_EXTENSION *Extension, ULONG Width)
{
    uint32_t *Pixels = calloc((size_t)Pitch * Height, sizeof(uint32_t));
    memset(Extension, 0, sizeof(*Extension));
    Extension->Size = sizeof(*Extension);
    Extension->GopFramebuffer.HorizontalResolution = Width;
    Extension->GopFramebuffer.VerticalResolution = Height;
    Extension->GopFramebuffer.PixelsPerScanLine = Pitch;
    Extension->GopFramebuffer.FrameBufferSize = Pitch * Height * 4;
    Block->Extension = Extension;
    Block->u.Arm.FramebufferAddress = (ULONG_PTR)Pixels;
    KiBootMarkPixels = NULL;
    return Pixels;
}

static void AllMarks(void)
{
    for (ULONG Mark = 0; Mark <= BootMarkMaximum; Mark++)
        KiArmBootMark(Mark);
}

int main(void)
{
    LOADER_PARAMETER_BLOCK Block;
    LOADER_PARAMETER_EXTENSION Extension;
    uint32_t *Pixels;
    ULONG Grid = 8 * 46, Rows = 4 * 26;

    /* The Surface RT panel: 1366x768, 1366 pixels a line. Every mark lands inside, right-aligned above the bottom. */
    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == (volatile ULONG *)Pixels);
    AllMarks();
    assert(Pixels[(768 - 112 - Rows) * 1366 + 1366 - Grid] == 0x00FFFFFF);
    assert(Pixels[(768 - 112 - Rows + 3 * 26) * 1366 + 1366 - Grid + 3 * 46 + 39] == 0x00FF8000);
    assert(Pixels[(768 - 112 - Rows + 3 * 26 + 19) * 1366 + 1366 - Grid + 3 * 46 + 39] == 0x00FF8000);
    assert(Pixels[(768 - 112 - Rows + 3 * 26 + 20) * 1366 + 1366 - Grid + 3 * 46 + 39] == 0);
    assert(Pixels[(768 - 112 - Rows) * 1366 + 1366 - Grid - 1] == 0);
    KiArmBootMark(1000);
    assert(Pixels[(768 - 112 - Rows + 3 * 26) * 1366 + 1366 - Grid + 4 * 46] == 0);
    free(Pixels);

    /* The smallest screen taken, with padding at the end of each line. */
    Pixels = Screen(Grid + 16, Rows + 112, &Block, &Extension, Grid);
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels != NULL);
    AllMarks();
    assert(Pixels[0] == 0x00FFFFFF && Pixels[Grid] == 0);
    free(Pixels);

    /* Refused: no loader view, too narrow, too low, a pitch below the width, a size past the buffer, an old extension. */
    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    Block.u.Arm.FramebufferAddress = 0;
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(Grid - 1, 768, &Block, &Extension, Grid - 1);
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, Rows + 111, &Block, &Extension, 1366);
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, 768, &Block, &Extension, 1367);
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    Extension.GopFramebuffer.FrameBufferSize -= 4;
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    Extension.Size = offsetof(LOADER_PARAMETER_EXTENSION, GopFramebuffer);
    KiArmBootMarkStart(&Block);
    assert(KiBootMarkPixels == NULL);
    AllMarks();
    free(Pixels);
    return 0;
}
