/*
 * PROJECT:     LiberNT WDDM software GPU miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Generic root-enumerated firmware framebuffer provider
 */

#include "softgpu.h"
#include "softgpu_2d_core.h"
#include <loader_framebuffer.h>
#include <ndk/inbvtypes.h>
#include <drivers/bootvid/screenowner.h>

#define SOFTGPU_VBE_INFO_SIZE           512UL
#define SOFTGPU_VBE_MODE_INFO_SIZE      256UL
#define SOFTGPU_VBE_MAX_LISTED_MODES    256UL
#define SOFTGPU_VBE_SUCCESS             0x004F
#define SOFTGPU_VBE_MODE_REQUIRED       0x0099
#define SOFTGPU_VBE_DIRECT_COLOR        6
#define SOFTGPU_VBE_LINEAR_FRAMEBUFFER  0x4000
#define SOFTGPU_VBE_PRESERVE_MEMORY     0x8000
#define SOFTGPU_VBE_MIN_WIDTH           640UL
#define SOFTGPU_VBE_MIN_HEIGHT          480UL
#define SOFTGPU_VBE_MEMORY_BLOCK        0x10000ULL

typedef struct _SOFTGPU_X86_BIOS_REGISTERS
{
    ULONG Eax;
    ULONG Ecx;
    ULONG Edx;
    ULONG Ebx;
    ULONG Ebp;
    ULONG Esi;
    ULONG Edi;
    USHORT SegDs;
    USHORT SegEs;
} SOFTGPU_X86_BIOS_REGISTERS, *PSOFTGPU_X86_BIOS_REGISTERS;

typedef NTSTATUS (NTAPI *PSOFTGPU_X86_BIOS_ALLOCATE_BUFFER)(ULONG *, USHORT *, USHORT *);
typedef NTSTATUS (NTAPI *PSOFTGPU_X86_BIOS_FREE_BUFFER)(USHORT, USHORT);
typedef NTSTATUS (NTAPI *PSOFTGPU_X86_BIOS_READ_MEMORY)(USHORT, USHORT, PVOID, ULONG);
typedef NTSTATUS (NTAPI *PSOFTGPU_X86_BIOS_WRITE_MEMORY)(USHORT, USHORT, PVOID, ULONG);
typedef BOOLEAN (NTAPI *PSOFTGPU_X86_BIOS_CALL)(ULONG, PSOFTGPU_X86_BIOS_REGISTERS);
typedef FIRMWARE_TYPE (NTAPI *PSOFTGPU_GET_FIRMWARE_TYPE)(VOID);
typedef NTSTATUS (NTAPI *PSOFTGPU_SET_VIRTUAL_FRAMEBUFFER)(PVOID);
typedef BOOLEAN (NTAPI *PSOFTGPU_GET_GOP_TRANSFORM)(PLOADER_PARAMETER_FRAMEBUFFER_TRANSFORM);
typedef BOOLEAN (NTAPI *PSOFTGPU_GET_GOP_FRAMEBUFFER_INFO)(PSOFTGPU_LOADER_FRAMEBUFFER);
typedef BOOLEAN (NTAPI *PSOFTGPU_HAS_VALID_GOP_FRAMEBUFFER)(VOID);

static PSOFTGPU_X86_BIOS_CALL SoftGpuX86BiosCall;
static ULONGLONG SoftGpuBootScreenSize;
/* Another owner has the display adapter the screen was on: its BIOS must not set a mode any more */
static volatile LONG SoftGpuScreenGivenUp;

#if defined(_M_IX86) || defined(_M_AMD64)
#define SOFTGPU_VGA_INPUT_STATUS_1       ((PUCHAR)(ULONG_PTR)0x3da)
#define SOFTGPU_VGA_VERTICAL_RETRACE     0x08
#define SOFTGPU_VBLANK_POLL_US           20
#define SOFTGPU_VBLANK_TIMEOUT_US        20000

static BOOLEAN
SoftGpuPlatformWaitForRetraceState(
    _In_ BOOLEAN InRetrace)
{
    ULONG Elapsed;

    for (Elapsed = 0;
         Elapsed < SOFTGPU_VBLANK_TIMEOUT_US;
         Elapsed += SOFTGPU_VBLANK_POLL_US)
    {
        BOOLEAN Current =
            (READ_PORT_UCHAR(SOFTGPU_VGA_INPUT_STATUS_1) &
             SOFTGPU_VGA_VERTICAL_RETRACE) != 0;

        if (Current == InRetrace)
            return TRUE;

        KeStallExecutionProcessor(SOFTGPU_VBLANK_POLL_US);
    }

    return FALSE;
}
#endif

static PVOID
SoftGpuGetHalRoutine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING RoutineName;

    RtlInitUnicodeString(&RoutineName, Name);
    return MmGetSystemRoutineAddress(&RoutineName);
}

static PVOID
SoftGpuDetachBootScreen(VOID)
{
    PSOFTGPU_SET_VIRTUAL_FRAMEBUFFER SetVirtualFrameBuffer;
    INBV_VIRTUAL_FRAME_BUFFER Descriptor;
    PVOID Shadow;

    if (SoftGpuBootScreenSize == 0 || SoftGpuBootScreenSize > MAXULONG_PTR)
        return NULL;

    SetVirtualFrameBuffer = (PSOFTGPU_SET_VIRTUAL_FRAMEBUFFER)SoftGpuGetHalRoutine(L"InbvSetVirtualFrameBuffer");
    if (SetVirtualFrameBuffer == NULL)
        return NULL;

    Shadow = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)SoftGpuBootScreenSize, SOFTGPU_POOL_TAG);
    if (Shadow == NULL)
        return NULL;

    Descriptor.Buffer = Shadow;
    Descriptor.Size = (SIZE_T)SoftGpuBootScreenSize;
    if (!NT_SUCCESS(SetVirtualFrameBuffer(&Descriptor)))
    {
        ExFreePoolWithTag(Shadow, SOFTGPU_POOL_TAG);
        return NULL;
    }

    return Shadow;
}

static VOID
SoftGpuAttachBootScreen(
    _In_opt_ PVOID Shadow)
{
    PSOFTGPU_SET_VIRTUAL_FRAMEBUFFER SetVirtualFrameBuffer;

    if (Shadow == NULL)
        return;

    SetVirtualFrameBuffer = (PSOFTGPU_SET_VIRTUAL_FRAMEBUFFER)SoftGpuGetHalRoutine(L"InbvSetVirtualFrameBuffer");
    SetVirtualFrameBuffer(NULL);
    ExFreePoolWithTag(Shadow, SOFTGPU_POOL_TAG);
}

static USHORT
SoftGpuReadUshort(
    _In_reads_bytes_(Offset + sizeof(USHORT)) const UCHAR *Buffer,
    _In_ ULONG Offset)
{
    return (USHORT)(Buffer[Offset] | (Buffer[Offset + 1] << 8));
}

static NTSTATUS
SoftGpuVbeSetMode(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const SOFTGPU_DISPLAY_MODE *Mode)
{
    SOFTGPU_X86_BIOS_REGISTERS Registers;
    PVOID Shadow;
    BOOLEAN Success;

    UNREFERENCED_PARAMETER(Device);

    if (SoftGpuX86BiosCall == NULL)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.Eax = 0x4F02;
    Registers.Ebx = Mode->PlatformMode | SOFTGPU_VBE_LINEAR_FRAMEBUFFER | SOFTGPU_VBE_PRESERVE_MEMORY;
    Shadow = SoftGpuDetachBootScreen();
    Success = SoftGpuX86BiosCall(0x10, &Registers) && (Registers.Eax & 0xFFFF) == SOFTGPU_VBE_SUCCESS;
    SoftGpuAttachBootScreen(Shadow);
    if (!Success)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE_MODE;

    return STATUS_SUCCESS;
}

static BOOLEAN
SoftGpuVbeAddMode(
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config,
    _In_ USHORT ModeNumber,
    _In_ const UCHAR *ModeInfo,
    _In_ USHORT VbeVersion,
    _In_ ULONGLONG VideoMemorySize)
{
    SOFTGPU_DISPLAY_MODE *Mode;
    ULONG Width = SoftGpuReadUshort(ModeInfo, 0x12);
    ULONG Height = SoftGpuReadUshort(ModeInfo, 0x14);
    ULONG Pitch = SoftGpuReadUshort(ModeInfo, VbeVersion >= 0x0300 ? 0x32 : 0x10);
    ULONG Base = ModeInfo[0x28] | (ModeInfo[0x29] << 8) | (ModeInfo[0x2A] << 16) | ((ULONG)ModeInfo[0x2B] << 24);
    ULONG Index;

    if ((SoftGpuReadUshort(ModeInfo, 0) & SOFTGPU_VBE_MODE_REQUIRED) != SOFTGPU_VBE_MODE_REQUIRED ||
        ModeInfo[0x19] != 32 ||
        ModeInfo[0x1B] != SOFTGPU_VBE_DIRECT_COLOR ||
        Base != Config->ScanoutPhysicalAddress.QuadPart ||
        Width < SOFTGPU_VBE_MIN_WIDTH ||
        Height < SOFTGPU_VBE_MIN_HEIGHT ||
        Width > SOFTGPU_MAX_DISPLAY_WIDTH ||
        Height > SOFTGPU_MAX_DISPLAY_HEIGHT ||
        Pitch < Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        Pitch > SOFTGPU_MAX_DISPLAY_PITCH ||
        (ULONGLONG)Pitch * Height >= VideoMemorySize + SOFTGPU_VBE_MEMORY_BLOCK ||
        Config->ModeCount >= SOFTGPU_MAX_DISPLAY_MODES)
    {
        return FALSE;
    }

    for (Index = 0; Index < Config->ModeCount; Index++)
    {
        if (Config->Modes[Index].Width == Width && Config->Modes[Index].Height == Height)
            return FALSE;
    }

    Mode = &Config->Modes[Config->ModeCount++];
    Mode->Width = Width;
    Mode->Height = Height;
    Mode->Pitch = Pitch;
    Mode->PlatformMode = ModeNumber;
    return TRUE;
}

static VOID
SoftGpuVbeReadEdid(
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config,
    _In_ PSOFTGPU_X86_BIOS_CALL Call,
    _In_ PSOFTGPU_X86_BIOS_READ_MEMORY ReadMemory,
    _In_ USHORT Segment,
    _In_ USHORT Offset)
{
    static const UCHAR Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    SOFTGPU_X86_BIOS_REGISTERS Registers;
    UCHAR Edid[SOFTGPU_EDID_SIZE];
    UCHAR Sum = 0;
    ULONG Index;

    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.Eax = 0x4F15;
    Registers.Ebx = 0x01;
    Registers.SegEs = Segment;
    Registers.Edi = Offset;
    if (!Call(0x10, &Registers) ||
        (Registers.Eax & 0xFFFF) != SOFTGPU_VBE_SUCCESS ||
        !NT_SUCCESS(ReadMemory(Segment, Offset, Edid, sizeof(Edid))) ||
        !RtlEqualMemory(Edid, Header, sizeof(Header)))
    {
        return;
    }

    for (Index = 0; Index < sizeof(Edid); Index++)
        Sum += Edid[Index];
    if (Sum != 0)
        return;

    RtlCopyMemory(Config->Edid, Edid, sizeof(Edid));
    Config->EdidLength = sizeof(Edid);
}

static BOOLEAN
SoftGpuEdidListsMode(
    _In_reads_bytes_(SOFTGPU_EDID_SIZE) const UCHAR *Edid,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    static const struct
    {
        UCHAR Byte;
        UCHAR Bit;
        USHORT Width;
        USHORT Height;
    } Established[] =
    {
        { 35, 7, 720, 400 }, { 35, 6, 720, 400 }, { 35, 5, 640, 480 }, { 35, 4, 640, 480 },
        { 35, 3, 640, 480 }, { 35, 2, 640, 480 }, { 35, 1, 800, 600 }, { 35, 0, 800, 600 },
        { 36, 7, 800, 600 }, { 36, 6, 800, 600 }, { 36, 5, 832, 624 }, { 36, 3, 1024, 768 },
        { 36, 2, 1024, 768 }, { 36, 1, 1024, 768 }, { 36, 0, 1280, 1024 }, { 37, 7, 1152, 870 },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Established); Index++)
    {
        if ((Edid[Established[Index].Byte] & (1 << Established[Index].Bit)) &&
            Established[Index].Width == Width && Established[Index].Height == Height)
        {
            return TRUE;
        }
    }

    for (Index = 38; Index < 54; Index += 2)
    {
        ULONG StandardWidth;
        ULONG StandardHeight;

        if (Edid[Index] <= 0x01)
            continue;

        StandardWidth = (Edid[Index] + 31) * 8;
        switch (Edid[Index + 1] >> 6)
        {
            case 0:
                StandardHeight = (Edid[0x12] == 1 && Edid[0x13] < 3) ? StandardWidth : StandardWidth * 10 / 16;
                break;
            case 1:
                StandardHeight = StandardWidth * 3 / 4;
                break;
            case 2:
                StandardHeight = StandardWidth * 4 / 5;
                break;
            default:
                StandardHeight = StandardWidth * 9 / 16;
                break;
        }

        if (StandardWidth == Width && StandardHeight == Height)
            return TRUE;
    }

    for (Index = 54; Index < 126; Index += 18)
    {
        if (Edid[Index] == 0 && Edid[Index + 1] == 0)
            continue;

        if ((Edid[Index + 2] | ((Edid[Index + 4] & 0xF0) << 4)) == Width &&
            (Edid[Index + 5] | ((Edid[Index + 7] & 0xF0) << 4)) == Height)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static VOID
SoftGpuVbePruneModes(
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    ULONG Index;
    ULONG Kept = 0;

    if (Config->EdidLength == 0)
        return;

    for (Index = 0; Index < Config->ModeCount; Index++)
    {
        const SOFTGPU_DISPLAY_MODE *Mode = &Config->Modes[Index];

        if ((Mode->Width == Config->Width && Mode->Height == Config->Height) ||
            SoftGpuEdidListsMode(Config->Edid, Mode->Width, Mode->Height))
        {
            Config->Modes[Kept++] = *Mode;
        }
    }

    Config->ModeCount = Kept;
}

static VOID
SoftGpuVbeQueryModes(
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    PSOFTGPU_X86_BIOS_ALLOCATE_BUFFER AllocateBuffer;
    PSOFTGPU_X86_BIOS_FREE_BUFFER FreeBuffer;
    PSOFTGPU_X86_BIOS_READ_MEMORY ReadMemory;
    PSOFTGPU_X86_BIOS_WRITE_MEMORY WriteMemory;
    PSOFTGPU_X86_BIOS_CALL Call;
    PSOFTGPU_GET_FIRMWARE_TYPE GetFirmwareType;
    SOFTGPU_X86_BIOS_REGISTERS Registers;
    UCHAR Info[SOFTGPU_VBE_INFO_SIZE];
    UCHAR ModeInfo[SOFTGPU_VBE_MODE_INFO_SIZE];
    USHORT ModeList[SOFTGPU_VBE_MAX_LISTED_MODES];
    ULONG ModeListCount = 0;
    ULONGLONG VideoMemorySize;
    ULONG Size = SOFTGPU_VBE_INFO_SIZE + SOFTGPU_VBE_MODE_INFO_SIZE;
    USHORT Segment;
    USHORT Offset;
    USHORT VbeVersion;
    USHORT ListSegment;
    USHORT ListOffset;
    ULONG Index;
    PVOID Shadow;

    AllocateBuffer = (PSOFTGPU_X86_BIOS_ALLOCATE_BUFFER)SoftGpuGetHalRoutine(L"x86BiosAllocateBuffer");
    FreeBuffer = (PSOFTGPU_X86_BIOS_FREE_BUFFER)SoftGpuGetHalRoutine(L"x86BiosFreeBuffer");
    ReadMemory = (PSOFTGPU_X86_BIOS_READ_MEMORY)SoftGpuGetHalRoutine(L"x86BiosReadMemory");
    WriteMemory = (PSOFTGPU_X86_BIOS_WRITE_MEMORY)SoftGpuGetHalRoutine(L"x86BiosWriteMemory");
    Call = (PSOFTGPU_X86_BIOS_CALL)SoftGpuGetHalRoutine(L"x86BiosCall");
    GetFirmwareType = (PSOFTGPU_GET_FIRMWARE_TYPE)SoftGpuGetHalRoutine(L"ExGetFirmwareType");
    if (AllocateBuffer == NULL || FreeBuffer == NULL || ReadMemory == NULL || WriteMemory == NULL || Call == NULL ||
        GetFirmwareType == NULL || GetFirmwareType() != FirmwareTypeBios)
    {
        return;
    }

    if (!NT_SUCCESS(AllocateBuffer(&Size, &Segment, &Offset)))
        return;

    Shadow = SoftGpuDetachBootScreen();

    RtlZeroMemory(Info, sizeof(Info));
    RtlCopyMemory(Info, "VBE2", 4);
    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.Eax = 0x4F00;
    Registers.SegEs = Segment;
    Registers.Edi = Offset;
    if (NT_SUCCESS(WriteMemory(Segment, Offset, Info, sizeof(Info))) &&
        Call(0x10, &Registers) &&
        (Registers.Eax & 0xFFFF) == SOFTGPU_VBE_SUCCESS &&
        NT_SUCCESS(ReadMemory(Segment, Offset, Info, sizeof(Info))) &&
        RtlEqualMemory(Info, "VESA", 4))
    {
        VbeVersion = SoftGpuReadUshort(Info, 0x04);
        ListOffset = SoftGpuReadUshort(Info, 0x0E);
        ListSegment = SoftGpuReadUshort(Info, 0x10);
        VideoMemorySize = (ULONGLONG)SoftGpuReadUshort(Info, 0x12) * 0x10000;
        while (ModeListCount < SOFTGPU_VBE_MAX_LISTED_MODES &&
               NT_SUCCESS(ReadMemory(ListSegment,
                                     (USHORT)(ListOffset + ModeListCount * sizeof(USHORT)),
                                     &ModeList[ModeListCount],
                                     sizeof(USHORT))) &&
               ModeList[ModeListCount] != 0xFFFF)
        {
            ModeListCount++;
        }

        for (Index = 0; Index < ModeListCount; Index++)
        {
            RtlZeroMemory(&Registers, sizeof(Registers));
            Registers.Eax = 0x4F01;
            Registers.Ecx = ModeList[Index];
            Registers.SegEs = Segment;
            Registers.Edi = Offset + SOFTGPU_VBE_INFO_SIZE;
            if (Call(0x10, &Registers) &&
                (Registers.Eax & 0xFFFF) == SOFTGPU_VBE_SUCCESS &&
                NT_SUCCESS(ReadMemory(Segment, (USHORT)(Offset + SOFTGPU_VBE_INFO_SIZE), ModeInfo, sizeof(ModeInfo))))
            {
                SoftGpuVbeAddMode(Config, ModeList[Index], ModeInfo, VbeVersion, VideoMemorySize);
            }
        }

        SoftGpuVbeReadEdid(Config, Call, ReadMemory, Segment, Offset);
        SoftGpuVbePruneModes(Config);

        for (Index = 0; Index < Config->ModeCount; Index++)
        {
            if (Config->Modes[Index].Width == Config->Width &&
                Config->Modes[Index].Height == Config->Height &&
                Config->Modes[Index].Pitch == Config->ScanoutPitch)
            {
                break;
            }
        }

        if (Config->ModeCount > 1 &&
            Index < Config->ModeCount &&
            VideoMemorySize <= SOFTGPU_MAX_SURFACE_SIZE)
        {
            Config->CurrentMode = Index;
            for (Index = 0; Index < Config->ModeCount; Index++)
            {
                Config->ScanoutSize = max(Config->ScanoutSize,
                                          (ULONGLONG)Config->Modes[Index].Pitch * Config->Modes[Index].Height);
            }
            Config->SetMode = SoftGpuVbeSetMode;
            SoftGpuX86BiosCall = Call;
            DPRINT("SOFTGPU: VBE %x.%x offers %lu display modes\n",
                    VbeVersion >> 8, VbeVersion & 0xFF, Config->ModeCount);
        }
        else
        {
            Config->ModeCount = 0;
        }

    }

    SoftGpuAttachBootScreen(Shadow);
    FreeBuffer(Segment, Offset);
}

typedef struct _SOFTGPU_ROOT_SHADOW
{
    PULONG Shadow;
    SIZE_T ShadowSize;
    PUCHAR FrameBuffer;
    SIZE_T FrameBufferSize;
    ULONG Pitch;
    ULONG Width;
    ULONG Height;
    ULONG BytesPerPixel;
    UCHAR RedSize;
    UCHAR RedPosition;
    UCHAR GreenSize;
    UCHAR GreenPosition;
    UCHAR BlueSize;
    UCHAR BluePosition;
    ULONG Rotation;
    ULONG Channel[3][256];
} SOFTGPU_ROOT_SHADOW, *PSOFTGPU_ROOT_SHADOW;

static ULONG
SoftGpuRootScaleChannel(
    _In_ ULONG Value,
    _In_ UCHAR Size)
{
    if (Size <= 8)
        return Value >> (8 - Size);

    return (Value << (Size - 8)) | (Value >> (16 - Size));
}

static VOID
SoftGpuRootBuildChannels(
    _Inout_ PSOFTGPU_ROOT_SHADOW Shadow)
{
    ULONG Value;

    for (Value = 0; Value < 256; Value++)
    {
        Shadow->Channel[0][Value] = SoftGpuRootScaleChannel(Value, Shadow->RedSize) << Shadow->RedPosition;
        Shadow->Channel[1][Value] = SoftGpuRootScaleChannel(Value, Shadow->GreenSize) << Shadow->GreenPosition;
        Shadow->Channel[2][Value] = SoftGpuRootScaleChannel(Value, Shadow->BlueSize) << Shadow->BluePosition;
    }
}

static BOOLEAN
SoftGpuVbeColorField(
    _In_ UCHAR Size,
    _In_ UCHAR Position,
    _In_ ULONG BitsPerPixel)
{
    return Size != 0 && Size <= 8 && Position < BitsPerPixel && Size <= BitsPerPixel - Position;
}

static BOOLEAN
SoftGpuResourcesDecodeAddress(
    _In_ const CM_RESOURCE_LIST *Resources,
    _In_ ULONGLONG Address)
{
    const CM_FULL_RESOURCE_DESCRIPTOR *Full = Resources->List;
    ULONG List;
    ULONG Index;

    for (List = 0; List < Resources->Count; List++)
    {
        for (Index = 0; Index < Full->PartialResourceList.Count; Index++)
        {
            const CM_PARTIAL_RESOURCE_DESCRIPTOR *Partial = &Full->PartialResourceList.PartialDescriptors[Index];

            if (Partial->Type == CmResourceTypeMemory &&
                Address >= (ULONGLONG)Partial->u.Memory.Start.QuadPart &&
                Address - (ULONGLONG)Partial->u.Memory.Start.QuadPart < Partial->u.Memory.Length)
            {
                return TRUE;
            }
        }
        Full = (const CM_FULL_RESOURCE_DESCRIPTOR *)(Full->PartialResourceList.PartialDescriptors +
                                                     Full->PartialResourceList.Count);
    }

    return FALSE;
}

static VOID
SoftGpuVbeReadDirectColorLayout(
    _In_reads_bytes_(SOFTGPU_VBE_MODE_INFO_SIZE) const UCHAR *ModeInfo,
    _In_ USHORT VbeVersion,
    _Out_ PULONG Pitch,
    _Out_writes_(6) PUCHAR Fields)
{
    BOOLEAN Linear = VbeVersion >= 0x0300;
    ULONG Index;

    *Pitch = Linear && SoftGpuReadUshort(ModeInfo, 0x32) != 0 ? SoftGpuReadUshort(ModeInfo, 0x32)
                                                               : SoftGpuReadUshort(ModeInfo, 0x10);
    for (Index = 0; Index < 6; Index += 2)
    {
        BOOLEAN UseLinear = Linear && ModeInfo[0x36 + Index] != 0;

        Fields[Index] = ModeInfo[(UseLinear ? 0x36 : 0x1F) + Index];
        Fields[Index + 1] = ModeInfo[(UseLinear ? 0x37 : 0x20) + Index];
    }
}

static VOID
SoftGpuFreeRootShadow(
    _In_ PSOFTGPU_ROOT_SHADOW Shadow)
{
    if (Shadow->FrameBuffer != NULL)
        MmUnmapIoSpace(Shadow->FrameBuffer, Shadow->FrameBufferSize);
    if (Shadow->Shadow != NULL)
        ExFreePoolWithTag(Shadow->Shadow, SOFTGPU_POOL_TAG);
    ExFreePoolWithTag(Shadow, SOFTGPU_POOL_TAG);
}

static NTSTATUS
SoftGpuVbeColdStart(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_opt_ PDXGK_INTERFACE OwnFrameBuffer,
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    DXGK_DEVICE_INFO DeviceInfo;
    PSOFTGPU_X86_BIOS_ALLOCATE_BUFFER AllocateBuffer;
    PSOFTGPU_X86_BIOS_FREE_BUFFER FreeBuffer;
    PSOFTGPU_X86_BIOS_READ_MEMORY ReadMemory;
    PSOFTGPU_X86_BIOS_WRITE_MEMORY WriteMemory;
    PSOFTGPU_X86_BIOS_CALL Call;
    PSOFTGPU_GET_FIRMWARE_TYPE GetFirmwareType;
    SOFTGPU_X86_BIOS_REGISTERS Registers;
    UCHAR Info[SOFTGPU_VBE_INFO_SIZE];
    UCHAR ModeInfo[SOFTGPU_VBE_MODE_INFO_SIZE];
    UCHAR Best[SOFTGPU_VBE_MODE_INFO_SIZE];
    ULONG Size = SOFTGPU_VBE_INFO_SIZE + SOFTGPU_VBE_MODE_INFO_SIZE;
    ULONGLONG VideoMemorySize;
    ULONGLONG BestPixels = 0;
    ULONG BestBitsPerPixel = 0;
    USHORT BestMode = 0;
    USHORT Segment;
    USHORT Offset;
    USHORT VbeVersion;
    USHORT ListSegment;
    USHORT ListOffset;
    USHORT ModeNumber;
    ULONG Index;
    ULONG Width;
    ULONG Height;
    ULONG Pitch;
    ULONG BitsPerPixel;
    ULONG Base;
    UCHAR Fields[6];
    PSOFTGPU_ROOT_SHADOW Shadow;
    PHYSICAL_ADDRESS FrameBufferAddress;
    BOOLEAN Direct;

    if (InterlockedCompareExchange(&SoftGpuScreenGivenUp, 0, 0) != 0)
        return STATUS_NOT_SUPPORTED;

    AllocateBuffer = (PSOFTGPU_X86_BIOS_ALLOCATE_BUFFER)SoftGpuGetHalRoutine(L"x86BiosAllocateBuffer");
    FreeBuffer = (PSOFTGPU_X86_BIOS_FREE_BUFFER)SoftGpuGetHalRoutine(L"x86BiosFreeBuffer");
    ReadMemory = (PSOFTGPU_X86_BIOS_READ_MEMORY)SoftGpuGetHalRoutine(L"x86BiosReadMemory");
    WriteMemory = (PSOFTGPU_X86_BIOS_WRITE_MEMORY)SoftGpuGetHalRoutine(L"x86BiosWriteMemory");
    Call = (PSOFTGPU_X86_BIOS_CALL)SoftGpuGetHalRoutine(L"x86BiosCall");
    GetFirmwareType = (PSOFTGPU_GET_FIRMWARE_TYPE)SoftGpuGetHalRoutine(L"ExGetFirmwareType");
    if (AllocateBuffer == NULL || FreeBuffer == NULL || ReadMemory == NULL || WriteMemory == NULL || Call == NULL ||
        GetFirmwareType == NULL || GetFirmwareType() != FirmwareTypeBios)
    {
        return STATUS_NOT_SUPPORTED;
    }

    RtlZeroMemory(&DeviceInfo, sizeof(DeviceInfo));
    if (OwnFrameBuffer != NULL &&
        (OwnFrameBuffer->DxgkCbGetDeviceInformation == NULL ||
         !NT_SUCCESS(OwnFrameBuffer->DxgkCbGetDeviceInformation(OwnFrameBuffer->DeviceHandle, &DeviceInfo)) ||
         DeviceInfo.TranslatedResourceList == NULL))
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (!NT_SUCCESS(AllocateBuffer(&Size, &Segment, &Offset)))
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(Info, sizeof(Info));
    RtlCopyMemory(Info, "VBE2", 4);
    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.Eax = 0x4F00;
    Registers.SegEs = Segment;
    Registers.Edi = Offset;
    if (!NT_SUCCESS(WriteMemory(Segment, Offset, Info, sizeof(Info))) ||
        !Call(0x10, &Registers) ||
        (Registers.Eax & 0xFFFF) != SOFTGPU_VBE_SUCCESS ||
        !NT_SUCCESS(ReadMemory(Segment, Offset, Info, sizeof(Info))) ||
        !RtlEqualMemory(Info, "VESA", 4))
    {
        FreeBuffer(Segment, Offset);
        return STATUS_NOT_SUPPORTED;
    }

    VbeVersion = SoftGpuReadUshort(Info, 0x04);
    ListOffset = SoftGpuReadUshort(Info, 0x0E);
    ListSegment = SoftGpuReadUshort(Info, 0x10);
    VideoMemorySize = (ULONGLONG)SoftGpuReadUshort(Info, 0x12) * 0x10000;
    for (Index = 0; Index < SOFTGPU_VBE_MAX_LISTED_MODES; Index++)
    {
        if (!NT_SUCCESS(ReadMemory(ListSegment,
                                   (USHORT)(ListOffset + Index * sizeof(USHORT)),
                                   &ModeNumber,
                                   sizeof(ModeNumber))) ||
            ModeNumber == 0xFFFF)
        {
            break;
        }

        RtlZeroMemory(&Registers, sizeof(Registers));
        Registers.Eax = 0x4F01;
        Registers.Ecx = ModeNumber;
        Registers.SegEs = Segment;
        Registers.Edi = Offset + SOFTGPU_VBE_INFO_SIZE;
        if (!Call(0x10, &Registers) ||
            (Registers.Eax & 0xFFFF) != SOFTGPU_VBE_SUCCESS ||
            !NT_SUCCESS(ReadMemory(Segment, (USHORT)(Offset + SOFTGPU_VBE_INFO_SIZE), ModeInfo, sizeof(ModeInfo))))
        {
            continue;
        }

        Width = SoftGpuReadUshort(ModeInfo, 0x12);
        Height = SoftGpuReadUshort(ModeInfo, 0x14);
        SoftGpuVbeReadDirectColorLayout(ModeInfo, VbeVersion, &Pitch, Fields);
        BitsPerPixel = ModeInfo[0x19];
        Base = ModeInfo[0x28] | (ModeInfo[0x29] << 8) | (ModeInfo[0x2A] << 16) | ((ULONG)ModeInfo[0x2B] << 24);
        if ((SoftGpuReadUshort(ModeInfo, 0) & SOFTGPU_VBE_MODE_REQUIRED) != SOFTGPU_VBE_MODE_REQUIRED ||
            ModeInfo[0x1B] != SOFTGPU_VBE_DIRECT_COLOR ||
            (BitsPerPixel != 16 && BitsPerPixel != 24 && BitsPerPixel != 32) ||
            !SoftGpuVbeColorField(Fields[0], Fields[1], BitsPerPixel) ||
            !SoftGpuVbeColorField(Fields[2], Fields[3], BitsPerPixel) ||
            !SoftGpuVbeColorField(Fields[4], Fields[5], BitsPerPixel) ||
            Base == 0 ||
            (OwnFrameBuffer != NULL && !SoftGpuResourcesDecodeAddress(DeviceInfo.TranslatedResourceList, Base)) ||
            Width < SOFTGPU_VBE_MIN_WIDTH ||
            Height < SOFTGPU_VBE_MIN_HEIGHT ||
            Width > SOFTGPU_DEFAULT_WIDTH ||
            Height > SOFTGPU_DEFAULT_HEIGHT ||
            Pitch < Width * (BitsPerPixel / 8) ||
            (ULONGLONG)Pitch * Height >= VideoMemorySize + SOFTGPU_VBE_MEMORY_BLOCK)
        {
            continue;
        }

        if (BitsPerPixel > BestBitsPerPixel ||
            (BitsPerPixel == BestBitsPerPixel && (ULONGLONG)Width * Height > BestPixels))
        {
            BestMode = ModeNumber;
            BestBitsPerPixel = BitsPerPixel;
            BestPixels = (ULONGLONG)Width * Height;
            RtlCopyMemory(Best, ModeInfo, sizeof(Best));
        }
    }

    if (BestMode == 0)
    {
        FreeBuffer(Segment, Offset);
        return STATUS_NOT_SUPPORTED;
    }

    RtlZeroMemory(&Registers, sizeof(Registers));
    Registers.Eax = 0x4F02;
    Registers.Ebx = BestMode | SOFTGPU_VBE_LINEAR_FRAMEBUFFER;
    if (!Call(0x10, &Registers) || (Registers.Eax & 0xFFFF) != SOFTGPU_VBE_SUCCESS)
    {
        FreeBuffer(Segment, Offset);
        return STATUS_NOT_SUPPORTED;
    }
    FreeBuffer(Segment, Offset);

    Width = SoftGpuReadUshort(Best, 0x12);
    Height = SoftGpuReadUshort(Best, 0x14);
    SoftGpuVbeReadDirectColorLayout(Best, VbeVersion, &Pitch, Fields);
    FrameBufferAddress.QuadPart = Best[0x28] | (Best[0x29] << 8) | (Best[0x2A] << 16) | ((ULONG)Best[0x2B] << 24);
    Direct = BestBitsPerPixel == 32 &&
             Fields[0] == 8 && Fields[1] == 16 &&
             Fields[2] == 8 && Fields[3] == 8 &&
             Fields[4] == 8 && Fields[5] == 0;

    Config->Width = Width;
    Config->Height = Height;
    Config->Format = D3DDDIFMT_X8R8G8B8;
    Config->ScanoutPhysicalAddress = FrameBufferAddress;
    if (Direct)
    {
        Config->ScanoutPitch = Pitch;
        Config->ScanoutSize = (ULONGLONG)Pitch * Height;
    }
    else
    {
        Shadow = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Shadow), SOFTGPU_POOL_TAG);
        if (Shadow == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Shadow, sizeof(*Shadow));
        Shadow->Width = Width;
        Shadow->Height = Height;
        Shadow->Pitch = Pitch;
        Shadow->BytesPerPixel = BestBitsPerPixel / 8;
        Shadow->RedSize = Fields[0];
        Shadow->RedPosition = Fields[1];
        Shadow->GreenSize = Fields[2];
        Shadow->GreenPosition = Fields[3];
        Shadow->BlueSize = Fields[4];
        Shadow->BluePosition = Fields[5];
        SoftGpuRootBuildChannels(Shadow);
        Shadow->ShadowSize = (SIZE_T)Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL * Height;
        Shadow->Shadow = ExAllocatePoolWithTag(NonPagedPool, Shadow->ShadowSize, SOFTGPU_POOL_TAG);
        Shadow->FrameBufferSize = (SIZE_T)Pitch * Height;
        Shadow->FrameBuffer = MmMapIoSpace(FrameBufferAddress, Shadow->FrameBufferSize, MmWriteCombined);
        if (Shadow->FrameBuffer == NULL)
            Shadow->FrameBuffer = MmMapIoSpace(FrameBufferAddress, Shadow->FrameBufferSize, MmNonCached);
        if (Shadow->Shadow == NULL || Shadow->FrameBuffer == NULL)
        {
            SoftGpuFreeRootShadow(Shadow);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlZeroMemory(Shadow->Shadow, Shadow->ShadowSize);
        Device->PlatformContext = Shadow;
        Config->ScanoutPitch = Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
        Config->ScanoutSize = Shadow->ShadowSize;
        Config->ScanoutShadow = Shadow->Shadow;
    }

    DPRINT1("SOFTGPU: no POST framebuffer; set VBE mode 0x%x, %lux%lu at %lu bpp\n",
            BestMode, Width, Height, BestBitsPerPixel);
    return STATUS_SUCCESS;
}

static BOOLEAN
SoftGpuRootHasFirmwareScreen(VOID)
{
    PSOFTGPU_HAS_VALID_GOP_FRAMEBUFFER HasValid;

    HasValid = (PSOFTGPU_HAS_VALID_GOP_FRAMEBUFFER)SoftGpuGetHalRoutine(L"InbvHasValidGopFrameBuffer");
    return HasValid != NULL && HasValid();
}

static LONG_PTR
SoftGpuRootShadowIndex(
    _In_ PSOFTGPU_ROOT_SHADOW Shadow,
    _In_ LONG X,
    _In_ LONG Y)
{
    switch (Shadow->Rotation)
    {
        case LoaderFramebufferRotation90:
            return ((LONG_PTR)Shadow->Height - 1 - X) * Shadow->Width + Y;

        case LoaderFramebufferRotation180:
            return ((LONG_PTR)Shadow->Height - 1 - Y) * Shadow->Width + Shadow->Width - 1 - X;

        case LoaderFramebufferRotation270:
            return (LONG_PTR)X * Shadow->Width + Shadow->Width - 1 - Y;

        default:
            return (LONG_PTR)Y * Shadow->Width + X;
    }
}

static NTSTATUS
SoftGpuRootRotateScanout(
    _Inout_ PSOFTGPU_DEVICE Device,
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    PSOFTGPU_GET_GOP_TRANSFORM GetTransform;
    LOADER_PARAMETER_FRAMEBUFFER_TRANSFORM Transform;
    PSOFTGPU_ROOT_SHADOW Shadow;
    ULONG Width;
    ULONG Height;

    GetTransform = (PSOFTGPU_GET_GOP_TRANSFORM)SoftGpuGetHalRoutine(L"InbvGetGopFrameBufferTransform");
    if (GetTransform == NULL ||
        !GetTransform(&Transform) ||
        Transform.Rotation == LoaderFramebufferRotationIdentity ||
        Transform.Rotation > LoaderFramebufferRotation270)
    {
        return STATUS_SUCCESS;
    }

    if (Transform.Rotation == LoaderFramebufferRotation180)
    {
        Width = Config->Width;
        Height = Config->Height;
    }
    else
    {
        Width = Config->Height;
        Height = Config->Width;
    }

    if (Transform.LogicalWidth != Width ||
        Transform.LogicalHeight != Height ||
        (Config->Format != D3DDDIFMT_X8R8G8B8 && Config->Format != D3DDDIFMT_A8R8G8B8))
    {
        DPRINT1("SOFTGPU: ignoring %lux%lu framebuffer transform for %lux%lu scanout\n",
                Transform.LogicalWidth, Transform.LogicalHeight, Config->Width, Config->Height);
        return STATUS_SUCCESS;
    }

    Shadow = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Shadow), SOFTGPU_POOL_TAG);
    if (Shadow == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Shadow, sizeof(*Shadow));
    Shadow->Width = Width;
    Shadow->Height = Height;
    Shadow->Pitch = Config->ScanoutPitch;
    Shadow->BytesPerPixel = SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    Shadow->RedSize = 8;
    Shadow->RedPosition = 16;
    Shadow->GreenSize = 8;
    Shadow->GreenPosition = 8;
    Shadow->BlueSize = 8;
    Shadow->BluePosition = 0;
    Shadow->Rotation = Transform.Rotation;
    Shadow->ShadowSize = (SIZE_T)Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL * Height;
    Shadow->Shadow = ExAllocatePoolWithTag(NonPagedPool, Shadow->ShadowSize, SOFTGPU_POOL_TAG);
    Shadow->FrameBufferSize = (SIZE_T)Config->ScanoutSize;
    Shadow->FrameBuffer = MmMapIoSpace(Config->ScanoutPhysicalAddress, Shadow->FrameBufferSize, MmWriteCombined);
    if (Shadow->FrameBuffer == NULL)
        Shadow->FrameBuffer = MmMapIoSpace(Config->ScanoutPhysicalAddress, Shadow->FrameBufferSize, MmNonCached);
    if (Shadow->Shadow == NULL || Shadow->FrameBuffer == NULL)
    {
        SoftGpuFreeRootShadow(Shadow);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Shadow->Shadow, Shadow->ShadowSize);

    DPRINT1("SOFTGPU: %lux%lu desktop on a %lux%lu scanout rotated by %lu degrees\n",
            Width, Height, Config->Width, Config->Height, Transform.Rotation * 90);

    Device->PlatformContext = Shadow;
    Config->Width = Width;
    Config->Height = Height;
    Config->ScanoutPitch = Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    Config->ScanoutSize = Shadow->ShadowSize;
    Config->ScanoutShadow = Shadow->Shadow;
    return STATUS_SUCCESS;
}

static BOOLEAN
SoftGpuRootMaskField(
    _In_ ULONG Mask,
    _Out_ PUCHAR Size,
    _Out_ PUCHAR Position)
{
    UCHAR Shift = 0;
    UCHAR Bits = 0;

    *Size = 0;
    *Position = 0;
    if (Mask == 0)
        return FALSE;

    while (!(Mask & 1))
    {
        Mask >>= 1;
        Shift++;
    }
    while (Mask & 1)
    {
        Mask >>= 1;
        Bits++;
    }

    *Size = Bits;
    *Position = Shift;
    return Mask == 0 && Bits <= 16;
}

static NTSTATUS
SoftGpuRootLoaderShadowStart(
    _Inout_ PSOFTGPU_DEVICE Device,
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    PSOFTGPU_GET_GOP_FRAMEBUFFER_INFO GetInfo;
    PSOFTGPU_HAS_VALID_GOP_FRAMEBUFFER HasValid;
    SOFTGPU_LOADER_FRAMEBUFFER FrameBuffer;
    PSOFTGPU_ROOT_SHADOW Shadow;
    UCHAR Fields[6];
    ULONG Width;
    ULONG Height;
    ULONG Pitch;

    GetInfo = (PSOFTGPU_GET_GOP_FRAMEBUFFER_INFO)SoftGpuGetHalRoutine(L"InbvGetGopFrameBufferInfo");
    HasValid = (PSOFTGPU_HAS_VALID_GOP_FRAMEBUFFER)SoftGpuGetHalRoutine(L"InbvHasValidGopFrameBuffer");
    RtlZeroMemory(&FrameBuffer, sizeof(FrameBuffer));
    if (GetInfo == NULL || HasValid == NULL || !HasValid() || !GetInfo(&FrameBuffer) ||
        FrameBuffer.PixelFormat != SOFTGPU_DISPLAY_BYTES_PER_PIXEL * 8 ||
        (FrameBuffer.RedMask == 0x00FF0000 && FrameBuffer.GreenMask == 0x0000FF00 && FrameBuffer.BlueMask == 0x000000FF) ||
        !SoftGpuRootMaskField(FrameBuffer.RedMask, &Fields[0], &Fields[1]) ||
        !SoftGpuRootMaskField(FrameBuffer.GreenMask, &Fields[2], &Fields[3]) ||
        !SoftGpuRootMaskField(FrameBuffer.BlueMask, &Fields[4], &Fields[5]) ||
        (FrameBuffer.RedMask & (FrameBuffer.GreenMask | FrameBuffer.BlueMask)) != 0 ||
        (FrameBuffer.GreenMask & FrameBuffer.BlueMask) != 0 ||
        FrameBuffer.FrameBufferBase.QuadPart == 0 ||
        FrameBuffer.HorizontalResolution < SOFTGPU_VBE_MIN_WIDTH ||
        FrameBuffer.VerticalResolution < SOFTGPU_VBE_MIN_HEIGHT ||
        FrameBuffer.HorizontalResolution > SOFTGPU_MAX_DISPLAY_WIDTH ||
        FrameBuffer.VerticalResolution > SOFTGPU_MAX_DISPLAY_HEIGHT ||
        FrameBuffer.PixelsPerScanLine < FrameBuffer.HorizontalResolution ||
        FrameBuffer.PixelsPerScanLine > SOFTGPU_MAX_DISPLAY_WIDTH)
    {
        return STATUS_NOT_SUPPORTED;
    }

    Width = FrameBuffer.HorizontalResolution;
    Height = FrameBuffer.VerticalResolution;
    Pitch = FrameBuffer.PixelsPerScanLine * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    if ((ULONGLONG)Pitch * Height > FrameBuffer.FrameBufferSize)
        return STATUS_NOT_SUPPORTED;

    Shadow = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Shadow), SOFTGPU_POOL_TAG);
    if (Shadow == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Shadow, sizeof(*Shadow));
    Shadow->Width = Width;
    Shadow->Height = Height;
    Shadow->Pitch = Pitch;
    Shadow->BytesPerPixel = SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    Shadow->RedSize = Fields[0];
    Shadow->RedPosition = Fields[1];
    Shadow->GreenSize = Fields[2];
    Shadow->GreenPosition = Fields[3];
    Shadow->BlueSize = Fields[4];
    Shadow->BluePosition = Fields[5];
    SoftGpuRootBuildChannels(Shadow);
    Shadow->ShadowSize = (SIZE_T)Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL * Height;
    Shadow->Shadow = ExAllocatePoolWithTag(NonPagedPool, Shadow->ShadowSize, SOFTGPU_POOL_TAG);
    Shadow->FrameBufferSize = (SIZE_T)Pitch * Height;
    Shadow->FrameBuffer = MmMapIoSpace(FrameBuffer.FrameBufferBase, Shadow->FrameBufferSize, MmWriteCombined);
    if (Shadow->FrameBuffer == NULL)
        Shadow->FrameBuffer = MmMapIoSpace(FrameBuffer.FrameBufferBase, Shadow->FrameBufferSize, MmNonCached);
    if (Shadow->Shadow == NULL || Shadow->FrameBuffer == NULL)
    {
        SoftGpuFreeRootShadow(Shadow);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Shadow->Shadow, Shadow->ShadowSize);

    DPRINT1("SOFTGPU: %lux%lu firmware framebuffer with masks %08lX/%08lX/%08lX shown through a converted copy\n",
            Width, Height, FrameBuffer.RedMask, FrameBuffer.GreenMask, FrameBuffer.BlueMask);

    Device->PlatformContext = Shadow;
    Config->Width = Width;
    Config->Height = Height;
    Config->Format = D3DDDIFMT_X8R8G8B8;
    Config->ScanoutPhysicalAddress = FrameBuffer.FrameBufferBase;
    Config->ScanoutPitch = Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    Config->ScanoutSize = Shadow->ShadowSize;
    Config->ScanoutShadow = Shadow->Shadow;
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuPlatformValidatePdo(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    return PhysicalDeviceObject != NULL ?
               STATUS_SUCCESS :
               STATUS_INVALID_PARAMETER;
}

NTSTATUS
SoftGpuPlatformQueryStart(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ PDXGK_INTERFACE DxgkInterface,
    _Out_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    SIZE_T WorkingSetSize;
    ULONG Index;
    NTSTATUS Status;

    if (DxgkInterface == NULL || Config == NULL)
        return STATUS_INVALID_PARAMETER;

    ASSERT(Device != NULL);
    Device->FirmwareScreen = SoftGpuRootHasFirmwareScreen();

    RtlZeroMemory(Config, sizeof(*Config));
    Config->Width = SOFTGPU_DEFAULT_WIDTH;
    Config->Height = SOFTGPU_DEFAULT_HEIGHT;
    Config->Format = SOFTGPU_DEFAULT_FORMAT;

#if (REACTOS_WDDM_TARGET_LEVEL < 1200)
    {
        SOFTGPU_LOADER_FRAMEBUFFER LoaderFrameBuffer;
        ULONG LoaderPitch;
        ULONGLONG LoaderVisibleLength;

        /*
         * WDDM 1.0/1.1 has no POST-ownership callback. Use the loader handoff
         * when present; a genuinely headless boot retains the explicit
         * 1024x768 software-only fallback.
         */
        RtlZeroMemory(&LoaderFrameBuffer, sizeof(LoaderFrameBuffer));
        if (InbvGetGopFrameBufferInfo(&LoaderFrameBuffer))
        {
            if (!SoftGpuDecodeLoaderGop(&LoaderFrameBuffer,
                                        &LoaderPitch,
                                        &LoaderVisibleLength))
            {
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            }

            Config->Width = LoaderFrameBuffer.HorizontalResolution;
            Config->Height = LoaderFrameBuffer.VerticalResolution;
            Config->Format = SOFTGPU_DEFAULT_FORMAT;
            Config->ScanoutPhysicalAddress =
                LoaderFrameBuffer.FrameBufferBase;
            Config->ScanoutPitch = LoaderPitch;
            Config->ScanoutSize = LoaderVisibleLength;
            SoftGpuBootScreenSize = LoaderVisibleLength;

            Status = SoftGpuRootRotateScanout(Device, Config);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }
#else
    {
        DXGK_DISPLAY_INFORMATION PostDisplayInfo;
        ULONGLONG PostVisibleLength;
        INTERFACE_TYPE BusType;
        ULONG ResultLength;
        /*
         * This root adapter is a Basic Display fallback. Use the firmware
         * framebuffer when dxgkrnl transfers one. A successful zero-width
         * descriptor means no POST display information is available, so keep
         * the default software-only output and start in headless mode.
         */
        Status = SoftGpuAcquirePostDisplay(DxgkInterface,
                                           &PostDisplayInfo,
                                           &PostVisibleLength);
        if (!NT_SUCCESS(Status))
            return Status;

        if (PostDisplayInfo.Width != 0)
        {
            Config->Width = PostDisplayInfo.Width;
            Config->Height = PostDisplayInfo.Height;
            Config->Format = PostDisplayInfo.ColorFormat;
            Config->ScanoutPhysicalAddress =
                PostDisplayInfo.PhysicAddress;
            Config->ScanoutPitch = PostDisplayInfo.Pitch;
            Config->ScanoutSize = PostVisibleLength;
            SoftGpuBootScreenSize = PostVisibleLength;

            Status = SoftGpuRootRotateScanout(Device, Config);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        else if (Device != NULL &&
                 Device->PhysicalDeviceObject != NULL &&
                 NT_SUCCESS(IoGetDeviceProperty(Device->PhysicalDeviceObject,
                                                DevicePropertyLegacyBusType,
                                                sizeof(BusType),
                                                &BusType,
                                                &ResultLength)) &&
                 BusType == PCIBus)
        {
            if (!NT_SUCCESS(SoftGpuVbeColdStart(Device, DxgkInterface, Config)))
            {
                DPRINT1("SOFTGPU: PCI display device has no POST framebuffer; "
                        "not starting\n");
                return STATUS_GRAPHICS_NOT_POST_DEVICE_DRIVER;
            }
        }
        else if (Device == NULL ||
                 (!NT_SUCCESS(SoftGpuRootLoaderShadowStart(Device, Config)) &&
                  !NT_SUCCESS(SoftGpuVbeColdStart(Device, NULL, Config))))
        {
            DPRINT1("SOFTGPU: no POST framebuffer; starting headless "
                    "%lux%lu software output\n",
                    Config->Width,
                    Config->Height);
        }
    }
#endif

    if (Config->ScanoutPhysicalAddress.QuadPart != 0 && Config->ScanoutShadow == NULL)
    {
        Config->SystemDisplayDirect = TRUE;
        SoftGpuVbeQueryModes(Config);
    }

    for (Index = 0; Index < Config->ModeCount; Index++)
    {
        Status = SoftGpu2dComputeAllocationSlabSize(
                     Config->Modes[Index].Width,
                     Config->Modes[Index].Height,
                     SoftGpuWorkingSurfaceCount(Config->Modes[Index].Width,
                                                Config->Modes[Index].Height),
                     MAXULONG_PTR,
                     &WorkingSetSize);
        if (!NT_SUCCESS(Status))
            return Status;
        Config->Modes[Index].AllocationSlabSize =
            min(WorkingSetSize, SOFTGPU_MAX_ALLOCATION_SLAB_SIZE);
    }

    /*
     * The common four-surface minimum covers scanout work, while the root
     * adapter also keeps compositor buffers and redirected windows resident.
     * Scale that desktop working set with the current mode.  The global cap
     * remains authoritative for large modes and avoids an excessive
     * contiguous allocation on either 32-bit or 64-bit systems.
     */
    Status = SoftGpu2dComputeAllocationSlabSize(
                 Config->Width,
                 Config->Height,
                 SoftGpuWorkingSurfaceCount(Config->Width, Config->Height),
                 MAXULONG_PTR,
                 &WorkingSetSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Config->MinimumAllocationSlabSize =
        min(WorkingSetSize, SOFTGPU_MAX_ALLOCATION_SLAB_SIZE);

    return STATUS_SUCCESS;
}

ULONG
SoftGpuPlatformDmaBufferPrivateDataSize(VOID)
{
    return 0;
}

ULONG
SoftGpuPlatformDmaBufferSegmentSet(VOID)
{
    return 0;
}

/* From here on the desktop is drawn in memory that nothing shows, and the memory of the screen is left alone */
static NTSTATUS
SoftGpuRootLeaveScreen(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const INBV_SCREEN_GIVEN_UP *GivenUp)
{
    PSOFTGPU_ROOT_SHADOW Shadow;
    PVOID Mapping = NULL;
    SIZE_T MappingSize;
    PVOID Copy = NULL;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Device->Magic == SOFTGPU_DEVICE_MAGIC);
    ASSERT(!Device->PlatformDirectScanout);

    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;
    (VOID)KeWaitForSingleObject(&Device->ScanoutMutex, Executive, KernelMode, FALSE, NULL);
    (VOID)KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL);

    Shadow = Device->PlatformContext;
    ASSERT(Device->Scanout == NULL || Device->ScanoutShadowed == (Shadow != NULL));
    MappingSize = Shadow != NULL ? Shadow->FrameBufferSize : Device->ScanoutSize;
    if (Device->Scanout != NULL &&
        !Device->ScanoutGivenUp &&
        InbvScreenMemoryOverlaps(GivenUp, (ULONG64)Device->ScanoutPhys.QuadPart, MappingSize))
    {
        if (Shadow == NULL && Device->BlankedScanout == NULL)
        {
            Copy = ExAllocatePoolWithTag(NonPagedPool, MappingSize, SOFTGPU_POOL_TAG);
            if (Copy == NULL)
                Status = STATUS_INSUFFICIENT_RESOURCES;
            else
                RtlZeroMemory(Copy, MappingSize);
        }
        if (NT_SUCCESS(Status))
        {
            InterlockedExchange(&SoftGpuScreenGivenUp, 1);
            InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);
            KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
            Device->ScanoutGivenUp = TRUE;
            if (Shadow != NULL)
            {
                Mapping = Shadow->FrameBuffer;
                Shadow->FrameBuffer = NULL;
            }
            else if (Copy != NULL)
            {
                Mapping = Device->Scanout;
                Device->Scanout = Copy;
            }
            else
            {
                Mapping = Device->BlankedScanout;
                Device->BlankedScanout = NULL;
            }
            KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
            ASSERT(Mapping != NULL);
            KeMemoryBarrier();
        }
    }

    KeReleaseMutex(&Device->PointerMutex, FALSE);
    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
    ExReleaseRundownProtection(&Device->ScanoutRundown);

    if (Mapping != NULL)
    {
        MmUnmapIoSpace(Mapping, MappingSize);
        DPRINT1("SOFTGPU: the screen at 0x%I64x has another owner, the desktop goes on without it\n",
                Device->ScanoutPhys.QuadPart);
    }
    return Status;
}

static VOID
NTAPI
SoftGpuRootScreenGivenUp(
    _In_opt_ PVOID CallbackContext,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    PINBV_SCREEN_GIVEN_UP GivenUp = Argument1;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Argument2);
    ASSERT(CallbackContext != NULL);
    ASSERT(GivenUp != NULL);

    Status = SoftGpuRootLeaveScreen(CallbackContext, GivenUp);
    if (!NT_SUCCESS(Status))
        GivenUp->Status = Status;
}

NTSTATUS
SoftGpuPlatformStartScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(INBV_SCREEN_GIVEN_UP_CALLBACK);
    INBV_SCREEN_GIVEN_UP GivenUp = { 0, MAXULONG64, STATUS_SUCCESS };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PCALLBACK_OBJECT Callback;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->ScreenOwnerRegistration == NULL);

    if (Device->Scanout == NULL)
        return STATUS_NOT_SUPPORTED;

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ExCreateCallback(&Callback, &ObjectAttributes, FALSE, TRUE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SOFTGPU: no notice when the screen gets another owner (0x%08lX)\n", Status);
        return Status;
    }
    Device->ScreenOwnerRegistration = ExRegisterCallback(Callback, SoftGpuRootScreenGivenUp, Device);
    ObDereferenceObject(Callback);
    if (Device->ScreenOwnerRegistration == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    /* A screen given up after this display asked where it is, but before it could be told */
    if (Device->FirmwareScreen && !SoftGpuRootHasFirmwareScreen())
        return SoftGpuRootLeaveScreen(Device, &GivenUp);
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuPlatformStopScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PSOFTGPU_ROOT_SHADOW Shadow;

    if (Device == NULL)
        return STATUS_SUCCESS;

    if (Device->ScreenOwnerRegistration != NULL)
    {
        ExUnregisterCallback(Device->ScreenOwnerRegistration);
        Device->ScreenOwnerRegistration = NULL;
    }
    if (Device->PlatformContext == NULL)
        return STATUS_SUCCESS;

    Shadow = Device->PlatformContext;
    Device->PlatformContext = NULL;
    SoftGpuFreeRootShadow(Shadow);
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuPlatformSetPrimary(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ PHYSICAL_ADDRESS PrimaryAddress,
    _In_ ULONG Pitch,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ BOOLEAN Visible)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PrimaryAddress);
    UNREFERENCED_PARAMETER(Pitch);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    UNREFERENCED_PARAMETER(Visible);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformPresentDisplayOnly(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PresentDisplayOnly);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformUpdatePointer(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    UNREFERENCED_PARAMETER(Device);
    return STATUS_NOT_SUPPORTED;
}

VOID
SoftGpuPlatformScanoutWritten(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const RECT *Rect)
{
    PSOFTGPU_ROOT_SHADOW Shadow;
    LONG Left;
    LONG Top;
    LONG Right;
    LONG Bottom;
    LONG FrameLeft;
    LONG FrameTop;
    LONG FrameRight;
    LONG FrameBottom;
    LONG_PTR Step;
    LONG X;
    LONG Y;
    ULONG Byte;
    BOOLEAN Direct;

    if (Device == NULL || Rect == NULL || Device->PlatformContext == NULL)
        return;

    Shadow = Device->PlatformContext;
    if (Shadow->FrameBuffer == NULL)
        return;
    Left = max(Rect->left, 0);
    Top = max(Rect->top, 0);
    Right = min(Rect->right, (LONG)Shadow->Width);
    Bottom = min(Rect->bottom, (LONG)Shadow->Height);
    switch (Shadow->Rotation)
    {
        case LoaderFramebufferRotation90:
            FrameLeft = (LONG)Shadow->Height - Bottom;
            FrameTop = Left;
            FrameRight = (LONG)Shadow->Height - Top;
            FrameBottom = Right;
            Step = -(LONG_PTR)Shadow->Width;
            break;

        case LoaderFramebufferRotation180:
            FrameLeft = (LONG)Shadow->Width - Right;
            FrameTop = (LONG)Shadow->Height - Bottom;
            FrameRight = (LONG)Shadow->Width - Left;
            FrameBottom = (LONG)Shadow->Height - Top;
            Step = -1;
            break;

        case LoaderFramebufferRotation270:
            FrameLeft = Top;
            FrameTop = (LONG)Shadow->Width - Right;
            FrameRight = Bottom;
            FrameBottom = (LONG)Shadow->Width - Left;
            Step = (LONG_PTR)Shadow->Width;
            break;

        default:
            FrameLeft = Left;
            FrameTop = Top;
            FrameRight = Right;
            FrameBottom = Bottom;
            Step = 1;
            break;
    }

    Direct = Shadow->BytesPerPixel == sizeof(ULONG) &&
             Shadow->RedSize == 8 && Shadow->RedPosition == 16 &&
             Shadow->GreenSize == 8 && Shadow->GreenPosition == 8 &&
             Shadow->BlueSize == 8 && Shadow->BluePosition == 0;
    for (Y = FrameTop; Y < FrameBottom; Y++)
    {
        LONG_PTR Index = SoftGpuRootShadowIndex(Shadow, FrameLeft, Y);
        PUCHAR Destination = Shadow->FrameBuffer + (SIZE_T)Y * Shadow->Pitch +
                             (SIZE_T)FrameLeft * Shadow->BytesPerPixel;

        if (Direct)
        {
            PULONG Pixels = (PULONG)Destination;

            for (X = FrameLeft; X < FrameRight; X++)
            {
                *Pixels++ = Shadow->Shadow[Index] & 0x00FFFFFF;
                Index += Step;
            }
            continue;
        }

        if (Shadow->BytesPerPixel == sizeof(ULONG))
        {
            PULONG Pixels = (PULONG)Destination;

            for (X = FrameLeft; X < FrameRight; X++)
            {
                ULONG Pixel = Shadow->Shadow[Index];

                *Pixels++ = Shadow->Channel[0][(Pixel >> 16) & 0xFF] | Shadow->Channel[1][(Pixel >> 8) & 0xFF] |
                            Shadow->Channel[2][Pixel & 0xFF];
                Index += Step;
            }
            continue;
        }

        for (X = FrameLeft; X < FrameRight; X++)
        {
            ULONG Pixel = Shadow->Shadow[Index];
            ULONG Value = Shadow->Channel[0][(Pixel >> 16) & 0xFF] | Shadow->Channel[1][(Pixel >> 8) & 0xFF] |
                          Shadow->Channel[2][Pixel & 0xFF];

            for (Byte = 0; Byte < Shadow->BytesPerPixel; Byte++)
                Destination[Byte] = (UCHAR)(Value >> (Byte * 8));
            Destination += Shadow->BytesPerPixel;
            Index += Step;
        }
    }
}

VOID
SoftGpuPlatformFillNodeMetadata(
    _In_ ULONG NodeOrdinal,
    _Out_ DXGKARG_GETNODEMETADATA *GetNodeMetadata)
{
    static const WCHAR FriendlyName[] = L"3D";

    UNREFERENCED_PARAMETER(NodeOrdinal);
    GetNodeMetadata->EngineType = DXGK_ENGINE_TYPE_3D;
    RtlCopyMemory(GetNodeMetadata->FriendlyName, FriendlyName, sizeof(FriendlyName));
}

VOID
SoftGpuPlatformInitializeTiming(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    if (Device == NULL)
        return;

    InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);
#if defined(_M_IX86) || defined(_M_AMD64)
    /* A changing VGA status bit is a capability probe, not an assumption. */
    if (SoftGpuPlatformWaitForRetraceState(FALSE) &&
        SoftGpuPlatformWaitForRetraceState(TRUE))
    {
        InterlockedExchange(&Device->ScanoutVBlankAvailable, 1);
    }
#endif
}

BOOLEAN
SoftGpuPlatformWaitForVerticalBlank(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    if (Device == NULL ||
        InterlockedCompareExchange(
            &Device->ScanoutVBlankAvailable, 0, 0) == 0)
    {
        return FALSE;
    }

#if defined(_M_IX86) || defined(_M_AMD64)
    /* Start at the leading edge, leaving a full scan period for the copy. */
    if (SoftGpuPlatformWaitForRetraceState(FALSE) &&
        SoftGpuPlatformWaitForRetraceState(TRUE))
    {
        return TRUE;
    }
#endif

    /* Do not impose a timeout on every later present if timing disappears. */
    InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);
    return FALSE;
}

NTSTATUS
SoftGpuPlatformQueryScanLine(
    _In_ PSOFTGPU_DEVICE Device,
    _Inout_ PDXGKARG_GETSCANLINE GetScanLine)
{
    if (Device == NULL || GetScanLine == NULL ||
        GetScanLine->VidPnTargetId != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

#if defined(_M_IX86) || defined(_M_AMD64)
    if (InterlockedCompareExchange(
            &Device->ScanoutVBlankAvailable, 0, 0) != 0)
    {
        GetScanLine->ScanLine = 0;
        GetScanLine->InVerticalBlank =
            (READ_PORT_UCHAR(SOFTGPU_VGA_INPUT_STATUS_1) &
             SOFTGPU_VGA_VERTICAL_RETRACE) != 0;
        return STATUS_SUCCESS;
    }
#endif

    return STATUS_NOT_SUPPORTED;
}

MEMORY_CACHING_TYPE
SoftGpuPlatformSegmentCacheType(VOID)
{
    return MmCached;
}

NTSTATUS
SoftGpuPlatformSetDisplayPower(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ BOOLEAN On)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(On);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformQueryDescriptor(
    _In_ PSOFTGPU_DEVICE Device,
    _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    ULONG Length;

    if (Device->EdidLength == 0)
        return STATUS_MONITOR_NO_DESCRIPTOR;
    if (DeviceDescriptor->DescriptorOffset >= Device->EdidLength)
        return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
    if (DeviceDescriptor->DescriptorBuffer == NULL)
        return STATUS_INVALID_PARAMETER;

    Length = min(DeviceDescriptor->DescriptorLength, Device->EdidLength - DeviceDescriptor->DescriptorOffset);
    RtlCopyMemory(DeviceDescriptor->DescriptorBuffer, Device->Edid + DeviceDescriptor->DescriptorOffset, Length);
    DeviceDescriptor->DescriptorLength = Length;
    return STATUS_SUCCESS;
}
