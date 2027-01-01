/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin where the ARMv7 kernel draws its boot milestones and which framebuffers it refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasmsource.h>
#include "ntos/ke/arm/kiinit.c"
#include <hostasmsourceend.h>
#include <hostrt.h>

/* The address of the frame buffer has 32 bits, which no host buffer needs to have: the marks go to the buffer instead */
#define SCREEN_ADDRESS 0xBC100000UL

static uint32_t *Buffer;

static void Start(LOADER_PARAMETER_BLOCK *Block)
{
    KiArmBootMarkStart(Block);
    if (KiBootMarkPixels == NULL)
        return;
    HOST_CHECK(KiBootMarkPixels == (volatile ULONG *)(ULONG_PTR)SCREEN_ADDRESS);
    KiBootMarkPixels = (volatile ULONG *)Buffer;
}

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
    Block->u.Arm.FramebufferAddress = SCREEN_ADDRESS;
    Buffer = Pixels;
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
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == (volatile ULONG *)Pixels);
    AllMarks();
    HOST_CHECK(Pixels[(768 - 112 - Rows) * 1366 + 1366 - Grid] == 0x00FFFFFF);
    HOST_CHECK(Pixels[(768 - 112 - Rows + 3 * 26) * 1366 + 1366 - Grid + 3 * 46 + 39] == 0x00FF8000);
    HOST_CHECK(Pixels[(768 - 112 - Rows + 3 * 26 + 19) * 1366 + 1366 - Grid + 3 * 46 + 39] == 0x00FF8000);
    HOST_CHECK(Pixels[(768 - 112 - Rows + 3 * 26 + 20) * 1366 + 1366 - Grid + 3 * 46 + 39] == 0);
    HOST_CHECK(Pixels[(768 - 112 - Rows) * 1366 + 1366 - Grid - 1] == 0);
    KiArmBootMark(1000);
    HOST_CHECK(Pixels[(768 - 112 - Rows + 3 * 26) * 1366 + 1366 - Grid + 4 * 46] == 0);
    free(Pixels);

    /* The smallest screen taken, with padding at the end of each line. */
    Pixels = Screen(Grid + 16, Rows + 112, &Block, &Extension, Grid);
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels != NULL);
    AllMarks();
    HOST_CHECK(Pixels[0] == 0x00FFFFFF && Pixels[Grid] == 0);
    free(Pixels);

    /* Refused: no loader view, too narrow, too low, a pitch below the width, a size past the buffer, an old extension. */
    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    Block.u.Arm.FramebufferAddress = 0;
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(Grid - 1, 768, &Block, &Extension, Grid - 1);
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, Rows + 111, &Block, &Extension, 1366);
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, 768, &Block, &Extension, 1367);
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    Extension.GopFramebuffer.FrameBufferSize -= 4;
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == NULL);
    free(Pixels);

    Pixels = Screen(1366, 768, &Block, &Extension, 1366);
    Extension.Size = FIELD_OFFSET(LOADER_PARAMETER_EXTENSION, GopFramebuffer);
    Start(&Block);
    HOST_CHECK(KiBootMarkPixels == NULL);
    AllMarks();
    free(Pixels);
    return HOST_CHECK_DONE();
}
