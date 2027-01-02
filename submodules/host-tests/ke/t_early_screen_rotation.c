/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARM64 early screen console draws upright on a panel the firmware reports as turned
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define TEST_LINE 64
#define TEST_PADDING 16
#define TEST_WIDE 1280
#define TEST_TALL 720
#define TEST_PIXELS ((TEST_WIDE + TEST_PADDING) * (TEST_WIDE + TEST_PADDING))
#define TEST_UNTOUCHED 0x55555555

static ULONG64 TestPar;
static VOID TestTranslate(ULONG_PTR Address);
static VOID TestClean(ULONG_PTR Address);

VOID KiArm64GetCacheLineSizes(PULONG DcacheLineSize, PULONG IcacheLineSize);
VOID NTAPI KiArm64EarlyScreenWrite(PCCH String, ULONG Length);
BOOLEAN KiArm64EarlyScreenReady(VOID);
VOID KiArm64EarlyScreenInitialize(PLOADER_PARAMETER_BLOCK LoaderBlock);

#define TEST_REG_PAR_EL1 TestPar
#define TEST_REG_TTBR0_EL1 0ULL
#define ARM64_AT(Operation, Address) TestTranslate(Address)
#define ARM64_DC(Operation, Address) TestClean(Address)
#define ARM64_READ_SYSREG(Register) TEST_REG_##Register
#define ARM64_ISB() ((void)0)
#define ARM64_DSB(Domain) ((void)0)

#include "ntos/ke/arm64/earlyscreen.c"
#include <hostrt.h>

#ifndef _WINKD_
__typeof__(KdpEarlyScreenRoutine) KdpEarlyScreenRoutine;
#endif

static __attribute__((aligned(4096))) ULONG Panel[TEST_PIXELS];
static ULONG Upright[TEST_WIDE * TEST_TALL];
static UCHAR Cleaned[TEST_PIXELS * sizeof(ULONG) / TEST_LINE];

static VOID TestTranslate(ULONG_PTR Address)
{
    TestPar = (Address >= (ULONG_PTR)Panel && Address < (ULONG_PTR)(Panel + TEST_PIXELS)) ? 0 : 1;
}

static VOID TestClean(ULONG_PTR Address)
{
    Cleaned[(Address - (ULONG_PTR)Panel) / TEST_LINE] = 1;
}

VOID KiArm64GetCacheLineSizes(PULONG DcacheLineSize, PULONG IcacheLineSize)
{
    *DcacheLineSize = TEST_LINE;
    *IcacheLineSize = TEST_LINE;
}

static ULONG PanelIndex(ULONG Rotation, ULONG Width, ULONG Height, ULONG X, ULONG Y)
{
    ULONG Stride = Width + TEST_PADDING;

    switch (Rotation)
    {
        case LoaderFramebufferRotation90:
            return X * Stride + (Width - 1 - Y);
        case LoaderFramebufferRotation180:
            return (Height - 1 - Y) * Stride + (Width - 1 - X);
        case LoaderFramebufferRotation270:
            return (Height - 1 - X) * Stride + Y;
        default:
            return Y * Stride + X;
    }
}

static VOID Draw(ULONG Rotation, ULONG Version, ULONG Width, ULONG Height)
{
    static LOADER_PARAMETER_BLOCK Block;
    static LOADER_PARAMETER_EXTENSION Extension;
    CHAR Text[64];
    ULONG Index;

    RtlZeroMemory(&Block, sizeof(Block));
    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(Cleaned, sizeof(Cleaned));
    for (Index = 0; Index < TEST_PIXELS; Index++)
        Panel[Index] = TEST_UNTOUCHED;

    Block.Extension = &Extension;
    Block.LoadOptions = "DEBUG DEBUGPORT=SCREEN";
    Extension.Size = sizeof(Extension);
    Extension.GopFramebuffer.FrameBufferBase.QuadPart = (LONGLONG)(ULONG_PTR)Panel;
    Extension.GopFramebuffer.FrameBufferSize = (Width + TEST_PADDING) * Height * sizeof(ULONG);
    Extension.GopFramebuffer.HorizontalResolution = Width;
    Extension.GopFramebuffer.VerticalResolution = Height;
    Extension.GopFramebuffer.PixelsPerScanLine = Width + TEST_PADDING;
    Extension.GopFramebuffer.PixelFormat = 32;
    Extension.GopFramebufferTransform.Size = sizeof(Extension.GopFramebufferTransform);
    Extension.GopFramebufferTransform.Version = Version;
    Extension.GopFramebufferTransform.Rotation = Rotation;
    Extension.GopFramebufferTransform.LogicalWidth = (Rotation & 1) ? Height : Width;
    Extension.GopFramebufferTransform.LogicalHeight = (Rotation & 1) ? Width : Height;

    KiArm64EarlyScreenInitialize(&Block);
    HOST_CHECK_MSG(KiArm64EarlyScreenReady(), "rotation %u: no early screen", Rotation);

    KiEarlyScreenRow = KiEarlyScreenRows - 1;
    KiArm64EarlyScreenWrite("\n", 1);
    for (Index = 0; Index < 45; Index++)
    {
        RtlStringCbPrintfA(Text, sizeof(Text), "line %lu: LiberNT kernel FGJLPR 0123456789\n", Index);
        KiArm64EarlyScreenWrite(Text, sizeof(Text));
    }
}

static VOID CheckUpright(ULONG Rotation, ULONG Width, ULONG Height)
{
    ULONG X, Y, Index, Different = 0, Dirty = 0, Outside = 0;

    Draw(Rotation, LOADER_PARAMETER_FRAMEBUFFER_TRANSFORM_VERSION, Width, Height);
    for (Y = 0; Y < TEST_TALL; Y++)
    {
        for (X = 0; X < TEST_WIDE; X++)
        {
            Index = PanelIndex(Rotation, Width, Height, X, Y);
            if (Panel[Index] != Upright[Y * TEST_WIDE + X])
                Different++;
            if (Panel[Index] != TEST_UNTOUCHED && !Cleaned[Index * sizeof(ULONG) / TEST_LINE])
                Dirty++;
        }
    }
    for (Index = 0; Index < TEST_PIXELS; Index++)
    {
        if ((Index >= (Width + TEST_PADDING) * Height || Index % (Width + TEST_PADDING) >= Width) &&
            Panel[Index] != TEST_UNTOUCHED)
        {
            Outside++;
        }
    }
    HOST_CHECK_MSG(Different == 0, "rotation %u: %u pixels differ from the upright picture", Rotation, Different);
    HOST_CHECK_MSG(Dirty == 0, "rotation %u: %u pixels were left in the cache", Rotation, Dirty);
    HOST_CHECK_MSG(Outside == 0, "rotation %u: %u pixels outside the picture were written", Rotation, Outside);
}

int main(void)
{
    ULONG X, Y, Lit = 0;

    Draw(LoaderFramebufferRotationIdentity, LOADER_PARAMETER_FRAMEBUFFER_TRANSFORM_VERSION, TEST_WIDE, TEST_TALL);
    for (Y = 0; Y < TEST_TALL; Y++)
    {
        for (X = 0; X < TEST_WIDE; X++)
        {
            Upright[Y * TEST_WIDE + X] = Panel[Y * (TEST_WIDE + TEST_PADDING) + X];
            Lit += Upright[Y * TEST_WIDE + X] == 0x00FFFFFF;
        }
    }
    HOST_CHECK_MSG(Lit > 1000, "only %u pixels of text were drawn", Lit);

    CheckUpright(LoaderFramebufferRotationIdentity, TEST_WIDE, TEST_TALL);
    CheckUpright(LoaderFramebufferRotation90, TEST_TALL, TEST_WIDE);
    CheckUpright(LoaderFramebufferRotation180, TEST_WIDE, TEST_TALL);
    CheckUpright(LoaderFramebufferRotation270, TEST_TALL, TEST_WIDE);

    Draw(LoaderFramebufferRotation270, LOADER_PARAMETER_FRAMEBUFFER_TRANSFORM_VERSION + 1, TEST_TALL, TEST_WIDE);
    HOST_CHECK_MSG(KiEarlyScreenColumns == TEST_TALL / EARLY_FONT_WIDTH, "an unknown transform version was used");
    return HOST_CHECK_DONE();
}
