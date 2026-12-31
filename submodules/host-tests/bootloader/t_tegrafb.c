/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra framebuffer shim: DC window decoding, the NVDA CSRT check and the software Blt
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/board/tegra/tegrafbcore.c"
#include <hostcheck.h>

static int Checks;
static int Failures;

#define CHECK(Condition) \
    do { Checks++; if (!(Condition)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); } } while (0)

/* DC A window A as the Surface RT firmware leaves it (efiprobe 3, 2026-12-14) */
static const TEGRA_DC_WINDOW SurfaceWindow =
{
    .DisplayActive = 0x03000556,
    .Options = 0x40000000,
    .ByteSwap = 0,
    .ColorDepth = 12,
    .Position = 0,
    .Size = 0x03000556,
    .PrescaledSize = 0x03001558,
    .DdaIncrement = 0x10001000,
    .LineStride = 0x00001558,
    .StartAddress = 0xFC400000,
    .HorizontalOffset = 0,
    .VerticalOffset = 0,
};

static void
TestDecodeSurface(void)
{
    TEGRA_FB Fb;

    CHECK(TegraFbDecodeWindow(&SurfaceWindow, &Fb));
    CHECK(Fb.Info.Version == 0);
    CHECK(Fb.Info.HorizontalResolution == 1366);
    CHECK(Fb.Info.VerticalResolution == 768);
    CHECK(Fb.Info.PixelFormat == PixelBlueGreenRedReserved8BitPerColor);
    CHECK(Fb.Info.PixelsPerScanLine == 1366);
    CHECK(Fb.Stride == 5464);
    CHECK(Fb.Base == 0xFC400000);
    CHECK(Fb.Size == 5464 * 768);
    CHECK(Fb.Pixels == NULL);
}

static void
TestDecodePaddedStride(void)
{
    TEGRA_DC_WINDOW Window = SurfaceWindow;
    TEGRA_FB Fb;

    Window.LineStride = 0x1600;
    CHECK(TegraFbDecodeWindow(&Window, &Fb));
    CHECK(Fb.Info.PixelsPerScanLine == 0x1600 / 4);
    CHECK(Fb.Size == 0x1600 * 768);

    Window.StartAddress = 0x100000000ull - 0x1600 * 768;
    CHECK(TegraFbDecodeWindow(&Window, &Fb));
}

static void
CheckRejected(const TEGRA_DC_WINDOW* Window, int Line)
{
    TEGRA_FB Fb;

    memset(&Fb, 0xA5, sizeof(Fb));
    Checks++;
    if (TegraFbDecodeWindow(Window, &Fb))
    {
        Failures++;
        printf("FAIL %s:%d: window accepted\n", __FILE__, Line);
    }
    Checks++;
    if (Fb.Base != 0 || Fb.Size != 0 || Fb.Info.HorizontalResolution != 0)
    {
        Failures++;
        printf("FAIL %s:%d: rejected window left a mode behind\n", __FILE__, Line);
    }
}

#define REJECT(Field, Value) \
    do { TEGRA_DC_WINDOW Window = SurfaceWindow; Window.Field = (Value); CheckRejected(&Window, __LINE__); } while (0)

static void
TestDecodeRejects(void)
{
    REJECT(Options, 0);
    REJECT(ColorDepth, 13);
    REJECT(ColorDepth, 6);
    REJECT(ByteSwap, 1);
    REJECT(Position, 0x00100010);
    REJECT(HorizontalOffset, 4);
    REJECT(VerticalOffset, 1);
    REJECT(DdaIncrement, 0x10000800);
    REJECT(DdaIncrement, 0x08001000);
    REJECT(Size, 0x02580320);
    REJECT(DisplayActive, 0x03200500);
    REJECT(Size, 0x03000000);
    REJECT(Size, 0x00000556);
    REJECT(PrescaledSize, 0x03000C80);
    REJECT(PrescaledSize, 0x02581558);
    REJECT(LineStride, 0x1554);
    REJECT(LineStride, 0x155A);
    REJECT(StartAddress, 0);
    REJECT(StartAddress, 0xFC400002);
    REJECT(StartAddress, 0x100000000ull - 0x1558 * 768 + 4);
    REJECT(StartAddress, 0xFFFFF000);
}

static UCHAR AcpiArena[4096] __attribute__((aligned(16)));

static void
PutUlong(UCHAR* Data, ULONG Value)
{
    Data[0] = (UCHAR)Value;
    Data[1] = (UCHAR)(Value >> 8);
    Data[2] = (UCHAR)(Value >> 16);
    Data[3] = (UCHAR)(Value >> 24);
}

static void
PutUlonglong(UCHAR* Data, ULONGLONG Value)
{
    PutUlong(Data, (ULONG)Value);
    PutUlong(Data + 4, (ULONG)(Value >> 32));
}

static UCHAR*
PutTable(UCHAR* Table, const char* Signature, ULONG Length)
{
    memset(Table, 0, Length);
    memcpy(Table, Signature, 4);
    PutUlong(Table + 4, Length);
    memcpy(Table + 10, "NVIDIA", 6);
    return Table;
}

static UCHAR*
PutGroup(UCHAR* Group, const char* Vendor, ULONG Length)
{
    memset(Group, 0, Length);
    PutUlong(Group, Length);
    memcpy(Group + 4, Vendor, 4);
    return Group + Length;
}

typedef struct _ACPI_FIXTURE
{
    UCHAR* Rsdp;
    UCHAR* Xsdt;
    UCHAR* Facp;
    UCHAR* Csrt;
} ACPI_FIXTURE;

static ACPI_FIXTURE
BuildAcpi(const char* const* Vendors, int GroupCount)
{
    ACPI_FIXTURE Acpi;
    UCHAR* Group;
    int i;

    memset(AcpiArena, 0, sizeof(AcpiArena));
    Acpi.Rsdp = AcpiArena;
    Acpi.Xsdt = AcpiArena + 64;
    Acpi.Facp = AcpiArena + 256;
    Acpi.Csrt = AcpiArena + 512;

    memcpy(Acpi.Rsdp, "RSD PTR ", 8);
    Acpi.Rsdp[15] = 2;
    PutUlong(Acpi.Rsdp + 20, 36);
    PutUlonglong(Acpi.Rsdp + 24, (ULONGLONG)(ULONG_PTR)Acpi.Xsdt);

    PutTable(Acpi.Xsdt, "XSDT", 36 + 2 * 8);
    PutUlonglong(Acpi.Xsdt + 36, (ULONGLONG)(ULONG_PTR)Acpi.Facp);
    PutUlonglong(Acpi.Xsdt + 44, (ULONGLONG)(ULONG_PTR)Acpi.Csrt);

    PutTable(Acpi.Facp, "FACP", 276 - 256 + 36);

    PutTable(Acpi.Csrt, "CSRT", 36 + GroupCount * 32);
    Group = Acpi.Csrt + 36;
    for (i = 0; i < GroupCount; i++)
        Group = PutGroup(Group, Vendors[i], 32);

    return Acpi;
}

static void
TestCsrt(void)
{
    static const char* const Nvidia[] = { "ARMH", "NVDA" };
    static const char* const Arm[] = { "ARMH", "INTL" };
    ACPI_FIXTURE Acpi;

    Acpi = BuildAcpi(Nvidia, 2);
    CHECK(TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Arm, 2);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 0);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    memcpy(Acpi.Csrt, "CSRX", 4);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    PutUlong(Acpi.Xsdt + 4, 36 + 8);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    Acpi.Rsdp[15] = 0;
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    Acpi.Rsdp[0] = 'X';
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    PutUlonglong(Acpi.Rsdp + 24, 0);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    PutUlong(Acpi.Csrt + 36, 0);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    PutUlong(Acpi.Csrt + 36, 19);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Arm, 1);
    PutUlong(Acpi.Csrt + 36, 64);
    PutGroup(Acpi.Csrt + 36 + 64, "NVDA", 32);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));

    Acpi = BuildAcpi(Nvidia, 2);
    PutUlong(Acpi.Csrt + 4, 36 + 32 + 19);
    CHECK(!TegraFbHasNvidiaResources(Acpi.Rsdp));
}

#define FB_WIDTH    7
#define FB_HEIGHT   5
#define FB_PITCH    9
#define FB_PAD      0xDEADBEEF

static ULONG Screen[FB_PITCH * FB_HEIGHT];
static ULONG Reference[FB_PITCH * FB_HEIGHT];

static TEGRA_FB
MakeFb(void)
{
    TEGRA_FB Fb;
    ULONG X, Y;

    memset(&Fb, 0, sizeof(Fb));
    Fb.Info.HorizontalResolution = FB_WIDTH;
    Fb.Info.VerticalResolution = FB_HEIGHT;
    Fb.Info.PixelFormat = PixelBlueGreenRedReserved8BitPerColor;
    Fb.Info.PixelsPerScanLine = FB_PITCH;
    Fb.Stride = FB_PITCH * 4;
    Fb.Size = sizeof(Screen);
    Fb.Pixels = Screen;

    for (Y = 0; Y < FB_HEIGHT; Y++)
    {
        for (X = 0; X < FB_PITCH; X++)
            Screen[Y * FB_PITCH + X] = X < FB_WIDTH ? 0x01000000 | (Y << 8) | X : FB_PAD;
    }
    memcpy(Reference, Screen, sizeof(Screen));
    return Fb;
}

static EFI_GRAPHICS_OUTPUT_BLT_PIXEL
Pixel(UINT8 Red, UINT8 Green, UINT8 Blue, UINT8 Reserved)
{
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Value = { Blue, Green, Red, Reserved };
    return Value;
}

static void
TestBltFill(void)
{
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Color = Pixel(0x12, 0x34, 0x56, 0x78);
    TEGRA_FB Fb = MakeFb();
    ULONG X, Y;

    CHECK(TegraFbBlt(&Fb, &Color, EfiBltVideoFill, 99, 99, 2, 1, 4, 3, 0) == EFI_SUCCESS);
    for (Y = 1; Y < 4; Y++)
    {
        for (X = 2; X < 6; X++)
            Reference[Y * FB_PITCH + X] = 0x78123456;
    }
    CHECK(memcmp(Screen, Reference, sizeof(Screen)) == 0);
}

static void
TestBltBufferRoundTrip(void)
{
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Buffer[4 * 6];
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Back[4 * 6];
    TEGRA_FB Fb = MakeFb();
    ULONG X, Y;

    for (Y = 0; Y < 4; Y++)
    {
        for (X = 0; X < 6; X++)
            Buffer[Y * 6 + X] = Pixel((UINT8)(0x80 + X), (UINT8)(0x40 + Y), 0x20, 0);
    }

    CHECK(TegraFbBlt(&Fb, Buffer, EfiBltBufferToVideo, 1, 1, 4, 2, 3, 2, 6 * sizeof(Buffer[0])) == EFI_SUCCESS);
    for (Y = 0; Y < 2; Y++)
    {
        for (X = 0; X < 3; X++)
            Reference[(2 + Y) * FB_PITCH + 4 + X] = (0x80 + 1 + X) << 16 | (0x40 + 1 + Y) << 8 | 0x20;
    }
    CHECK(memcmp(Screen, Reference, sizeof(Screen)) == 0);

    memset(Back, 0xCC, sizeof(Back));
    CHECK(TegraFbBlt(&Fb, Back, EfiBltVideoToBltBuffer, 4, 2, 2, 1, 3, 2, 6 * sizeof(Back[0])) == EFI_SUCCESS);
    for (Y = 0; Y < 4; Y++)
    {
        for (X = 0; X < 6; X++)
        {
            if (Y >= 1 && Y < 3 && X >= 2 && X < 5)
            {
                CHECK(Back[Y * 6 + X].Red == 0x80 + 1 + (X - 2));
                CHECK(Back[Y * 6 + X].Green == 0x40 + 1 + (Y - 1));
                CHECK(Back[Y * 6 + X].Blue == 0x20);
                CHECK(Back[Y * 6 + X].Reserved == 0);
            }
            else
            {
                CHECK(Back[Y * 6 + X].Red == 0xCC && Back[Y * 6 + X].Reserved == 0xCC);
            }
        }
    }

    memset(Back, 0, sizeof(Back));
    CHECK(TegraFbBlt(&Fb, Back, EfiBltVideoToBltBuffer, 0, 0, 0, 0, 2, 1, 0) == EFI_SUCCESS);
    CHECK(Back[0].Blue == 0 && Back[0].Green == 0 && Back[0].Red == 0 && Back[0].Reserved == 1);
    CHECK(Back[1].Blue == 1 && Back[1].Reserved == 1);
    CHECK(Back[2].Blue == 0 && Back[2].Reserved == 0);
}

static void
VideoToVideoReference(ULONG SourceX, ULONG SourceY, ULONG DestinationX, ULONG DestinationY, ULONG Width, ULONG Height)
{
    ULONG Copy[FB_PITCH * FB_HEIGHT];
    ULONG X, Y;

    memcpy(Copy, Reference, sizeof(Copy));
    for (Y = 0; Y < Height; Y++)
    {
        for (X = 0; X < Width; X++)
            Reference[(DestinationY + Y) * FB_PITCH + DestinationX + X] = Copy[(SourceY + Y) * FB_PITCH + SourceX + X];
    }
}

static void
TestBltVideoToVideo(void)
{
    static const ULONG Moves[][6] =
    {
        { 0, 0, 1, 1, 5, 4 },
        { 2, 1, 0, 0, 5, 4 },
        { 0, 2, 2, 2, 5, 2 },
        { 2, 2, 0, 2, 5, 2 },
        { 1, 0, 0, 1, 6, 4 },
        { 0, 1, 1, 0, 6, 4 },
        { 0, 0, 0, 0, 7, 5 },
    };
    TEGRA_FB Fb;
    ULONG i;

    for (i = 0; i < sizeof(Moves) / sizeof(Moves[0]); i++)
    {
        Fb = MakeFb();
        CHECK(TegraFbBlt(&Fb, NULL, EfiBltVideoToVideo,
                         Moves[i][0], Moves[i][1], Moves[i][2], Moves[i][3], Moves[i][4], Moves[i][5], 0) == EFI_SUCCESS);
        VideoToVideoReference(Moves[i][0], Moves[i][1], Moves[i][2], Moves[i][3], Moves[i][4], Moves[i][5]);
        Checks++;
        if (memcmp(Screen, Reference, sizeof(Screen)) != 0)
        {
            Failures++;
            printf("FAIL %s:%d: video to video move %lu\n", __FILE__, __LINE__, (unsigned long)i);
        }
    }
}

static void
CheckInvalid(EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Buffer, UINTN Operation, UINTN SourceX, UINTN SourceY,
             UINTN DestinationX, UINTN DestinationY, UINTN Width, UINTN Height, int Line)
{
    TEGRA_FB Fb = MakeFb();

    Checks++;
    if (TegraFbBlt(&Fb, Buffer, (EFI_GRAPHICS_OUTPUT_BLT_OPERATION)Operation,
                   SourceX, SourceY, DestinationX, DestinationY, Width, Height, 0) != EFI_INVALID_PARAMETER ||
        memcmp(Screen, Reference, sizeof(Screen)) != 0)
    {
        Failures++;
        printf("FAIL %s:%d: invalid Blt not refused cleanly\n", __FILE__, Line);
    }
}

#define INVALID(...) CheckInvalid(__VA_ARGS__, __LINE__)

static void
TestBltInvalid(void)
{
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Buffer[64];

    memset(Buffer, 0x55, sizeof(Buffer));
    INVALID(Buffer, EfiBltVideoFill, 0, 0, 0, 0, 0, 1);
    INVALID(Buffer, EfiBltVideoFill, 0, 0, 0, 0, 1, 0);
    INVALID(Buffer, EfiBltVideoFill, 0, 0, 1, 0, FB_WIDTH, 1);
    INVALID(Buffer, EfiBltVideoFill, 0, 0, 0, 1, 1, FB_HEIGHT);
    INVALID(Buffer, EfiBltVideoFill, 0, 0, FB_WIDTH, 0, 1, 1);
    INVALID(Buffer, EfiBltVideoFill, 0, 0, MAXULONG_PTR, 0, 2, 1);
    INVALID(Buffer, EfiBltVideoFill, 0, 0, 0, 0, MAXULONG_PTR, 1);
    INVALID(NULL, EfiBltVideoFill, 0, 0, 0, 0, 1, 1);
    INVALID(NULL, EfiBltBufferToVideo, 0, 0, 0, 0, 1, 1);
    INVALID(NULL, EfiBltVideoToBltBuffer, 0, 0, 0, 0, 1, 1);
    INVALID(Buffer, EfiBltBufferToVideo, 0, 0, 0, 4, 1, 2);
    INVALID(Buffer, EfiBltVideoToBltBuffer, 6, 0, 0, 0, 2, 1);
    INVALID(Buffer, EfiBltVideoToVideo, 0, 0, 0, MAXULONG_PTR, 1, 2);
    INVALID(Buffer, EfiBltVideoToVideo, 0, 4, 0, 0, 1, 2);
    INVALID(Buffer, EfiGraphicsOutputBltOperationMax, 0, 0, 0, 0, 1, 1);
}

int
main(void)
{
    TestDecodeSurface();
    TestDecodePaddedStride();
    TestDecodeRejects();
    TestCsrt();
    TestBltFill();
    TestBltBufferRoundTrip();
    TestBltVideoToVideo();
    TestBltInvalid();

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
