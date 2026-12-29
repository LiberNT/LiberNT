/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Read native images from the GPT boot volume after ExitBootServices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/miproc.h>
#include <ndk/rtlfuncs.h>
#include <ndk/halfuncs.h>
#include <ff.h>
#include <diskio.h>
#include "bootdisk.h"

#define KI_SECTOR_BYTES 512
#define KI_PAGE_SECTORS (PAGE_SIZE / KI_SECTOR_BYTES)

static ULONG64 KiFirstSector, KiVolumeSectors;
static FATFS KiBootVolume;
static DECLSPEC_ALIGN(8) UCHAR KiDiskPage[PAGE_SIZE];
PARTITION VolToPart[FF_VOLUMES] = {{0, 0}};

DWORD
get_fattime(VOID)
{
    TIME_FIELDS Time;

    if (!HalQueryRealTimeClock(&Time) || Time.Year < 1980 || Time.Year > 2107)
        return 0;
    return ((DWORD)(Time.Year - 1980) << 25) | (Time.Month << 21) | (Time.Day << 16) |
           (Time.Hour << 11) | (Time.Minute << 5) | (Time.Second >> 1);
}

PVOID
ff_memalloc(UINT Bytes)
{
    return MiKmAllocate(Bytes);
}

VOID
ff_memfree(PVOID Buffer)
{
    if (Buffer)
        MiKmFree(Buffer);
}

DSTATUS
disk_status(BYTE Drive)
{
    return !Drive && KiVolumeSectors ? STA_PROTECT : STA_NOINIT;
}

DSTATUS
disk_initialize(BYTE Drive)
{
    return disk_status(Drive);
}

DRESULT
disk_ioctl(BYTE Drive, BYTE Command, PVOID Buffer)
{
    if (disk_status(Drive) & STA_NOINIT)
        return RES_NOTRDY;
    if (Command == CTRL_SYNC)
        return RES_OK;
    if (!Buffer)
        return RES_PARERR;
    if (Command == GET_SECTOR_SIZE)
        *(WORD *)Buffer = KI_SECTOR_BYTES;
    else if (Command == GET_SECTOR_COUNT)
        *(LBA_t *)Buffer = KiVolumeSectors;
    else
        return RES_PARERR;
    return RES_OK;
}

DRESULT
disk_write(BYTE Drive, const BYTE *Buffer, LBA_t Sector, UINT Count)
{
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Sector);
    UNREFERENCED_PARAMETER(Count);
    return disk_status(Drive) & STA_NOINIT ? RES_NOTRDY : RES_WRPRT;
}

DRESULT
disk_read(BYTE Drive, BYTE *Buffer, LBA_t Sector, UINT Count)
{
    if (disk_status(Drive) & STA_NOINIT)
        return RES_NOTRDY;
    if (!Buffer || !KiBootDiskRange(KiVolumeSectors, Sector, Count))
        return RES_PARERR;
    while (Count)
    {
        ULONG Chunk = min(Count, KI_PAGE_SECTORS);

        if (!KiReadBootSectors(KiFirstSector + Sector, Chunk, Buffer))
            return RES_ERROR;
        Count -= Chunk;
        Sector += Chunk;
        Buffer += Chunk * KI_SECTOR_BYTES;
    }
    return RES_OK;
}

static ULONG64
KiLoadQword(const UCHAR *Bytes)
{
    ULONG64 Value;
    RtlCopyMemory(&Value, Bytes, sizeof(Value));
    return Value;
}

static ULONG
KiLoadDword(const UCHAR *Bytes)
{
    ULONG Value;
    RtlCopyMemory(&Value, Bytes, sizeof(Value));
    return Value;
}

static BOOLEAN
KiFindBootVolume(ULONG64 Capacity, const VOID *Signature)
{
    static const GUID BasicData = {0xebd0a0a2, 0xb9e5, 0x4433, {0x87, 0xc0, 0x68, 0xb6, 0xb7, 0x26, 0x99, 0xc7}};
    ULONG64 First, Last, Start = 0, End = 0, Table;
    ULONG Length, HeaderCrc, EntriesCrc, Crc = 0, Page, Index;

    ASSERT(!KiVolumeSectors);
    if (!KiReadBootSectors(1, 1, KiDiskPage) || memcmp(KiDiskPage, "EFI PART", 8) ||
        KiLoadDword(KiDiskPage + 8) != 0x10000 || KiLoadQword(KiDiskPage + 24) != 1 ||
        KiLoadQword(KiDiskPage + 32) != Capacity - 1 || memcmp(KiDiskPage + 56, Signature, sizeof(GUID)) ||
        KiLoadDword(KiDiskPage + 80) != 128 || KiLoadDword(KiDiskPage + 84) != 128)
    {
        return FALSE;
    }
    Length = KiLoadDword(KiDiskPage + 12);
    HeaderCrc = KiLoadDword(KiDiskPage + 16);
    RtlZeroMemory(KiDiskPage + 16, sizeof(ULONG));
    if (Length < 92 || Length > KI_SECTOR_BYTES || RtlComputeCrc32(0, KiDiskPage, Length) != HeaderCrc)
        return FALSE;
    First = KiLoadQword(KiDiskPage + 40);
    Last = KiLoadQword(KiDiskPage + 48);
    Table = KiLoadQword(KiDiskPage + 72);
    EntriesCrc = KiLoadDword(KiDiskPage + 88);
    if (First > Last || Last >= Capacity - 1 || Table < 2 || !KiBootDiskRange(First, Table, 128 * 128 / KI_SECTOR_BYTES))
        return FALSE;

    for (Page = 0; Page < 128 * 128 / PAGE_SIZE; ++Page)
    {
        if (!KiReadBootSectors(Table + Page * KI_PAGE_SECTORS, KI_PAGE_SECTORS, KiDiskPage))
            return FALSE;
        Crc = RtlComputeCrc32(Crc, KiDiskPage, PAGE_SIZE);
        for (Index = 0; Index < PAGE_SIZE; Index += 128)
        {
            if (memcmp(KiDiskPage + Index, &BasicData, sizeof(BasicData)))
                continue;
            if (Start)
                return FALSE;
            Start = KiLoadQword(KiDiskPage + Index + 32);
            End = KiLoadQword(KiDiskPage + Index + 40);
            if (Start < First || End > Last || Start > End)
                return FALSE;
        }
    }
    if (!Start || Crc != EntriesCrc)
        return FALSE;
    KiFirstSector = Start;
    KiVolumeSectors = End - Start + 1;
    return TRUE;
}

static NTSTATUS
KiReadBootBytes(KI_BOOT_FILE *Source, ULONG64 Offset, ULONG Length, PVOID Buffer, ULONG Limit)
{
    FIL *File = Source->Handle;
    UINT Transferred, Request = min(Length, Limit);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(File != NULL);
    ASSERT(Source->Length == f_size(File));
    ASSERT(Buffer != NULL);
    if (!KiBootDiskRange(Source->Length, Offset, Length))
        return STATUS_END_OF_FILE;
    if (f_lseek(File, Offset) != FR_OK || f_tell(File) != Offset ||
        f_read(File, Buffer, Request, &Transferred) != FR_OK)
    {
        return STATUS_IO_DEVICE_ERROR;
    }
    if (Transferred != Length)
    {
        Source->ShortBytes = Transferred;
        return STATUS_IO_DEVICE_ERROR;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
KiReadBootData(KI_BOOT_FILE *Source, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    return KiReadBootBytes(Source, Offset, Length, Buffer, Length);
}

NTSTATUS
KiReadBootPage(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    KI_BOOT_FILE *Source = Context;
    NTSTATUS Status;

    ASSERT(Length <= PAGE_SIZE);
    Status = KiReadBootBytes(Source, Offset, Length, Buffer, Source->ReadLimit);
    if (NT_SUCCESS(Status))
    {
        ++Source->PageReads;
        Source->BytesRead += Length;
    }
    return Status;
}

static BOOLEAN
KiTestBootReads(KI_BOOT_FILE *Source)
{
    UCHAR Window[PAGE_SIZE + 1];
    NTSTATUS Status;

    if (Source->Length <= PAGE_SIZE ||
        KiReadBootData(Source, Source->Length, 1, Window) != STATUS_END_OF_FILE ||
        KiReadBootData(Source, MAXULONGLONG, sizeof(Window), Window) != STATUS_END_OF_FILE)
    {
        return FALSE;
    }
    Status = KiReadBootData(Source, 0, sizeof(Window), Window);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("LA64 ERROR multi-page file read status=%08lx transferred=%lu\r\n", Status, Source->ShortBytes);
        return FALSE;
    }
    return NT_SUCCESS(KiReadBootData(Source, PAGE_SIZE, 1, Source->Header)) &&
           *(PUCHAR)Source->Header == Window[PAGE_SIZE] &&
           NT_SUCCESS(KiReadBootData(Source, 0, PAGE_SIZE, Source->Header)) &&
           !memcmp(Window, Source->Header, PAGE_SIZE) && !Source->PageReads && !Source->ShortBytes;
}

static BOOLEAN
KiRunBootExecutable(PLOADER_PARAMETER_BLOCK Block)
{
    DECLSPEC_ALIGN(8) UCHAR Header[PAGE_SIZE];
    FIL File, Library;
    KI_BOOT_FILE Native = {.Handle = &File, .Header = KiDiskPage, .ReadLimit = PAGE_SIZE};
    KI_BOOT_FILE Ntdll = {.Handle = &Library, .Header = Header, .ReadLimit = PAGE_SIZE};
    BOOLEAN Success = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (f_open(&File, "0:/LiberNT/System32/native.exe", FA_READ) != FR_OK)
        return FALSE;
    if (f_open(&Library, "0:/LiberNT/System32/ntdll.dll", FA_READ) == FR_OK)
    {
        Native.Length = (ULONG)f_size(&File);
        Ntdll.Length = (ULONG)f_size(&Library);
        Success = Native.Length == f_size(&File) && Ntdll.Length == f_size(&Library) &&
                  KiTestBootReads(&Native) && KiTestBootReads(&Ntdll) &&
                  KiRunDiskProbe(Block, &Native, &Ntdll);
        if (f_close(&Library) != FR_OK)
            Success = FALSE;
    }
    if (f_close(&File) != FR_OK || !Success)
        return FALSE;
    DbgPrint("LA64 native disk exeReads=0x%016I64X exeBytes=0x%016I64X dllReads=0x%016I64X dllBytes=0x%016I64X\r\n",
             (ULONG64)Native.PageReads,
             (ULONG64)Native.BytesRead,
             (ULONG64)Ntdll.PageReads,
             (ULONG64)Ntdll.BytesRead);
    return TRUE;
}

static BOOLEAN
KiReadBootFile(VOID)
{
    FIL File;
    KI_BOOT_FILE Source = {.Handle = &File, .Header = KiDiskPage};
    UINT Bytes;
    ULONG Crc = 0, Total = 0;
    FRESULT Result;
    BOOLEAN Success;

    if (f_open(&File, "0:/LiberNT/System32/smss.exe", FA_READ) != FR_OK)
        return FALSE;
    do
    {
        Result = f_read(&File, KiDiskPage, PAGE_SIZE, &Bytes);
        if (Result != FR_OK)
            break;
        Crc = RtlComputeCrc32(Crc, KiDiskPage, Bytes);
        Total += Bytes;
    } while (Bytes == PAGE_SIZE);
    Success = Result == FR_OK && Total && Total == f_size(&File) && f_tell(&File) == Total && f_eof(&File);
    if (!Success || Total < PAGE_SIZE || f_lseek(&File, 0) != FR_OK ||
        f_read(&File, KiDiskPage, PAGE_SIZE, &Bytes) != FR_OK || Bytes != PAGE_SIZE)
    {
        f_close(&File);
        return FALSE;
    }
    Source.Length = Total;
    Source.ReadLimit = PAGE_SIZE;
    DbgPrint("LA64 boot disk firstLba=0x%016I64X sectors=0x%016I64X smssBytes=0x%016I64X smssCrc=0x%016I64X\r\n",
             KiFirstSector,
             KiVolumeSectors,
             (ULONG64)Total,
             (ULONG64)Crc);
    Success = KiTestSessionImage(&Source);
    if (f_close(&File) != FR_OK || !Success)
        return FALSE;
    DbgPrint("LA64 SMSS pageReads=0x%016I64X fileBytes=0x%016I64X shortRead=0x%016I64X\r\n",
             (ULONG64)Source.PageReads,
             (ULONG64)Source.BytesRead,
             (ULONG64)Source.ShortBytes);
    return TRUE;
}

BOOLEAN
KiCheckBootVolume(PLOADER_PARAMETER_BLOCK Block, ULONG64 Capacity, const VOID *Signature)
{
    BOOLEAN Success;
    FRESULT Result;

    if (!KiFindBootVolume(Capacity, Signature))
    {
        DbgPrint("LA64 ERROR boot GPT capacity=0x%016I64X\r\n", Capacity);
        return FALSE;
    }
    Result = f_mount(&KiBootVolume, "0:", 1);
    Success = Result == FR_OK &&
              disk_read(0, KiDiskPage, KiVolumeSectors, 1) == RES_PARERR &&
              disk_read(0, KiDiskPage, KiVolumeSectors - 1, 2) == RES_PARERR &&
              disk_read(0, KiDiskPage, MAXULONGLONG, 1) == RES_PARERR &&
              disk_read(0, KiDiskPage, 0, 0) == RES_PARERR &&
              disk_read(1, KiDiskPage, 0, 1) == RES_NOTRDY &&
              disk_write(0, KiDiskPage, 0, 1) == RES_WRPRT && KiRunBootExecutable(Block) && KiReadBootFile();
    if (f_unmount("0:") != FR_OK)
        Success = FALSE;
    KiFirstSector = KiVolumeSectors = 0;
    if (disk_status(0) != STA_NOINIT || disk_read(0, KiDiskPage, 0, 1) != RES_NOTRDY)
        return FALSE;
    if (!Success)
        DbgPrint("LA64 ERROR boot volume mount=%u\r\n", Result);
    return Success;
}
