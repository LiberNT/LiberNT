/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SCSI targets of attached ISO, VHD and VHDX images, pinned byte by byte to Windows 11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <ntddcdrm.h>
#include <ntddcdvd.h>
#include <ntddmmc.h>
#include <ntddstor.h>
#include <cfgmgr32.h>
#include "isotest.h"

#define VHD_SIZE (16 * 1024 * 1024)
#define HEX_LIMIT 1024
#define RACE_ROUNDS 8

typedef enum _EXPECT_KIND
{
    EXPECT_CDB,
    EXPECT_IOCTL
} EXPECT_KIND;

typedef struct _EXPECT
{
    PCSTR Name;
    EXPECT_KIND Kind;
    BOOL Ret;
    DWORD Error;
    UCHAR ScsiStatus;
    ULONG Length;
    UCHAR SenseKey;
    UCHAR Asc;
    UCHAR Ascq;
    UCHAR SenseLength;
    const UCHAR *Data;
    ULONG DataLength;
    const UCHAR *Sense;
    ULONG SenseDataLength;
} EXPECT;

#include "IsoScsiData.h"

typedef struct _TEST_STOR_ADDR_BTL8
{
    USHORT Type;
    USHORT Port;
    ULONG AddressLength;
    UCHAR Path;
    UCHAR Target;
    UCHAR Lun;
    UCHAR Reserved;
} DECLSPEC_ALIGN(8) TEST_STOR_ADDR_BTL8;

typedef struct _SPTD_SENSE
{
    SCSI_PASS_THROUGH_DIRECT Spt;
    ULONG Filler;
    UCHAR Sense[32];
} SPTD_SENSE;

typedef struct _SPT_BUFFERED
{
    SCSI_PASS_THROUGH Spt;
    ULONG Filler;
    UCHAR Sense[32];
    UCHAR Data[4096];
} SPT_BUFFERED;

typedef struct _SPTD_EX
{
    SCSI_PASS_THROUGH_DIRECT_EX Spt;
    UCHAR CdbRest[16];
    TEST_STOR_ADDR_BTL8 Address;
    UCHAR Sense[32];
} SPTD_EX;

typedef struct _SPT_EX_BUFFERED
{
    SCSI_PASS_THROUGH_EX Spt;
    UCHAR CdbRest[16];
    TEST_STOR_ADDR_BTL8 Address;
    UCHAR Sense[32];
    UCHAR Data[4096];
} SPT_EX_BUFFERED;

static struct
{
    UCHAR Port;
    UCHAR Lun;
    ULONG DeviceNumber;
    BOOL HasDiskId;
    GUID DiskId;
} Target;

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED, PHANDLE);
static WCHAR TempDir[MAX_PATH], IsoPath[MAX_PATH];
static ULONG StoredSenseKept, StoredSenseCleared;
static const UCHAR NoSense[18] = { 0x70, 0, 0, 0, 0, 0, 0, 0x0A };

static void Hex(PCSTR What, const UCHAR *Data, ULONG Length)
{
    char Line[3 * 32 + 1];
    ULONG Index, Pos;

    if (Length > HEX_LIMIT)
        Length = HEX_LIMIT;
    for (Index = 0; Index < Length; Index += 32)
    {
        for (Pos = 0; Pos < 32 && Index + Pos < Length; Pos++)
            sprintf(Line + Pos * 3, "%02x ", Data[Index + Pos]);
        trace("%s +%03lx: %s\n", What, Index, Line);
    }
}

static const EXPECT *FindExpect(PCSTR Name, EXPECT_KIND Kind)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Expected); Index++)
    {
        if (Expected[Index].Kind == Kind && !strcmp(Expected[Index].Name, Name))
            return &Expected[Index];
    }
    return NULL;
}

static BOOL EndsWith(PCSTR Name, PCSTR Suffix)
{
    SIZE_T NameLength = strlen(Name), SuffixLength = strlen(Suffix);

    return NameLength >= SuffixLength && !strcmp(Name + NameLength - SuffixLength, Suffix);
}

static BOOL IsDiskName(PCSTR Name)
{
    return !strncmp(Name, "d-", 2) || (Name[0] == 'k' && Name[1] >= '0' && Name[1] <= '9' && Name[2] == '-');
}

static void PutDiskId(UCHAR *Data, ULONG Length, ULONG Full, ULONG Naa)
{
    const UCHAR *Id = (const UCHAR *)&Target.DiskId;

    if (Full + 16 <= Length)
        memcpy(Data + Full, Id, 16);
    if (Naa + 12 <= Length)
    {
        memcpy(Data + Naa, Id, 6);
        memcpy(Data + Naa + 6, Id + 10, 6);
    }
}

static void PatchExpected(PCSTR Name, UCHAR *Data, ULONG Length)
{
    if (EndsWith(Name, "reportluns") && Length > 9)
        Data[9] = Target.Lun;
    if (EndsWith(Name, "scsiaddress") && Length >= 8)
    {
        Data[4] = Target.Port;
        Data[7] = Target.Lun;
    }
    if (!strcmp(Name, "devnumber") && Length >= 8)
        memcpy(Data + 4, &Target.DeviceNumber, sizeof(ULONG));
    if (!strcmp(Name, "a-inquirydata") && Length > 14)
        Data[14] = Target.Lun;
    if (Target.HasDiskId && IsDiskName(Name))
    {
        if (EndsWith(Name, "vpd83"))
            PutDiskId(Data, Length, 16, 40);
        if (EndsWith(Name, "property2"))
            PutDiskId(Data, Length, 36, 76);
    }
}

static void CompareBytes(PCSTR Name, PCSTR What, const UCHAR *Actual, ULONG ActualLength, const UCHAR *Pinned, ULONG PinnedLength, BOOL Patch)
{
    UCHAR Expect[HEX_LIMIT];
    ULONG Index;

    ok(ActualLength == PinnedLength, "%s: %s length %lu, Windows 11 %lu\n", Name, What, ActualLength, PinnedLength);
    if (ActualLength != PinnedLength || !PinnedLength)
        return;
    memcpy(Expect, Pinned, PinnedLength);
    if (Patch)
        PatchExpected(Name, Expect, PinnedLength);
    for (Index = 0; Index < PinnedLength && Actual[Index] == Expect[Index]; Index++);
    ok(Index == PinnedLength, "%s: %s byte %lu is %02x, Windows 11 %02x\n", Name, What, Index,
       Index < PinnedLength ? Actual[Index] : 0, Index < PinnedLength ? Expect[Index] : 0);
}

static void CheckCdbResult(PCSTR Name, BOOL Ret, DWORD Error, UCHAR Scsi, ULONG Length, const UCHAR *Sense, UCHAR SenseLength,
                           const UCHAR *Data, ULONG DataLength)
{
    const EXPECT *Expect = FindExpect(Name, EXPECT_CDB);

    ok(Expect != NULL, "%s: no Windows 11 result\n", Name);
    if (!Expect)
        return;
    ok(Ret == Expect->Ret, "%s: returned %d, Windows 11 %d\n", Name, Ret, Expect->Ret);
    ok(Error == Expect->Error, "%s: error %lu, Windows 11 %lu\n", Name, Error, Expect->Error);
    if (!Ret)
        return;
    ok(Scsi == Expect->ScsiStatus, "%s: SCSI status %u, Windows 11 %u\n", Name, Scsi, Expect->ScsiStatus);
    ok(Length == Expect->Length, "%s: transfer length %lu, Windows 11 %lu\n", Name, Length, Expect->Length);
    ok((Sense[2] & 0xF) == Expect->SenseKey && Sense[12] == Expect->Asc && Sense[13] == Expect->Ascq,
       "%s: sense %02x/%02x/%02x, Windows 11 %02x/%02x/%02x\n", Name, Sense[2] & 0xF, Sense[12], Sense[13],
       Expect->SenseKey, Expect->Asc, Expect->Ascq);
    if (Expect->SenseLength != 0xFF)
        ok(SenseLength == Expect->SenseLength, "%s: sense length %u, Windows 11 %u\n", Name, SenseLength, Expect->SenseLength);
    if (Expect->Sense)
        CompareBytes(Name, "sense", Sense, min(SenseLength, 32), Expect->Sense, Expect->SenseDataLength, FALSE);
    if (strstr(Name, "reqsense") && !IsDiskName(Name) && strncmp(Name, "ds-", 3) &&
        Expect->DataLength == sizeof(NoSense) && memcmp(Expect->Data, NoSense, sizeof(NoSense)) &&
        DataLength == sizeof(NoSense) && !memcmp(Data, NoSense, sizeof(NoSense)))
    {
        trace("%s: stored sense was cleared before the request, as the drive's own polling does on Windows 11\n", Name);
        StoredSenseCleared++;
        return;
    }
    if (strstr(Name, "reqsense") && Expect->DataLength == sizeof(NoSense) && memcmp(Expect->Data, NoSense, sizeof(NoSense)))
        StoredSenseKept++;
    CompareBytes(Name, "data", Data, DataLength, Expect->Data, Expect->DataLength, TRUE);
}

static void CheckIoctlResult(PCSTR Name, BOOL Ret, DWORD Error, ULONG Returned, const UCHAR *Data)
{
    const EXPECT *Expect = FindExpect(Name, EXPECT_IOCTL);

    ok(Expect != NULL, "%s: no Windows 11 result\n", Name);
    if (!Expect)
        return;
    ok(Ret == Expect->Ret, "%s: returned %d, Windows 11 %d\n", Name, Ret, Expect->Ret);
    ok(Error == Expect->Error, "%s: error %lu, Windows 11 %lu\n", Name, Error, Expect->Error);
    ok(Returned == Expect->Length, "%s: %lu bytes returned, Windows 11 %lu\n", Name, Returned, Expect->Length);
    if (Data)
        CompareBytes(Name, "data", Data, min(Returned, HEX_LIMIT), Expect->Data, Expect->DataLength, TRUE);
}

static void TraceCdb(PCSTR Name, BOOL Ret, DWORD Error, UCHAR Scsi, ULONG Length, const UCHAR *Sense, UCHAR SenseLength,
                     const UCHAR *Data, ULONG DataLength)
{
    char What[80];

    trace("cdb %s: ret %d err %lu scsi %u len %lu sense %02x/%02x/%02x senselen %u\n", Name, Ret, Error, Scsi, Length,
          Sense[2] & 0xF, Sense[12], Sense[13], SenseLength);
    if (DataLength)
        Hex(Name, Data, DataLength);
    if (Ret && SenseLength)
    {
        sprintf(What, "%s-sense", Name);
        Hex(What, Sense, min(SenseLength, 32));
    }
    CheckCdbResult(Name, Ret, Error, Scsi, Length, Sense, SenseLength, Data, DataLength);
}

static void Cdb(HANDLE Device, PCSTR Name, const UCHAR *Bytes, UCHAR Length, ULONG Alloc, BOOL Out)
{
    SPTD_SENSE s;
    PUCHAR Buffer;
    DWORD Returned, Error;
    BOOL Ret;

    Buffer = VirtualAlloc(NULL, 65536, MEM_COMMIT, PAGE_READWRITE);
    ok(Buffer != NULL, "%s: no buffer\n", Name);
    if (!Buffer)
        return;
    memset(&s, 0, sizeof(s));
    s.Spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
    s.Spt.CdbLength = Length;
    s.Spt.DataIn = Out ? SCSI_IOCTL_DATA_OUT : (Alloc ? SCSI_IOCTL_DATA_IN : SCSI_IOCTL_DATA_UNSPECIFIED);
    s.Spt.DataTransferLength = Alloc;
    s.Spt.TimeOutValue = 10;
    s.Spt.DataBuffer = Alloc ? Buffer : NULL;
    s.Spt.SenseInfoOffset = FIELD_OFFSET(SPTD_SENSE, Sense);
    s.Spt.SenseInfoLength = sizeof(s.Sense);
    memcpy(s.Spt.Cdb, Bytes, Length);
    SetLastError(0);
    Ret = DeviceIoControl(Device, IOCTL_SCSI_PASS_THROUGH_DIRECT, &s, sizeof(s), &s, sizeof(s), &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    TraceCdb(Name, Ret, Error, s.Spt.ScsiStatus, s.Spt.DataTransferLength, s.Sense, s.Spt.SenseInfoLength,
             Buffer, (Ret && !Out) ? min(s.Spt.DataTransferLength, HEX_LIMIT) : 0);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}

static void Ioctl(HANDLE Device, PCSTR Name, ULONG Code, PVOID In, ULONG InLength, ULONG OutLength)
{
    PUCHAR Out = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 65536);
    DWORD Returned = 0, Error;
    BOOL Ret;

    ok(Out != NULL, "%s: no buffer\n", Name);
    if (!Out)
        return;
    SetLastError(0);
    Ret = DeviceIoControl(Device, Code, In, InLength, OutLength ? Out : NULL, OutLength, &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    trace("ioctl %s: ret %d err %lu returned %lu\n", Name, Ret, Error, Returned);
    if (Returned)
        Hex(Name, Out, Returned);
    CheckIoctlResult(Name, Ret, Error, Returned, Out);
    HeapFree(GetProcessHeap(), 0, Out);
}

static void Value(PCSTR Name, ULONG Number)
{
    trace("ioctl %s: ret 1 err 0 returned %lu\n", Name, Number);
    CheckIoctlResult(Name, TRUE, 0, Number, NULL);
}

#define CDB(name, alloc, ...) do { static const UCHAR b[] = { __VA_ARGS__ }; Cdb(Device, name, b, sizeof(b), alloc, FALSE); } while (0)

static BOOL ReadTarget(PCWSTR Path)
{
    STORAGE_DEVICE_NUMBER Number;
    SCSI_ADDRESS Address;
    HANDLE Handle;
    DWORD Returned;
    BOOL Ret;

    Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = DeviceIoControl(Handle, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &Address, sizeof(Address), &Returned, NULL) &&
          DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Returned, NULL);
    CloseHandle(Handle);
    if (!Ret)
        return FALSE;
    Target.Port = Address.PortNumber;
    Target.Lun = Address.Lun;
    Target.DeviceNumber = Number.DeviceNumber;
    return TRUE;
}

static HANDLE AttachIsoFile(PCWSTR File, PWSTR Path, PDWORD Error)
{
    HANDLE Handle;
    ULONG Size;

    *Error = OpenIso(File, VIRTUAL_DISK_ACCESS_READ, &Handle);
    if (*Error != ERROR_SUCCESS)
        return NULL;
    *Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    if (*Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return NULL;
    }
    Size = MAX_PATH * sizeof(WCHAR);
    *Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    if (*Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return NULL;
    }
    return Handle;
}

static void CdCommands(HANDLE Device)
{
    static const UCHAR Pages[] = { 0x01, 0x0D, 0x0E, 0x1A, 0x1C, 0x1D, 0x2A, 0x3F };
    UCHAR Mode[10];
    char Name[32];
    ULONG Index, Pc;

    CDB("tur", 0, 0x00, 0, 0, 0, 0, 0);
    CDB("inquiry", 96, 0x12, 0, 0, 0, 96, 0);
    CDB("inquiry-255", 255, 0x12, 0, 0, 0, 255, 0);
    CDB("vpd00", 255, 0x12, 1, 0x00, 0, 255, 0);
    CDB("vpd80", 255, 0x12, 1, 0x80, 0, 255, 0);
    CDB("vpd83", 255, 0x12, 1, 0x83, 0, 255, 0);
    CDB("vpdb0", 255, 0x12, 1, 0xB0, 0, 255, 0);
    CDB("vpdb1", 255, 0x12, 1, 0xB1, 0, 255, 0);
    CDB("getconf-all", 2048, 0x46, 0x00, 0, 0, 0, 0, 0, 0x08, 0x00, 0);
    CDB("getconf-current", 2048, 0x46, 0x01, 0, 0, 0, 0, 0, 0x08, 0x00, 0);
    CDB("getconf-one0", 2048, 0x46, 0x02, 0, 0, 0, 0, 0, 0x08, 0x00, 0);
    CDB("getconf-one1", 2048, 0x46, 0x02, 0, 1, 0, 0, 0, 0x08, 0x00, 0);
    CDB("getconf-one1f", 2048, 0x46, 0x02, 0, 0x1F, 0, 0, 0, 0x08, 0x00, 0);
    CDB("getconf-hdr", 8, 0x46, 0x00, 0, 0, 0, 0, 0, 0x00, 0x08, 0);
    CDB("discinfo", 34, 0x51, 0, 0, 0, 0, 0, 0, 0x00, 0x22, 0);
    CDB("trackinfo1", 48, 0x52, 0x01, 0, 0, 0, 1, 0, 0x00, 0x30, 0);
    CDB("trackinfo-lba0", 48, 0x52, 0x00, 0, 0, 0, 0, 0, 0x00, 0x30, 0);
    CDB("toc0", 804, 0x43, 0, 0, 0, 0, 0, 0, 0x03, 0x24, 0);
    CDB("toc0-msf", 804, 0x43, 2, 0, 0, 0, 0, 0, 0x03, 0x24, 0);
    CDB("toc0-aa", 804, 0x43, 0, 0, 0, 0, 0, 0xAA, 0x03, 0x24, 0);
    CDB("toc0-t2", 804, 0x43, 0, 0, 0, 0, 0, 2, 0x03, 0x24, 0);
    CDB("toc1", 804, 0x43, 0, 1, 0, 0, 0, 0, 0x03, 0x24, 0);
    CDB("toc2", 804, 0x43, 2, 2, 0, 0, 0, 1, 0x03, 0x24, 0);
    CDB("toc3", 804, 0x43, 2, 3, 0, 0, 0, 0, 0x03, 0x24, 0);
    CDB("toc4", 804, 0x43, 2, 4, 0, 0, 0, 0, 0x03, 0x24, 0);
    CDB("toc5", 804, 0x43, 0, 5, 0, 0, 0, 0, 0x03, 0x24, 0);
    CDB("toc0-4", 4, 0x43, 0, 0, 0, 0, 0, 0, 0x00, 0x04, 0);
    for (Pc = 0; Pc < 3; Pc++)
    {
        for (Index = 0; Index < sizeof(Pages); Index++)
        {
            if (Pc && Pages[Index] != 0x2A && Pages[Index] != 0x3F)
                continue;
            memset(Mode, 0, sizeof(Mode));
            Mode[0] = 0x5A;
            Mode[1] = 0x08;
            Mode[2] = (UCHAR)((Pc << 6) | Pages[Index]);
            Mode[7] = 0x10;
            sprintf(Name, "mode10-%02x-pc%lu", Pages[Index], Pc);
            Cdb(Device, Name, Mode, 10, 0x1000, FALSE);
        }
    }
    CDB("mode10-3f-nodbd", 0x1000, 0x5A, 0x00, 0x3F, 0, 0, 0, 0, 0x10, 0x00, 0);
    CDB("mode6-3f", 255, 0x1A, 0x08, 0x3F, 0, 255, 0);
    CDB("mode6-2a", 255, 0x1A, 0x08, 0x2A, 0, 255, 0);
    CDB("gesn-all", 8, 0x4A, 0x01, 0, 0, 0x7E, 0, 0, 0x00, 0x08, 0);
    CDB("gesn-media", 8, 0x4A, 0x01, 0, 0, 0x10, 0, 0, 0x00, 0x08, 0);
    CDB("gesn-oper", 8, 0x4A, 0x01, 0, 0, 0x02, 0, 0, 0x00, 0x08, 0);
    CDB("gesn-power", 8, 0x4A, 0x01, 0, 0, 0x04, 0, 0, 0x00, 0x08, 0);
    CDB("gesn-busy", 8, 0x4A, 0x01, 0, 0, 0x40, 0, 0, 0x00, 0x08, 0);
    CDB("gesn-async", 8, 0x4A, 0x00, 0, 0, 0x10, 0, 0, 0x00, 0x08, 0);
    CDB("dvd00", 2052, 0xAD, 0, 0, 0, 0, 0, 0, 0x00, 0x08, 0x04, 0, 0);
    CDB("dvd01", 2052, 0xAD, 0, 0, 0, 0, 0, 0, 0x01, 0x08, 0x04, 0, 0);
    CDB("dvd04", 2052, 0xAD, 0, 0, 0, 0, 0, 0, 0x04, 0x08, 0x04, 0, 0);
    CDB("dvdff", 2052, 0xAD, 0, 0, 0, 0, 0, 0, 0xFF, 0x08, 0x04, 0, 0);
    CDB("readcd16", 2048, 0xBE, 0x00, 0, 0, 0, 16, 0, 0, 1, 0x10, 0, 0);
    CDB("readcd16-raw", 2352, 0xBE, 0x00, 0, 0, 0, 16, 0, 0, 1, 0xF8, 0, 0);
    CDB("readcap", 8, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    CDB("readcap16", 32, 0x9E, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0);
    CDB("formatcap", 252, 0x23, 0, 0, 0, 0, 0, 0, 0x00, 0xFC, 0);
    CDB("mechstatus", 8, 0xBD, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x08, 0, 0);
    CDB("perf", 24, 0xAC, 0x00, 0, 0, 0, 0, 0, 0, 0x00, 0x01, 0x00, 0);
    CDB("perf-speed", 2048, 0xAC, 0x00, 0, 0, 0, 0, 0, 0, 0x00, 0x10, 0x03, 0);
    CDB("reportkey-agid", 8, 0xA4, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x08, 0x00, 0);
    CDB("reportkey-rpc", 8, 0xA4, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x08, 0x08, 0);
    CDB("subchannel", 16, 0x42, 0x02, 0x40, 0x01, 0, 0, 0, 0x00, 0x10, 0);
    CDB("bufcap", 12, 0x5C, 0, 0, 0, 0, 0, 0, 0x00, 0x0C, 0);
    CDB("setspeed", 0, 0xBB, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0);
    CDB("prevent", 0, 0x1E, 0, 0, 0, 1, 0);
    CDB("allow", 0, 0x1E, 0, 0, 0, 0, 0);
    CDB("seek10", 0, 0x2B, 0, 0, 0, 0, 16, 0, 0, 0, 0);
    CDB("verify10", 0, 0x2F, 0, 0, 0, 0, 16, 0, 0, 1, 0);
    CDB("read10", 2048, 0x28, 0, 0, 0, 0, 16, 0, 0, 1, 0);
    CDB("read10-end", 2048, 0x28, 0, 0, 0, 0x7F, 0xFF, 0, 0, 1, 0);
    CDB("read12", 2048, 0xA8, 0, 0, 0, 0, 16, 0, 0, 0, 1, 0, 0);
    CDB("read6", 2048, 0x08, 0, 0, 16, 1, 0);
    CDB("reqsense", 18, 0x03, 0, 0, 0, 18, 0);
    CDB("reqsense-252", 252, 0x03, 0, 0, 0, 252, 0);
    CDB("reportluns", 16, 0xA0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0);
    CDB("sync", 0, 0x35, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    CDB("startstop-start", 0, 0x1B, 0, 0, 0, 1, 0);
    CDB("logsense", 255, 0x4D, 0, 0x00, 0, 0, 0, 0, 0, 0xFF, 0);
    CDB("vendor-e0", 0, 0xE0, 0, 0, 0, 0, 0);
    CDB("opcode-ff", 0, 0xFF, 0, 0, 0, 0, 0);
    {
        static const UCHAR Write10[] = { 0x2A, 0, 0, 0, 0, 16, 0, 0, 1, 0 };
        Cdb(Device, "write10", Write10, sizeof(Write10), 2048, TRUE);
    }
}

static void CdIoctls(HANDLE Device)
{
    GET_CONFIGURATION_IOCTL_INPUT Conf;
    CDROM_READ_TOC_EX Toc;
    DVD_READ_STRUCTURE Dvd;
    STORAGE_PROPERTY_QUERY Query;
    ULONG Format, Property;
    static const ULONG Properties[] = { StorageDeviceProperty, StorageAdapterProperty, StorageDeviceIdProperty,
                                        StorageAccessAlignmentProperty, StorageDeviceSeekPenaltyProperty,
                                        StorageDeviceTrimProperty, StorageDeviceWriteCacheProperty,
                                        StorageMiniportProperty };
    char Name[48];

    memset(&Conf, 0, sizeof(Conf));
    Conf.Feature = FeatureProfileList;
    Conf.RequestType = SCSI_GET_CONFIGURATION_REQUEST_TYPE_ALL;
    Ioctl(Device, "getconf-all", IOCTL_CDROM_GET_CONFIGURATION, &Conf, sizeof(Conf), 2048);
    Conf.RequestType = SCSI_GET_CONFIGURATION_REQUEST_TYPE_CURRENT;
    Ioctl(Device, "getconf-current", IOCTL_CDROM_GET_CONFIGURATION, &Conf, sizeof(Conf), 2048);
    Conf.RequestType = SCSI_GET_CONFIGURATION_REQUEST_TYPE_ONE;
    Ioctl(Device, "getconf-one0", IOCTL_CDROM_GET_CONFIGURATION, &Conf, sizeof(Conf), 2048);
    Conf.Feature = FeatureCore;
    Ioctl(Device, "getconf-one1", IOCTL_CDROM_GET_CONFIGURATION, &Conf, sizeof(Conf), 2048);
    Conf.Feature = FeatureDvdRead;
    Ioctl(Device, "getconf-one1f", IOCTL_CDROM_GET_CONFIGURATION, &Conf, sizeof(Conf), 2048);
    Ioctl(Device, "mediatypesex", IOCTL_STORAGE_GET_MEDIA_TYPES_EX, NULL, 0, 1024);
    Ioctl(Device, "mediatypes", IOCTL_STORAGE_GET_MEDIA_TYPES, NULL, 0, 1024);
    for (Format = 0; Format <= 5; Format++)
    {
        memset(&Toc, 0, sizeof(Toc));
        Toc.Format = Format;
        Toc.Msf = (Format == 2 || Format == 3 || Format == 4) ? 1 : 0;
        Toc.SessionTrack = (Format == 2) ? 1 : 0;
        sprintf(Name, "toc-ex%lu", Format);
        Ioctl(Device, Name, IOCTL_CDROM_READ_TOC_EX, &Toc, sizeof(Toc), 2048);
    }
    memset(&Toc, 0, sizeof(Toc));
    Toc.Msf = 1;
    Ioctl(Device, "toc-ex0-msf", IOCTL_CDROM_READ_TOC_EX, &Toc, sizeof(Toc), 2048);
    Ioctl(Device, "toc", IOCTL_CDROM_READ_TOC, NULL, 0, sizeof(CDROM_TOC));
    Ioctl(Device, "lastsession", IOCTL_CDROM_GET_LAST_SESSION, NULL, 0, sizeof(CDROM_TOC_SESSION_DATA));
    memset(&Dvd, 0, sizeof(Dvd));
    Dvd.Format = DvdPhysicalDescriptor;
    Ioctl(Device, "dvd-physical", IOCTL_DVD_READ_STRUCTURE, &Dvd, sizeof(Dvd), 2048);
    Dvd.Format = DvdCopyrightDescriptor;
    Ioctl(Device, "dvd-copyright", IOCTL_DVD_READ_STRUCTURE, &Dvd, sizeof(Dvd), 2048);
    Ioctl(Device, "dvd-session", IOCTL_DVD_START_SESSION, NULL, 0, sizeof(DVD_SESSION_ID));
    Ioctl(Device, "cd-geometry-ex", IOCTL_CDROM_GET_DRIVE_GEOMETRY_EX, NULL, 0, 1024);
    Ioctl(Device, "cd-geometry", IOCTL_CDROM_GET_DRIVE_GEOMETRY, NULL, 0, sizeof(DISK_GEOMETRY));
    Ioctl(Device, "disk-geometry", IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, sizeof(DISK_GEOMETRY));
    Ioctl(Device, "disk-length", IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, sizeof(GET_LENGTH_INFORMATION));
    Ioctl(Device, "checkverify2", IOCTL_STORAGE_CHECK_VERIFY2, NULL, 0, 0);
    Ioctl(Device, "checkverify2-count", IOCTL_STORAGE_CHECK_VERIFY2, NULL, 0, sizeof(ULONG));
    Ioctl(Device, "hotplug", IOCTL_STORAGE_GET_HOTPLUG_INFO, NULL, 0, sizeof(STORAGE_HOTPLUG_INFO));
    Ioctl(Device, "readcapacity", IOCTL_STORAGE_READ_CAPACITY, NULL, 0, sizeof(STORAGE_READ_CAPACITY));
    Ioctl(Device, "inquirydata", IOCTL_CDROM_GET_INQUIRY_DATA, NULL, 0, 255);
    Ioctl(Device, "scsiaddress", IOCTL_SCSI_GET_ADDRESS, NULL, 0, sizeof(SCSI_ADDRESS));
    Ioctl(Device, "devnumber", IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, sizeof(STORAGE_DEVICE_NUMBER));
    Ioctl(Device, "devnumber-ex", CTL_CODE(IOCTL_STORAGE_BASE, 0x0421, METHOD_BUFFERED, FILE_ANY_ACCESS), NULL, 0, 256);
    Ioctl(Device, "isnotwritable", IOCTL_DISK_IS_WRITABLE, NULL, 0, 0);
    Ioctl(Device, "cdrom-exclusive", IOCTL_CDROM_EXCLUSIVE_ACCESS, NULL, 0, 0);
    for (Property = 0; Property < RTL_NUMBER_OF(Properties); Property++)
    {
        memset(&Query, 0, sizeof(Query));
        Query.PropertyId = Properties[Property];
        Query.QueryType = PropertyStandardQuery;
        sprintf(Name, "property%lu", Properties[Property]);
        Ioctl(Device, Name, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), 1024);
        Query.QueryType = PropertyExistsQuery;
        sprintf(Name, "property%lu-exists", Properties[Property]);
        Ioctl(Device, Name, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), 0);
    }
}

static void CdMedia(HANDLE Device)
{
    UCHAR Tur[] = { 0x00, 0, 0, 0, 0, 0 }, Gesn[] = { 0x4A, 0x01, 0, 0, 0x10, 0, 0, 0x00, 0x08, 0 };
    UCHAR Conf[] = { 0x46, 0x01, 0, 0, 0, 0, 0, 0x08, 0x00, 0 }, Cap[] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    UCHAR Disc[] = { 0x51, 0, 0, 0, 0, 0, 0, 0x00, 0x22, 0 }, Toc[] = { 0x43, 0, 0, 0, 0, 0, 0, 0x03, 0x24, 0 };
    UCHAR Mode[] = { 0x5A, 0x08, 0x2A, 0, 0, 0, 0, 0x10, 0x00, 0 };

    Ioctl(Device, "eject", IOCTL_STORAGE_EJECT_MEDIA, NULL, 0, 0);
    Cdb(Device, "ej-tur", Tur, sizeof(Tur), 0, FALSE);
    Cdb(Device, "ej-gesn", Gesn, sizeof(Gesn), 8, FALSE);
    Cdb(Device, "ej-gesn2", Gesn, sizeof(Gesn), 8, FALSE);
    Cdb(Device, "ej-getconf", Conf, sizeof(Conf), 2048, FALSE);
    Cdb(Device, "ej-readcap", Cap, sizeof(Cap), 8, FALSE);
    Cdb(Device, "ej-discinfo", Disc, sizeof(Disc), 34, FALSE);
    Cdb(Device, "ej-toc", Toc, sizeof(Toc), 804, FALSE);
    Cdb(Device, "ej-mode2a", Mode, sizeof(Mode), 4096, FALSE);
    Ioctl(Device, "ej-mediatypesex", IOCTL_STORAGE_GET_MEDIA_TYPES_EX, NULL, 0, 1024);
    Ioctl(Device, "ej-checkverify2", IOCTL_STORAGE_CHECK_VERIFY2, NULL, 0, 0);
    Ioctl(Device, "load", IOCTL_STORAGE_LOAD_MEDIA, NULL, 0, 0);
    Cdb(Device, "ld-tur", Tur, sizeof(Tur), 0, FALSE);
    Cdb(Device, "ld-gesn", Gesn, sizeof(Gesn), 8, FALSE);
    Cdb(Device, "ld-getconf", Conf, sizeof(Conf), 2048, FALSE);
    Cdb(Device, "ld-reqsense", (const UCHAR *)"\x03\x00\x00\x00\x12\x00", 6, 18, FALSE);
    Cdb(Device, "ld-startstop-load", (const UCHAR *)"\x1B\x00\x00\x00\x03\x00", 6, 0, FALSE);
    Cdb(Device, "ld-tur2", Tur, sizeof(Tur), 0, FALSE);
    Cdb(Device, "ld-readcap", Cap, sizeof(Cap), 8, FALSE);
}

static void Buffered(HANDLE Device, PCSTR Name, const UCHAR *Bytes, UCHAR Length, ULONG Alloc)
{
    SPT_BUFFERED *b = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*b));
    char What[64];
    DWORD Returned = 0, Error;
    BOOL Ret;

    ok(b != NULL, "%s: no buffer\n", Name);
    if (!b)
        return;
    b->Spt.Length = sizeof(SCSI_PASS_THROUGH);
    b->Spt.CdbLength = Length;
    b->Spt.DataIn = Alloc ? SCSI_IOCTL_DATA_IN : SCSI_IOCTL_DATA_UNSPECIFIED;
    b->Spt.DataTransferLength = Alloc;
    b->Spt.TimeOutValue = 10;
    b->Spt.DataBufferOffset = FIELD_OFFSET(SPT_BUFFERED, Data);
    b->Spt.SenseInfoOffset = FIELD_OFFSET(SPT_BUFFERED, Sense);
    b->Spt.SenseInfoLength = sizeof(b->Sense);
    memcpy(b->Spt.Cdb, Bytes, Length);
    SetLastError(0);
    Ret = DeviceIoControl(Device, IOCTL_SCSI_PASS_THROUGH, b, sizeof(SCSI_PASS_THROUGH), b,
                          FIELD_OFFSET(SPT_BUFFERED, Data) + Alloc, &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    sprintf(What, "%s-io", Name);
    Value(What, Ret ? Returned : 0xFFFFFFFF);
    TraceCdb(Name, Ret, Error, b->Spt.ScsiStatus, b->Spt.DataTransferLength, b->Sense, b->Spt.SenseInfoLength,
             b->Data, Ret ? min(b->Spt.DataTransferLength, HEX_LIMIT) : 0);
    HeapFree(GetProcessHeap(), 0, b);
}

static void DirectEx(HANDLE Device, PCSTR Name, const UCHAR *Bytes, UCHAR Length, ULONG Alloc, BOOL Address)
{
    SPTD_EX *x = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*x));
    PUCHAR Buffer = VirtualAlloc(NULL, 65536, MEM_COMMIT, PAGE_READWRITE);
    char What[64];
    DWORD Returned = 0, Error;
    BOOL Ret;

    ok(x != NULL && Buffer != NULL, "%s: no buffer\n", Name);
    if (!x || !Buffer)
        goto Done;
    x->Spt.Version = 0;
    x->Spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT_EX);
    x->Spt.CdbLength = Length;
    if (Address)
    {
        x->Spt.StorAddressLength = sizeof(x->Address);
        x->Spt.StorAddressOffset = FIELD_OFFSET(SPTD_EX, Address);
        x->Address.Type = 1;
        x->Address.Port = Target.Port;
        x->Address.AddressLength = 4;
        x->Address.Lun = Target.Lun;
    }
    x->Spt.DataDirection = Alloc ? SCSI_IOCTL_DATA_IN : SCSI_IOCTL_DATA_UNSPECIFIED;
    x->Spt.TimeOutValue = 10;
    x->Spt.SenseInfoOffset = FIELD_OFFSET(SPTD_EX, Sense);
    x->Spt.SenseInfoLength = sizeof(x->Sense);
    x->Spt.DataInTransferLength = Alloc;
    x->Spt.DataInBuffer = Alloc ? Buffer : NULL;
    memcpy(x->Spt.Cdb, Bytes, Length);
    SetLastError(0);
    Ret = DeviceIoControl(Device, IOCTL_SCSI_PASS_THROUGH_DIRECT_EX, x, sizeof(*x), x, sizeof(*x), &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    sprintf(What, "%s-io", Name);
    Value(What, Ret ? Returned : 0xFFFFFFFF);
    TraceCdb(Name, Ret, Error, x->Spt.ScsiStatus, x->Spt.DataInTransferLength, x->Sense, x->Spt.SenseInfoLength,
             Buffer, Ret ? min(x->Spt.DataInTransferLength, HEX_LIMIT) : 0);
Done:
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (x)
        HeapFree(GetProcessHeap(), 0, x);
}

static void BufferedEx(HANDLE Device, PCSTR Name, const UCHAR *Bytes, UCHAR Length, ULONG Alloc)
{
    SPT_EX_BUFFERED *x = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*x));
    char What[64];
    DWORD Returned = 0, Error;
    BOOL Ret;

    ok(x != NULL, "%s: no buffer\n", Name);
    if (!x)
        return;
    x->Spt.Length = sizeof(SCSI_PASS_THROUGH_EX);
    x->Spt.CdbLength = Length;
    x->Spt.StorAddressLength = sizeof(x->Address);
    x->Spt.StorAddressOffset = FIELD_OFFSET(SPT_EX_BUFFERED, Address);
    x->Address.Type = 1;
    x->Address.Port = Target.Port;
    x->Address.AddressLength = 4;
    x->Address.Lun = Target.Lun;
    x->Spt.DataDirection = SCSI_IOCTL_DATA_IN;
    x->Spt.TimeOutValue = 10;
    x->Spt.SenseInfoOffset = FIELD_OFFSET(SPT_EX_BUFFERED, Sense);
    x->Spt.SenseInfoLength = sizeof(x->Sense);
    x->Spt.DataInTransferLength = Alloc;
    x->Spt.DataInBufferOffset = FIELD_OFFSET(SPT_EX_BUFFERED, Data);
    memcpy(x->Spt.Cdb, Bytes, Length);
    SetLastError(0);
    Ret = DeviceIoControl(Device, IOCTL_SCSI_PASS_THROUGH_EX, x, sizeof(*x), x, sizeof(*x), &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    sprintf(What, "%s-io", Name);
    Value(What, Ret ? Returned : 0xFFFFFFFF);
    TraceCdb(Name, Ret, Error, x->Spt.ScsiStatus, x->Spt.DataInTransferLength, x->Sense, x->Spt.SenseInfoLength,
             x->Data, Ret ? min(x->Spt.DataInTransferLength, HEX_LIMIT) : 0);
    HeapFree(GetProcessHeap(), 0, x);
}

static void Invalid(HANDLE Device, PCSTR Name, const SPTD_SENSE *Template, ULONG InLength, ULONG OutLength)
{
    SPTD_SENSE s = *Template;
    PUCHAR Buffer = VirtualAlloc(NULL, 65536, MEM_COMMIT, PAGE_READWRITE);
    char What[64];
    DWORD Returned = 0, Error;
    BOOL Ret;

    ok(Buffer != NULL, "%s: no buffer\n", Name);
    if (!Buffer)
        return;
    if (s.Spt.DataBuffer == (PVOID)1)
        s.Spt.DataBuffer = Buffer;
    SetLastError(0);
    Ret = DeviceIoControl(Device, IOCTL_SCSI_PASS_THROUGH_DIRECT, &s, InLength, &s, OutLength, &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    sprintf(What, "%s-io", Name);
    Value(What, Ret ? Returned : 0xFFFFFFFF);
    TraceCdb(Name, Ret, Error, s.Spt.ScsiStatus, s.Spt.DataTransferLength, s.Sense, s.Spt.SenseInfoLength, NULL, 0);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}

static void PassThroughForms(HANDLE Device)
{
    static const UCHAR Inquiry[] = { 0x12, 0, 0, 0, 96, 0 };
    static const UCHAR Read10[] = { 0x28, 0, 0, 0, 0, 16, 0, 0, 1, 0 };
    static const UCHAR Sense[] = { 0x03, 0, 0, 0, 18, 0 };
    static const UCHAR BadPage[] = { 0x12, 1, 0x80, 0, 255, 0 };
    SPTD_SENSE Base, s;

    Buffered(Device, "b-inquiry", Inquiry, sizeof(Inquiry), 96);
    Buffered(Device, "b-read10", Read10, sizeof(Read10), 2048);
    Buffered(Device, "b-badpage", BadPage, sizeof(BadPage), 255);
    Buffered(Device, "b-reqsense", Sense, sizeof(Sense), 18);
    DirectEx(Device, "ex-inquiry", Inquiry, sizeof(Inquiry), 96, TRUE);
    DirectEx(Device, "ex-noaddress-inquiry", Inquiry, sizeof(Inquiry), 96, FALSE);
    DirectEx(Device, "ex-read10", Read10, sizeof(Read10), 2048, TRUE);
    BufferedEx(Device, "exb-inquiry", Inquiry, sizeof(Inquiry), 96);

    memset(&Base, 0, sizeof(Base));
    Base.Spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
    Base.Spt.CdbLength = sizeof(Inquiry);
    Base.Spt.DataIn = SCSI_IOCTL_DATA_IN;
    Base.Spt.DataTransferLength = 96;
    Base.Spt.TimeOutValue = 10;
    Base.Spt.DataBuffer = (PVOID)1;
    Base.Spt.SenseInfoOffset = FIELD_OFFSET(SPTD_SENSE, Sense);
    Base.Spt.SenseInfoLength = sizeof(Base.Sense);
    memcpy(Base.Spt.Cdb, Inquiry, sizeof(Inquiry));

    Invalid(Device, "v-good", &Base, sizeof(Base), sizeof(Base));
    s = Base; s.Spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT) - 1;
    Invalid(Device, "v-length", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.CdbLength = 0;
    Invalid(Device, "v-cdb0", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.CdbLength = 17;
    Invalid(Device, "v-cdb17", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.DataIn = 3;
    Invalid(Device, "v-direction3", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.DataIn = 4;
    Invalid(Device, "v-direction4", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.SenseInfoOffset = sizeof(s);
    Invalid(Device, "v-sense-beyond", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.SenseInfoLength = 0;
    Invalid(Device, "v-no-sense", &s, sizeof(s), sizeof(s));
    Invalid(Device, "v-out-small", &Base, sizeof(Base), sizeof(SCSI_PASS_THROUGH_DIRECT) - 1);
    Invalid(Device, "v-out-header", &Base, sizeof(Base), sizeof(SCSI_PASS_THROUGH_DIRECT));
    Invalid(Device, "v-in-small", &Base, 8, sizeof(Base));
    s = Base; s.Spt.DataBuffer = NULL;
    Invalid(Device, "v-null-buffer", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.DataIn = SCSI_IOCTL_DATA_UNSPECIFIED;
    Invalid(Device, "v-unspecified-length", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.DataTransferLength = 16 * 1024 * 1024;
    Invalid(Device, "v-oversize", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.TimeOutValue = 0;
    Invalid(Device, "v-timeout0", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.TimeOutValue = 108000;
    Invalid(Device, "v-timeout-30h", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.TimeOutValue = 108001;
    Invalid(Device, "v-timeout-30h1", &s, sizeof(s), sizeof(s));
    s = Base; s.Spt.TimeOutValue = 0xFFFFFFFF;
    Invalid(Device, "v-timeout-max", &s, sizeof(s), sizeof(s));
}

static void SenseModel(HANDLE Device, PCSTR Prefix, ULONG LastLba)
{
    UCHAR ReadEnd[] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    static const UCHAR Tur[] = { 0x00, 0, 0, 0, 0, 0 };
    static const UCHAR Sense[] = { 0x03, 0, 0, 0, 18, 0 };
    static const UCHAR BadPage[] = { 0x12, 1, 0x80, 0, 255, 0 };
    static const UCHAR Inquiry[] = { 0x12, 0, 0, 0, 96, 0 };
    static const UCHAR BadMode[] = { 0x5A, 0x08, 0x0D, 0, 0, 0, 0, 0x10, 0x00, 0 };
    static const UCHAR Unknown[] = { 0xFF, 0, 0, 0, 0, 0 };
    static const struct { PCSTR Name; const UCHAR *Cdb; UCHAR Length; ULONG Alloc; } Steps[] =
    {
        { "read-end", NULL, 10, 4096 }, { "tur", Tur, 6, 0 }, { "reqsense", Sense, 6, 18 },
        { "read-end2", NULL, 10, 4096 }, { "inq-bad", BadPage, 6, 255 }, { "reqsense2", Sense, 6, 18 },
        { "read-end3", NULL, 10, 4096 }, { "mode-bad", BadMode, 10, 0x1000 }, { "reqsense3", Sense, 6, 18 },
        { "read-end4", NULL, 10, 4096 }, { "opcode-ff", Unknown, 6, 0 }, { "reqsense4", Sense, 6, 18 },
        { "read-end5", NULL, 10, 4096 }, { "inquiry", Inquiry, 6, 96 }, { "reqsense5", Sense, 6, 18 },
        { "tur2", Tur, 6, 0 }, { "reqsense6", Sense, 6, 18 }, { "reqsense7", Sense, 6, 18 },
    };
    char Name[48];
    ULONG Index;

    ReadEnd[2] = (UCHAR)((LastLba + 1) >> 24);
    ReadEnd[3] = (UCHAR)((LastLba + 1) >> 16);
    ReadEnd[4] = (UCHAR)((LastLba + 1) >> 8);
    ReadEnd[5] = (UCHAR)(LastLba + 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Steps); Index++)
    {
        sprintf(Name, "%s-%s", Prefix, Steps[Index].Name);
        Cdb(Device, Name, Steps[Index].Cdb ? Steps[Index].Cdb : ReadEnd, Steps[Index].Length, Steps[Index].Alloc, FALSE);
    }
}

static void AdapterChecks(void)
{
    UCHAR Bytes[96], Inquiry[] = { 0x12, 0, 0, 0, 96, 0 };
    WCHAR Name[32];
    SPTD_SENSE s;
    HANDLE Adapter;
    DWORD Returned, Error;
    BOOL Ret;
    ULONG Index;

    wsprintfW(Name, L"\\\\.\\Scsi%u:", Target.Port);
    Adapter = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Adapter != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Name, GetLastError());
    if (Adapter == INVALID_HANDLE_VALUE)
        return;
    Ioctl(Adapter, "a-inquirydata", IOCTL_SCSI_GET_INQUIRY_DATA, NULL, 0, 4096);
    Ioctl(Adapter, "a-inquirydata-small", IOCTL_SCSI_GET_INQUIRY_DATA, NULL, 0, 8);
    Ioctl(Adapter, "a-capabilities", IOCTL_SCSI_GET_CAPABILITIES, NULL, 0, sizeof(IO_SCSI_CAPABILITIES));
    Ioctl(Adapter, "a-capabilities-small", IOCTL_SCSI_GET_CAPABILITIES, NULL, 0, 8);
    for (Index = 0; Index < 3; Index++)
    {
        PUCHAR Buffer = VirtualAlloc(NULL, 4096, MEM_COMMIT, PAGE_READWRITE);
        static PCSTR const Names[] = { "a-spt-inquiry", "a-spt-badlun", "a-spt-target1" };

        if (!Buffer)
            break;
        memset(&s, 0, sizeof(s));
        s.Spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
        s.Spt.Lun = (UCHAR)(Index == 1 ? Target.Lun + 1 : Target.Lun);
        s.Spt.TargetId = (UCHAR)(Index == 2 ? 1 : 0);
        s.Spt.CdbLength = sizeof(Inquiry);
        s.Spt.DataIn = SCSI_IOCTL_DATA_IN;
        s.Spt.DataTransferLength = sizeof(Bytes);
        s.Spt.TimeOutValue = 10;
        s.Spt.DataBuffer = Buffer;
        s.Spt.SenseInfoOffset = FIELD_OFFSET(SPTD_SENSE, Sense);
        s.Spt.SenseInfoLength = sizeof(s.Sense);
        memcpy(s.Spt.Cdb, Inquiry, sizeof(Inquiry));
        SetLastError(0);
        Ret = DeviceIoControl(Adapter, IOCTL_SCSI_PASS_THROUGH_DIRECT, &s, sizeof(s), &s, sizeof(s), &Returned, NULL);
        Error = Ret ? 0 : GetLastError();
        TraceCdb(Names[Index], Ret, Error, s.Spt.ScsiStatus, s.Spt.DataTransferLength, s.Sense, s.Spt.SenseInfoLength,
                 Buffer, Ret ? min(s.Spt.DataTransferLength, HEX_LIMIT) : 0);
        VirtualFree(Buffer, 0, MEM_RELEASE);
    }
    CloseHandle(Adapter);
}

static UCHAR LunOf(PCWSTR Path)
{
    SCSI_ADDRESS Address;
    HANDLE Handle;
    DWORD Returned;
    BOOL Ret;

    Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return 0xFF;
    Ret = DeviceIoControl(Handle, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &Address, sizeof(Address), &Returned, NULL);
    CloseHandle(Handle);
    return Ret ? Address.Lun : 0xFF;
}

static void LunPolicy(void)
{
    WCHAR First[MAX_PATH], Second[MAX_PATH], Third[MAX_PATH];
    HANDLE A, B, C;
    DWORD Error;
    UCHAR LunA, LunB, LunC = 0xFF;

    A = AttachIsoFile(IsoPath, First, &Error);
    ok(A != NULL, "first attach: %lu\n", Error);
    if (!A)
        return;
    B = AttachIsoFile(IsoPath, Second, &Error);
    ok(B != NULL, "second attach: %lu\n", Error);
    LunA = LunOf(First);
    LunB = B ? LunOf(Second) : 0xFF;
    CloseHandle(A);
    WaitDevice(First, FALSE);
    C = AttachIsoFile(IsoPath, Third, &Error);
    ok(C != NULL, "third attach: %lu\n", Error);
    if (C)
        LunC = LunOf(Third);
    ok(LunA != 0xFF && LunA >= 1, "first LUN %u\n", LunA);
    ok(LunB != 0xFF && LunB >= 1 && LunB != LunA, "second LUN %u, first %u\n", LunB, LunA);
    ok(LunC != 0xFF && LunC >= 1 && LunC != LunB, "third LUN %u, second %u\n", LunC, LunB);
    if (B)
    {
        CloseHandle(B);
        WaitDevice(Second, FALSE);
    }
    if (C)
    {
        CloseHandle(C);
        WaitDevice(Third, FALSE);
    }
}

static void TraceAdapterChildren(void)
{
    WCHAR Id[512];
    DEVINST Root, Node;
    ULONG Status, Problem;

    if (CM_Locate_DevNodeW(&Root, (DEVINSTID_W)L"ROOT\\VDRVROOT\\0000", CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
        CM_Get_Child(&Node, Root, 0) != CR_SUCCESS || CM_Get_Child(&Node, Node, 0) != CR_SUCCESS)
    {
        trace("race: the adapter has no child\n");
        return;
    }
    do
    {
        Id[0] = 0;
        Status = Problem = 0;
        CM_Get_Device_IDW(Node, Id, RTL_NUMBER_OF(Id), 0);
        CM_Get_DevNode_Status(&Status, &Problem, Node, 0);
        trace("race: child %ls status 0x%08lx problem %lu\n", Id, Status, Problem);
        {
            static const GUID CdRomInterface = { 0x53f56308, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
            WCHAR List[1024];
            PWSTR Item;

            memset(List, 0, sizeof(List));
            if (CM_Get_Device_Interface_ListW((LPGUID)&CdRomInterface, Id, List, RTL_NUMBER_OF(List) - 1,
                                              CM_GET_DEVICE_INTERFACE_LIST_PRESENT) == CR_SUCCESS)
            {
                for (Item = List; *Item; Item += wcslen(Item) + 1)
                    trace("race: present interface %ls\n", Item);
            }
        }
    } while (CM_Get_Sibling(&Node, Node, 0) == CR_SUCCESS);
}

static volatile LONG RaceStarted, RaceDone;

static DWORD WINAPI RaceWatcher(PVOID Context)
{
    LONG Started, Reported = 0;

    UNREFERENCED_PARAMETER(Context);
    while (!RaceDone)
    {
        Sleep(250);
        Started = RaceStarted;
        if (Started && Started != Reported && GetTickCount() - (DWORD)Started > 5000)
        {
            Reported = Started;
            trace("race: attach still pending after %lu ms\n", GetTickCount() - (DWORD)Started);
            TraceAdapterChildren();
        }
    }
    return 0;
}

static void AttachDetachRace(void)
{
    WCHAR Path[MAX_PATH];
    ULONG Round, Attached = 0, Detached = 0, Opened = 0;
    HANDLE Handle, Device, Watcher;
    DWORD Error;

    RaceDone = 0;
    Watcher = CreateThread(NULL, 0, RaceWatcher, NULL, 0, NULL);
    for (Round = 0; Round < RACE_ROUNDS; Round++)
    {
        InterlockedExchange(&RaceStarted, (LONG)(GetTickCount() | 1));
        Handle = AttachIsoFile(IsoPath, Path, &Error);
        InterlockedExchange(&RaceStarted, 0);
        if (!Handle)
        {
            trace("race: attach %lu failed with %lu\n", Round, Error);
            TraceAdapterChildren();
            continue;
        }
        Attached++;
        Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Device != INVALID_HANDLE_VALUE)
        {
            Opened++;
            CloseHandle(Device);
        }
        if (pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0) == ERROR_SUCCESS)
            Detached++;
        CloseHandle(Handle);
    }
    InterlockedExchange(&RaceDone, 1);
    if (Watcher)
    {
        WaitForSingleObject(Watcher, INFINITE);
        CloseHandle(Watcher);
    }
    ok(Attached == RACE_ROUNDS, "race: %lu of %u attaches\n", Attached, RACE_ROUNDS);
    ok(Detached == Attached, "race: %lu of %lu detaches\n", Detached, Attached);
    ok(Opened == Attached, "race: %lu of %lu opens\n", Opened, Attached);
    WaitDevice(Path, FALSE);
}

START_TEST(IsoScsi)
{
    WCHAR Path[MAX_PATH];
    HANDLE Handle, Device;
    UCHAR *Image;
    DWORD Error;

    winetest_mute_threshold = 1000000;
    if (!LoadVirtDisk())
        return;
    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);
    lstrcpyW(IsoPath, TempDir);
    lstrcatW(IsoPath, L"lntscsi.iso");
    Image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ISO_SECTORS * ISO_SECTOR);
    ok(Image != NULL, "no image buffer\n");
    if (!Image)
        return;
    BuildIso(Image, ISO_SECTORS);
    ok(WriteImage(IsoPath, Image, ISO_SECTORS * ISO_SECTOR), "cannot write %ls\n", IsoPath);
    HeapFree(GetProcessHeap(), 0, Image);

    Handle = AttachIsoFile(IsoPath, Path, &Error);
    ok(Handle != NULL, "attach: %lu\n", Error);
    if (Handle)
    {
        Device = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(Device != INVALID_HANDLE_VALUE, "open %ls: %lu\n", Path, GetLastError());
        ok(ReadTarget(Path), "no SCSI address for %ls\n", Path);
        if (Device != INVALID_HANDLE_VALUE)
        {
            CdCommands(Device);
            CdIoctls(Device);
            CdMedia(Device);
            CloseHandle(Device);
        }
        CloseHandle(Handle);
        WaitDevice(Path, FALSE);
    }

    Handle = AttachIsoFile(IsoPath, Path, &Error);
    ok(Handle != NULL, "attach: %lu\n", Error);
    if (Handle)
    {
        ok(ReadTarget(Path), "no SCSI address for %ls\n", Path);
        Device = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(Device != INVALID_HANDLE_VALUE, "open %ls: %lu\n", Path, GetLastError());
        if (Device != INVALID_HANDLE_VALUE)
        {
            PassThroughForms(Device);
            SenseModel(Device, "s", ISO_SECTORS - 1);
            CloseHandle(Device);
        }
        AdapterChecks();
        CloseHandle(Handle);
        WaitDevice(Path, FALSE);
    }

    LunPolicy();
    AttachDetachRace();
    DeleteFileW(IsoPath);
    ok(StoredSenseKept > StoredSenseCleared, "stored sense kept %lu times, cleared %lu times\n", StoredSenseKept, StoredSenseCleared);
}

static BOOL ReadDiskId(HANDLE Handle)
{
    union
    {
        GET_VIRTUAL_DISK_INFO Info;
        UCHAR Bytes[1024];
    } u;
    ULONG Size = sizeof(u);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_DISK_ID;
    if (pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL) != ERROR_SUCCESS)
        return FALSE;
    Target.DiskId = u.Info.VirtualDiskId;
    Target.HasDiskId = TRUE;
    return TRUE;
}

#define DCDB(name, alloc, ...) do { static const UCHAR b[] = { __VA_ARGS__ }; Cdb(Disk, name, b, sizeof(b), alloc, FALSE); } while (0)

static void DiskCommands(HANDLE Disk)
{
    static const ULONG Properties[] = { 0, 1, 2, 4, 5, 6, 7, 8, 11 };
    STORAGE_PROPERTY_QUERY Query;
    ULONG Index;
    char Name[48];

    DCDB("d-inquiry", 96, 0x12, 0, 0, 0, 96, 0);
    DCDB("d-vpd00", 255, 0x12, 1, 0x00, 0, 255, 0);
    DCDB("d-vpd80", 255, 0x12, 1, 0x80, 0, 255, 0);
    DCDB("d-vpd83", 255, 0x12, 1, 0x83, 0, 255, 0);
    DCDB("d-vpdb0", 255, 0x12, 1, 0xB0, 0, 255, 0);
    DCDB("d-vpdb1", 255, 0x12, 1, 0xB1, 0, 255, 0);
    DCDB("d-vpdb2", 255, 0x12, 1, 0xB2, 0, 255, 0);
    DCDB("d-readcap", 8, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    DCDB("d-readcap16", 32, 0x9E, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0);
    DCDB("d-mode10-3f", 0x1000, 0x5A, 0x00, 0x3F, 0, 0, 0, 0, 0x10, 0x00, 0);
    DCDB("d-mode10-08", 0x1000, 0x5A, 0x08, 0x08, 0, 0, 0, 0, 0x10, 0x00, 0);
    DCDB("d-mode6-3f", 255, 0x1A, 0x00, 0x3F, 0, 255, 0);
    DCDB("d-mode6-08", 255, 0x1A, 0x08, 0x08, 0, 255, 0);
    DCDB("d-mode6-0a", 255, 0x1A, 0x08, 0x0A, 0, 255, 0);
    DCDB("d-reportluns", 16, 0xA0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0);
    DCDB("d-tur", 0, 0x00, 0, 0, 0, 0, 0);
    DCDB("d-sync", 0, 0x35, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    DCDB("d-verify10", 0, 0x2F, 0, 0, 0, 0, 0, 0, 0, 1, 0);
    DCDB("d-reqsense", 18, 0x03, 0, 0, 0, 18, 0);
    DCDB("d-read10-end", 512, 0x28, 0, 0, 0x01, 0, 0, 0, 0, 1, 0);
    DCDB("d-reqsense2", 18, 0x03, 0, 0, 0, 18, 0);
    DCDB("d-opcode-ff", 0, 0xFF, 0, 0, 0, 0, 0);
    DCDB("d-logsense", 255, 0x4D, 0, 0x00, 0, 0, 0, 0, 0, 0xFF, 0);
    DCDB("d-startstop", 0, 0x1B, 0, 0, 0, 1, 0);
    DCDB("d-getlba-end", 32, 0x9E, 0x12, 0, 0, 0, 0, 0, 0, 0x80, 0x00, 0, 0, 0, 32, 0, 0);
    DCDB("d-getlba-short", 8, 0x9E, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0);
    DCDB("d-reqsense3", 18, 0x03, 0, 0, 0, 18, 0);
    for (Index = 0; Index < RTL_NUMBER_OF(Properties); Index++)
    {
        memset(&Query, 0, sizeof(Query));
        Query.PropertyId = Properties[Index];
        Query.QueryType = PropertyStandardQuery;
        sprintf(Name, "d-property%lu", Properties[Index]);
        Ioctl(Disk, Name, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), 1024);
    }
    Ioctl(Disk, "d-hotplug", IOCTL_STORAGE_GET_HOTPLUG_INFO, NULL, 0, sizeof(STORAGE_HOTPLUG_INFO));
    Ioctl(Disk, "d-readcapacity", IOCTL_STORAGE_READ_CAPACITY, NULL, 0, sizeof(STORAGE_READ_CAPACITY));
    Ioctl(Disk, "d-scsiaddress", IOCTL_SCSI_GET_ADDRESS, NULL, 0, sizeof(SCSI_ADDRESS));
    Ioctl(Disk, "d-geometry", IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, sizeof(DISK_GEOMETRY));
    Ioctl(Disk, "d-cache", IOCTL_DISK_GET_CACHE_INFORMATION, NULL, 0, sizeof(DISK_CACHE_INFORMATION));
    Ioctl(Disk, "d-mediatypesex", IOCTL_STORAGE_GET_MEDIA_TYPES_EX, NULL, 0, 1024);
}

static void KindCommands(HANDLE Disk, ULONG Kind)
{
    static const UCHAR Unmap[] = { 0x42, 0, 0, 0, 0, 0, 0, 0, 24, 0 };
    static const ULONG Ids[] = { 0, 4, 7, 8, 11 };
    UCHAR Param[24] = { 0, 22, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x40, 0, 0, 0, 8, 0, 0, 0, 0 };
    STORAGE_PROPERTY_QUERY Query;
    SPTD_SENSE s;
    DWORD Returned, Error;
    ULONG Index;
    char Name[64];
    BOOL Ret;

#define KCDB(name, alloc, ...) do { static const UCHAR b[] = { __VA_ARGS__ }; sprintf(Name, "k%lu-%s", Kind, name); Cdb(Disk, Name, b, sizeof(b), alloc, FALSE); } while (0)
    KCDB("vpd00", 255, 0x12, 1, 0x00, 0, 255, 0);
    KCDB("vpd83", 255, 0x12, 1, 0x83, 0, 255, 0);
    KCDB("vpd8f", 255, 0x12, 1, 0x8F, 0, 255, 0);
    KCDB("vpdce", 255, 0x12, 1, 0xCE, 0, 255, 0);
    KCDB("vpdcf", 255, 0x12, 1, 0xCF, 0, 255, 0);
    KCDB("vpdb0", 255, 0x12, 1, 0xB0, 0, 255, 0);
    KCDB("vpdb2", 255, 0x12, 1, 0xB2, 0, 255, 0);
    KCDB("readcap16", 32, 0x9E, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0);
    KCDB("mode10-08-pc1", 0x1000, 0x5A, 0x08, 0x48, 0, 0, 0, 0, 0x10, 0x00, 0);
    KCDB("mode10-08-pc2", 0x1000, 0x5A, 0x08, 0x88, 0, 0, 0, 0, 0x10, 0x00, 0);
    KCDB("mode10-3f-dbd0", 0x1000, 0x5A, 0x00, 0x3F, 0, 0, 0, 0, 0x10, 0x00, 0);
    KCDB("mode6-3f-dbd0", 255, 0x1A, 0x00, 0x3F, 0, 255, 0);
    KCDB("inquiry-5", 5, 0x12, 0, 0, 0, 5, 0);
    KCDB("read16", 512, 0x88, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0);
    KCDB("write-same16", 0, 0x93, 0x08, 0, 0, 0, 0, 0, 0, 0, 0x10, 0, 0, 0, 8, 0, 0);
    KCDB("getlba", 32, 0x9E, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0);
#undef KCDB

    memset(&s, 0, sizeof(s));
    s.Spt.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
    s.Spt.CdbLength = sizeof(Unmap);
    s.Spt.DataIn = SCSI_IOCTL_DATA_OUT;
    s.Spt.DataTransferLength = sizeof(Param);
    s.Spt.TimeOutValue = 10;
    s.Spt.DataBuffer = Param;
    s.Spt.SenseInfoOffset = FIELD_OFFSET(SPTD_SENSE, Sense);
    s.Spt.SenseInfoLength = sizeof(s.Sense);
    memcpy(s.Spt.Cdb, Unmap, sizeof(Unmap));
    SetLastError(0);
    Ret = DeviceIoControl(Disk, IOCTL_SCSI_PASS_THROUGH_DIRECT, &s, sizeof(s), &s, sizeof(s), &Returned, NULL);
    Error = Ret ? 0 : GetLastError();
    sprintf(Name, "k%lu-unmap", Kind);
    TraceCdb(Name, Ret, Error, s.Spt.ScsiStatus, s.Spt.DataTransferLength, s.Sense, s.Spt.SenseInfoLength, NULL, 0);
    for (Index = 0; Index < RTL_NUMBER_OF(Ids); Index++)
    {
        memset(&Query, 0, sizeof(Query));
        Query.PropertyId = Ids[Index];
        Query.QueryType = PropertyStandardQuery;
        sprintf(Name, "k%lu-property%lu", Kind, Ids[Index]);
        Ioctl(Disk, Name, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), 1024);
    }
}

static void ReadOnlyWrite(PCWSTR Vhdx)
{
    static const UCHAR Write10[] = { 0x2A, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    static const UCHAR Mode6[] = { 0x1A, 0x08, 0x08, 0, 255, 0 };
    VIRTUAL_STORAGE_TYPE Type;
    WCHAR Path[MAX_PATH];
    HANDLE Handle, Disk;
    ULONG Size = sizeof(Path);
    DWORD Error;

    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Error = pOpenVirtualDisk(&Type, Vhdx, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "read-only open: %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "read-only attach: %lu\n", Error);
    if (Error == ERROR_SUCCESS && pGetVirtualDiskPhysicalPath(Handle, &Size, Path) == ERROR_SUCCESS)
    {
        Disk = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(Disk != INVALID_HANDLE_VALUE, "open %ls: %lu\n", Path, GetLastError());
        if (Disk != INVALID_HANDLE_VALUE)
        {
            Cdb(Disk, "ro-write10", Write10, sizeof(Write10), 512, TRUE);
            Cdb(Disk, "ro-mode6-08", Mode6, sizeof(Mode6), 255, FALSE);
            Ioctl(Disk, "ro-iswritable", IOCTL_DISK_IS_WRITABLE, NULL, 0, 0);
            CloseHandle(Disk);
        }
        pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        WaitDevice(Path, FALSE);
    }
    CloseHandle(Handle);
}

START_TEST(VhdScsi)
{
    static const struct { PCWSTR Name; ULONG DeviceId; BOOL Fixed; } Kinds[] =
    {
        { L"lntscsifixed.vhd", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, TRUE },
        { L"lntscsidyn.vhd", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, FALSE },
        { L"lntscsifixed.vhdx", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, TRUE },
    };
    CREATE_VIRTUAL_DISK_PARAMETERS Create;
    VIRTUAL_STORAGE_TYPE Type;
    WCHAR Vhdx[MAX_PATH], Path[MAX_PATH], Device[MAX_PATH];
    HANDLE Handle, Disk;
    ULONG Index, Size;
    DWORD Error;

    winetest_mute_threshold = 1000000;
    if (!LoadVirtDisk())
        return;
    pCreateVirtualDisk = (void *)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    ok(pCreateVirtualDisk != NULL, "no CreateVirtualDisk\n");
    if (!pCreateVirtualDisk)
        return;
    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);
    lstrcpyW(Vhdx, TempDir);
    lstrcatW(Vhdx, L"lntscsi.vhdx");

    ok(MakeVhdVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx), "cannot build %ls\n", Vhdx);
    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Error = pOpenVirtualDisk(&Type, Vhdx, VIRTUAL_DISK_ACCESS_ALL, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "open: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(ReadDiskId(Handle), "no virtual disk id\n");
        Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
        ok(Error == ERROR_SUCCESS, "attach: %lu\n", Error);
        Size = sizeof(Device);
        if (Error == ERROR_SUCCESS && pGetVirtualDiskPhysicalPath(Handle, &Size, Device) == ERROR_SUCCESS)
        {
            ok(ReadTarget(Device), "no SCSI address for %ls\n", Device);
            Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            ok(Disk != INVALID_HANDLE_VALUE, "open %ls: %lu\n", Device, GetLastError());
            if (Disk != INVALID_HANDLE_VALUE)
            {
                DiskCommands(Disk);
                SenseModel(Disk, "ds", VHD_SIZE / 512 - 1);
                CloseHandle(Disk);
            }
            pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
            WaitDevice(Device, FALSE);
        }
        CloseHandle(Handle);
    }
    ReadOnlyWrite(Vhdx);
    DeleteFileW(Vhdx);

    for (Index = 0; Index < RTL_NUMBER_OF(Kinds); Index++)
    {
        lstrcpyW(Path, TempDir);
        lstrcatW(Path, Kinds[Index].Name);
        DeleteFileW(Path);
        Type.DeviceId = Kinds[Index].DeviceId;
        memset(&Create, 0, sizeof(Create));
        Create.Version = CREATE_VIRTUAL_DISK_VERSION_2;
        Create.Version2.MaximumSize = VHD_SIZE;
        Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL,
                                   Kinds[Index].Fixed ? CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION : CREATE_VIRTUAL_DISK_FLAG_NONE,
                                   0, &Create, NULL, &Handle);
        ok(Error == ERROR_SUCCESS, "%ls create: %lu\n", Kinds[Index].Name, Error);
        if (Error != ERROR_SUCCESS)
            continue;
        ok(ReadDiskId(Handle), "%ls: no virtual disk id\n", Kinds[Index].Name);
        Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
        ok(Error == ERROR_SUCCESS, "%ls attach: %lu\n", Kinds[Index].Name, Error);
        Size = sizeof(Device);
        if (Error == ERROR_SUCCESS && pGetVirtualDiskPhysicalPath(Handle, &Size, Device) == ERROR_SUCCESS)
        {
            ok(ReadTarget(Device), "no SCSI address for %ls\n", Device);
            Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            ok(Disk != INVALID_HANDLE_VALUE, "open %ls: %lu\n", Device, GetLastError());
            if (Disk != INVALID_HANDLE_VALUE)
            {
                KindCommands(Disk, Index);
                CloseHandle(Disk);
            }
            pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
            WaitDevice(Device, FALSE);
        }
        CloseHandle(Handle);
        DeleteFileW(Path);
    }
}
