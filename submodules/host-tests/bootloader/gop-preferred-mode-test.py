#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The loader raises a monitor the firmware started below its own size to that size
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'bootloader/uefi/platform.c').read_text()


def extract(pattern, what, required=True):
    match = re.search(pattern, source, re.M | re.S)
    if not match:
        if required:
            raise RuntimeError(what + ' not found in bootloader/uefi/platform.c')
        return ''
    return match.group(0) + '\n'


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, UINT8;
typedef unsigned int ULONG, UINT32, *PULONG, *PUINT32;
typedef unsigned long long ULONGLONG, UINT64, *PULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t UINTN;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS;
typedef UINT64 EFI_PHYSICAL_ADDRESS;
#define VOID void
#define TRUE 1
#define FALSE 0
#define EFIAPI
#define _In_
#define _Out_
#define _Inout_
#define MAXULONG 0xFFFFFFFFu
#define EFI_SUCCESS 0
#define EFI_DEVICE_ERROR (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 7)
#define EFI_NOT_FOUND (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 14)
#define EFI_ERROR(Status) ((INTN)(Status) < 0)
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RtlEqualMemory(Left, Right, Length) (memcmp((Left), (Right), (Length)) == 0)
typedef struct { UINT32 Data1; unsigned short Data2, Data3; UINT8 Data4[8]; } EFI_GUID;
typedef enum { PixelRedGreenBlueReserved8BitPerColor, PixelBlueGreenRedReserved8BitPerColor, PixelBitMask, PixelBltOnly } EFI_GRAPHICS_PIXEL_FORMAT;
typedef struct { UINT32 RedMask, GreenMask, BlueMask, ReservedMask; } EFI_PIXEL_BITMASK;
typedef struct { UINT32 Version, HorizontalResolution, VerticalResolution; EFI_GRAPHICS_PIXEL_FORMAT PixelFormat;
                 EFI_PIXEL_BITMASK PixelInformation; UINT32 PixelsPerScanLine; } EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;
typedef struct { UINT32 MaxMode, Mode; EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info; UINTN SizeOfInfo;
                 EFI_PHYSICAL_ADDRESS FrameBufferBase; UINTN FrameBufferSize; } EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;
typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;
struct _EFI_GRAPHICS_OUTPUT_PROTOCOL
{
    EFI_STATUS (EFIAPI* QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL*, UINT32, UINTN*, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION**);
    EFI_STATUS (EFIAPI* SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL*, UINT32);
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* Mode;
};
typedef struct { UINT32 SizeOfEdid; UINT8* Edid; } EFI_EDID_ACTIVE_PROTOCOL;
typedef void* EFI_HANDLE;
typedef enum { AllHandles, ByRegisterNotify, ByProtocol } EFI_LOCATE_SEARCH_TYPE;
typedef struct
{
    EFI_STATUS (EFIAPI* LocateProtocol)(EFI_GUID*, VOID*, VOID**);
    EFI_STATUS (EFIAPI* HandleProtocol)(EFI_HANDLE, EFI_GUID*, VOID**);
    EFI_STATUS (EFIAPI* LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE, EFI_GUID*, VOID*, UINTN*, EFI_HANDLE**);
    EFI_STATUS (EFIAPI* FreePool)(VOID*);
} EFI_BOOT_SERVICES;
typedef struct { EFI_BOOT_SERVICES* BootServices; } EFI_SYSTEM_TABLE;
typedef struct { ULONG RedMask, GreenMask, BlueMask, ReservedMask; } PIXEL_BITMASK;
typedef struct { ULONG ScreenWidth, ScreenHeight, PixelsPerScanLine, BitsPerPixel; PIXEL_BITMASK PixelMasks;
                 ULONG LogicalWidth, LogicalHeight, TransformFlags, Rotation; } CM_FRAMEBUF_DEVICE_DATA, *PCM_FRAMEBUF_DEVICE_DATA;
enum { LoaderFramebufferRotationIdentity, LoaderFramebufferRotation90, LoaderFramebufferRotation180, LoaderFramebufferRotation270 };
#define LOADER_PARAMETER_FRAMEBUFFER_FLAG_FIXED_SCANOUT 1
static EFI_SYSTEM_TABLE* GlobalSystemTable;
static EFI_GUID FwGraphicsOutputGuid = { 1 };
static EFI_GUID FwEdidActiveGuid = { 2 };
'''

stub = r'''
static FW_GOP_TRANSFORM* Transform;

__attribute__((unused)) static PFW_GOP_TRANSFORM FwGetGopTransform(EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop)
{
    (void)Gop;
    return Transform;
}

static VOID FwGetGopPciLocation(EFI_GRAPHICS_OUTPUT_PROTOCOL* ConsoleGop, PCM_FRAMEBUF_DEVICE_DATA Data)
{
    (void)ConsoleGop;
    (void)Data;
}

static UINT32 FwMeasureScanLine(EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop, PCM_FRAMEBUF_DEVICE_DATA Data)
{
    (void)Data;
    return Gop->Mode->Info->PixelsPerScanLine;
}
'''

harness = r'''
#define MAX_MODES 4

typedef struct
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL Protocol;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Modes[MAX_MODES];
    EFI_EDID_ACTIVE_PROTOCOL EdidActive;
    UINT8 Edid[128];
    BOOLEAN HasEdid;
    UINT32 FailQuery, FailSet, NoFrameBuffer, SmallFrameBuffer;
    unsigned Sets;
} FAKE_GOP;

static FAKE_GOP Gops[2];
static UINTN GopCount;
static int Allocations;
static int Failures;

static void Enter(FAKE_GOP* Gop, UINT32 Mode)
{
    Gop->Mode.Mode = Mode;
    Gop->Info = Gop->Modes[Mode];
    Gop->Mode.FrameBufferBase = (Mode == Gop->NoFrameBuffer) ? 0 : 0x70800000;
    Gop->Mode.FrameBufferSize = (UINTN)Gop->Info.PixelsPerScanLine * Gop->Info.VerticalResolution * 4;
    if (Mode == Gop->SmallFrameBuffer)
        Gop->Mode.FrameBufferSize /= 2;
}

static EFI_STATUS EFIAPI FakeQueryMode(EFI_GRAPHICS_OUTPUT_PROTOCOL* This, UINT32 Mode, UINTN* Size,
                                       EFI_GRAPHICS_OUTPUT_MODE_INFORMATION** Info)
{
    FAKE_GOP* Gop = (FAKE_GOP*)This;

    if (Mode >= Gop->Mode.MaxMode)
        abort();
    if (Mode == Gop->FailQuery)
        return EFI_DEVICE_ERROR;
    *Info = malloc(sizeof(**Info));
    **Info = Gop->Modes[Mode];
    *Size = sizeof(**Info);
    Allocations++;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeSetMode(EFI_GRAPHICS_OUTPUT_PROTOCOL* This, UINT32 Mode)
{
    FAKE_GOP* Gop = (FAKE_GOP*)This;

    Gop->Sets++;
    if (Mode == Gop->FailSet)
        return EFI_DEVICE_ERROR;
    Enter(Gop, Mode);
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeLocate(EFI_GUID* Guid, VOID* Registration, VOID** Interface)
{
    (void)Registration;
    if (Guid != &FwGraphicsOutputGuid)
        abort();
    *Interface = &Gops[0].Protocol;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeHandleProtocol(EFI_HANDLE Handle, EFI_GUID* Guid, VOID** Interface)
{
    FAKE_GOP* Gop = Handle;

    if (Guid == &FwGraphicsOutputGuid)
        *Interface = &Gop->Protocol;
    else if (Guid == &FwEdidActiveGuid && Gop->HasEdid)
        *Interface = &Gop->EdidActive;
    else
        return EFI_NOT_FOUND;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeLocateHandleBuffer(EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID* Guid, VOID* Key, UINTN* Count,
                                                EFI_HANDLE** Buffer)
{
    UINTN i;

    (void)Key;
    if (Type != ByProtocol || Guid != &FwGraphicsOutputGuid)
        abort();
    if (GopCount == 0)
        return EFI_NOT_FOUND;
    *Buffer = malloc(GopCount * sizeof(EFI_HANDLE));
    for (i = 0; i < GopCount; i++)
        (*Buffer)[i] = &Gops[GopCount - 1 - i];
    *Count = GopCount;
    Allocations++;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI FakeFreePool(VOID* Buffer)
{
    free(Buffer);
    Allocations--;
    return EFI_SUCCESS;
}

static void SetChecksum(FAKE_GOP* Gop)
{
    UINT8 Sum = 0;
    unsigned i;

    for (i = 0; i < 127; i++)
        Sum = (UINT8)(Sum + Gop->Edid[i]);
    Gop->Edid[127] = (UINT8)(0x100 - Sum);
}

static void SetRevision(FAKE_GOP* Gop, UINT8 Version, UINT8 Revision, UINT8 Features)
{
    Gop->Edid[18] = Version;
    Gop->Edid[19] = Revision;
    Gop->Edid[24] = Features;
    SetChecksum(Gop);
}

static void Describe(FAKE_GOP* Gop, UINT32 Width, UINT32 Height)
{
    static const UINT8 Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };

    memset(Gop->Edid, 0, sizeof(Gop->Edid));
    memcpy(Gop->Edid, Header, sizeof(Header));
    Gop->Edid[54] = 0x02;
    Gop->Edid[55] = 0x3A;
    Gop->Edid[56] = (UINT8)Width;
    Gop->Edid[58] = (UINT8)((Width >> 4) & 0xF0);
    Gop->Edid[59] = (UINT8)Height;
    Gop->Edid[61] = (UINT8)((Height >> 4) & 0xF0);
    SetRevision(Gop, 1, 4, 0);
    Gop->EdidActive.SizeOfEdid = sizeof(Gop->Edid);
    Gop->EdidActive.Edid = Gop->Edid;
    Gop->HasEdid = TRUE;
}

static void SetupGop(FAKE_GOP* Gop)
{
    static const UINT32 Sizes[MAX_MODES][2] = { { 640, 480 }, { 800, 600 }, { 1920, 1080 }, { 1280, 1024 } };
    unsigned i;

    memset(Gop, 0, sizeof(*Gop));
    Gop->Protocol.QueryMode = FakeQueryMode;
    Gop->Protocol.SetMode = FakeSetMode;
    Gop->Protocol.Mode = &Gop->Mode;
    Gop->Mode.Info = &Gop->Info;
    Gop->Mode.MaxMode = MAX_MODES;
    Gop->FailQuery = Gop->FailSet = Gop->NoFrameBuffer = Gop->SmallFrameBuffer = MAX_MODES;
    for (i = 0; i < MAX_MODES; i++)
    {
        Gop->Modes[i].HorizontalResolution = Gop->Modes[i].PixelsPerScanLine = Sizes[i][0];
        Gop->Modes[i].VerticalResolution = Sizes[i][1];
        Gop->Modes[i].PixelFormat = PixelBlueGreenRedReserved8BitPerColor;
    }
    Enter(Gop, 0);
    Describe(Gop, 1920, 1080);
}

static void Setup(void)
{
    SetupGop(&Gops[0]);
    SetupGop(&Gops[1]);
    Describe(&Gops[1], 800, 600);
    GopCount = 1;
    Transform = NULL;
}

static void ExpectFrom(const char* Case, FAKE_GOP* Gop, UINT32 Width, UINT32 Height, unsigned Sets)
{
    FAKE_GOP* Other = (Gop == &Gops[0]) ? &Gops[1] : &Gops[0];
    CM_FRAMEBUF_DEVICE_DATA Data;
    ULONGLONG Base = 0;
    ULONG Size = 0;

    memset(&Data, 0, sizeof(Data));
    if (!FwGetFrameBuffer(&Data, &Base, &Size) || Data.ScreenWidth != Width || Data.ScreenHeight != Height ||
        Base == 0 || Size != Width * Height * 4 || Gop->Sets != Sets || Other->Sets != 0 || Allocations != 0)
    {
        printf("FAIL %s: %ux%u, %u bytes, %u and %u mode changes, %d buffers left; expected %ux%u and %u\n", Case, Data.ScreenWidth,
               Data.ScreenHeight, Size, Gop->Sets, Other->Sets, Allocations, Width, Height, Sets);
        Failures++;
    }
}

static void Expect(const char* Case, UINT32 Width, UINT32 Height, unsigned Sets)
{
    ExpectFrom(Case, &Gops[0], Width, Height, Sets);
}

int main(void)
{
    EFI_BOOT_SERVICES BootServices = { FakeLocate, FakeHandleProtocol, FakeLocateHandleBuffer, FakeFreePool };
    EFI_SYSTEM_TABLE SystemTable = { &BootServices };
    FW_GOP_TRANSFORM Fixed;

    GlobalSystemTable = &SystemTable;

    Setup();
    Expect("a 1920x1080 monitor started at 640x480", 1920, 1080, 1);

    Setup();
    GopCount = 2;
    Expect("the size comes from the monitor of the console", 1920, 1080, 1);

    Setup();
    Enter(&Gops[0], 2);
    Expect("already at its own size", 1920, 1080, 0);

    Setup();
    Enter(&Gops[0], 3);
    Describe(&Gops[0], 800, 600);
    Expect("started above its own size", 1280, 1024, 0);

    Setup();
    Gops[0].HasEdid = FALSE;
    Expect("no monitor data", 640, 480, 0);

    Setup();
    Gops[0].EdidActive.Edid = NULL;
    Gops[0].EdidActive.SizeOfEdid = 0;
    Expect("empty monitor data", 640, 480, 0);

    Setup();
    Gops[0].EdidActive.SizeOfEdid = 127;
    Expect("short monitor data", 640, 480, 0);

    Setup();
    Gops[0].Edid[56] ^= 1;
    Expect("monitor data with a wrong checksum", 640, 480, 0);

    Setup();
    Gops[0].Edid[0] = 1;
    Gops[0].Edid[127]--;
    Expect("monitor data with a wrong header", 640, 480, 0);

    Setup();
    Gops[0].Edid[127] = (UINT8)(Gops[0].Edid[127] + Gops[0].Edid[54] + Gops[0].Edid[55]);
    Gops[0].Edid[54] = Gops[0].Edid[55] = 0;
    Expect("monitor data without a preferred timing", 640, 480, 0);

    Setup();
    Describe(&Gops[0], 2560, 1440);
    Expect("the firmware does not offer the size", 640, 480, 0);

    Setup();
    Gops[0].Modes[2].PixelFormat = PixelBltOnly;
    Expect("the size has no linear frame buffer", 640, 480, 0);

    Setup();
    Gops[0].FailQuery = 1;
    Expect("a mode before it cannot be queried", 1920, 1080, 1);

    Setup();
    Gops[0].FailSet = 2;
    Expect("the firmware refuses the mode", 640, 480, 2);

    Setup();
    Gops[0].NoFrameBuffer = 2;
    Expect("the mode comes without a frame buffer", 640, 480, 2);

    Setup();
    Gops[0].SmallFrameBuffer = 2;
    Expect("the frame buffer of the mode is too small", 640, 480, 2);

    Setup();
    SetRevision(&Gops[0], 1, 2, 0);
    Expect("EDID 1.2 that does not call its first timing preferred", 640, 480, 0);

    Setup();
    SetRevision(&Gops[0], 1, 2, 0x02);
    Expect("EDID 1.2 that calls its first timing preferred", 1920, 1080, 1);

    Setup();
    SetRevision(&Gops[0], 1, 3, 0x02);
    Expect("EDID 1.3 that calls its first timing preferred", 1920, 1080, 1);

    Setup();
    SetRevision(&Gops[0], 2, 0, 0x02);
    Expect("another EDID version", 640, 480, 0);

    Setup();
    GopCount = 2;
    Gops[0].NoFrameBuffer = 0;
    Enter(&Gops[0], 0);
    ExpectFrom("a display without a frame buffer is listed first", &Gops[1], 800, 600, 1);

    Setup();
    GopCount = 0;
    Expect("no handle lists the console", 640, 480, 0);

    Setup();
    memset(&Fixed, 0, sizeof(Fixed));
    Fixed.LinearGop = &Gops[0].Protocol;
    Fixed.LogicalWidth = 640;
    Fixed.LogicalHeight = 480;
    Transform = &Fixed;
    Expect("a transformed console keeps its mode", 640, 480, 0);

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

defines = ''.join(line + '\n' for line in source.splitlines() if line.startswith('#define FW_'))
transform = extract(r'^typedef struct _FW_GOP_TRANSFORM\n\{.*?^\} FW_GOP_TRANSFORM, \*PFW_GOP_TRANSFORM;', 'FW_GOP_TRANSFORM')
helpers = ''.join(extract(r'^static\n' + kind + r'\n' + name + r'\(.*?^\}\n', name, required=False)
                  for kind, name in ((r'EFI_GRAPHICS_OUTPUT_PROTOCOL\*', 'FwGetLinearGop'),
                                     ('BOOLEAN', 'FwGetPreferredSize'), ('VOID', 'FwRaiseGopMode'),
                                     ('BOOLEAN', 'FwDescribeGop'), ('BOOLEAN', 'FwFindFrameBuffer')))
handoff = extract(r'^BOOLEAN\nFwGetFrameBuffer\(.*?^\}\n', 'FwGetFrameBuffer')

with tempfile.TemporaryDirectory() as work:
    program = pathlib.Path(work) / 'gop-preferred-mode'
    unit = pathlib.Path(work) / 'gop-preferred-mode.c'
    unit.write_text(fixture + defines + transform + stub + helpers + handoff + harness)
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-g', '-O1', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', str(unit), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
