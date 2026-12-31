/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An exFAT file larger than its volume is refused, so a looping chain is never walked for its size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"

#define SECTOR 512
#define SECTORS (16 * 1024)

static BYTE Disk[SECTORS * SECTOR];

DSTATUS disk_status(BYTE pdrv)
{
    return 0;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    return 0;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (sector + count > SECTORS)
        return RES_PARERR;
    memcpy(buff, Disk + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (sector + count > SECTORS)
        return RES_PARERR;
    memcpy(Disk + sector * SECTOR, buff, count * SECTOR);
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    switch (cmd)
    {
        case CTRL_SYNC:
        case CTRL_TRIM:
            return RES_OK;
        case GET_SECTOR_COUNT:
            *(LBA_t *)buff = SECTORS;
            return RES_OK;
        case GET_SECTOR_SIZE:
            *(WORD *)buff = SECTOR;
            return RES_OK;
        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1;
            return RES_OK;
        default:
            return RES_PARERR;
    }
}

DWORD get_fattime(void)
{
    return (46u << 25) | (12u << 21) | (16u << 16);
}

void *ff_memalloc(UINT msize)
{
    return malloc(msize);
}

void ff_memfree(void *mblock)
{
    free(mblock);
}

PARTITION VolToPart[FF_VOLUMES] = { { 0, 0 } };

#include "ff.c"

static FATFS Fs;
static BYTE Work[FF_MAX_SS * 4];
static BYTE Data[8192];
static int Cases, Failures;

static void SetupFailed(const char *What)
{
    printf("cannot %s\n", What);
    exit(2);
}

static DWORD MakeVolume(void)
{
    static const MKFS_PARM Parm = { FM_EXFAT, 0, 0, 0, 4096 };
    FIL File;
    UINT Done;
    DWORD Start;

    f_unmount("0:");
    memset(Disk, 0, sizeof(Disk));
    if (f_mkfs("0:", &Parm, Work, sizeof(Work)) != FR_OK)
        SetupFailed("format");
    if (f_mount(&Fs, "0:", 1) != FR_OK)
        SetupFailed("mount");
    if (Fs.fs_type != FS_EXFAT)
        SetupFailed("format as exFAT");
    if (f_open(&File, "0:A", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK)
        SetupFailed("create A");
    if (f_write(&File, Data, sizeof(Data), &Done) != FR_OK || Done != sizeof(Data))
        SetupFailed("write A");
    if (f_close(&File) != FR_OK)
        SetupFailed("close A");
    memset(&File, 0, sizeof(File));
    if (f_open(&File, "0:A", FA_READ) != FR_OK)
        SetupFailed("open A");
    Start = File.obj.sclust;
    if (File.obj.stat != 0)
        SetupFailed("lay A out as a chain on the FAT");
    f_close(&File);
    return Start;
}

static void Link(DWORD From, DWORD To)
{
    BYTE *Entry = Disk + (size_t)Fs.fatbase * SECTOR + (size_t)From * 4;

    f_unmount("0:");
    Entry[0] = (BYTE)To;
    Entry[1] = (BYTE)(To >> 8);
    Entry[2] = (BYTE)(To >> 16);
    Entry[3] = (BYTE)(To >> 24);
    if (f_mount(&Fs, "0:", 1) != FR_OK)
        SetupFailed("mount again");
}

static void SetSize(QWORD Size)
{
    FIL File;
    DIR Dir;

    if (f_open(&File, "0:A", FA_READ | FA_WRITE) != FR_OK || load_obj_xdir(&Dir, &File.obj) != FR_OK)
        SetupFailed("load the entry of A");
    st_64(Fs.dirbuf + XDIR_FileSize, Size);
    st_64(Fs.dirbuf + XDIR_ValidFileSize, Size);
    if (store_xdir(&Dir) != FR_OK || sync_fs(&Fs) != FR_OK)
        SetupFailed("store the entry of A");
    File.flag = 0;
    f_close(&File);
}

static QWORD Capacity(void)
{
    return (QWORD)(Fs.n_fatent - 2) * Fs.csize * SECTOR;
}

static void Check(int Passed, const char *What, FRESULT Result)
{
    Cases++;
    if (Passed)
        return;
    Failures++;
    printf("FAIL %s (result %d)\n", What, Result);
}

static void ReadWhole(void)
{
    FIL File;
    UINT Done = 0;
    FRESULT Result;

    MakeVolume();
    Result = f_open(&File, "0:A", FA_READ);
    Check(Result == FR_OK, "a file the volume holds opens", Result);
    if (Result != FR_OK)
        return;
    Result = f_lseek(&File, sizeof(Data) - 1);
    if (Result == FR_OK)
        Result = f_read(&File, Data, 1, &Done);
    Check(Result == FR_OK && Done == 1, "a file the volume holds is read to its end", Result);
    f_close(&File);
}

static void AsLargeAsVolume(void)
{
    FIL File;
    FRESULT Result;

    MakeVolume();
    SetSize(Capacity());
    Result = f_open(&File, "0:A", FA_READ);
    Check(Result == FR_OK, "a file as large as the volume opens", Result);
    if (Result == FR_OK)
        f_close(&File);
}

static void LoopingChain(void)
{
    DWORD Start = MakeVolume();
    FIL File;
    FRESULT Result;

    SetSize((QWORD)1 << 40);
    Link(Start + 1, Start);
    Result = f_open(&File, "0:A", FA_READ);
    Check(Result == FR_INT_ERR, "a file larger than the volume whose chain loops is refused when opened", Result);
    if (Result == FR_OK)
        f_close(&File);
}

static void LargerThanVolume(void)
{
    FIL File;
    FRESULT Result;

    MakeVolume();
    SetSize(Capacity() + 1);
    Result = f_open(&File, "0:A", FA_READ);
    Check(Result == FR_INT_ERR, "a file one byte larger than the volume is refused", Result);
    if (Result == FR_OK)
        f_close(&File);
}

int main(void)
{
    ReadWhole();
    AsLargeAsVolume();
    LoopingChain();
    LargerThanVolume();
    printf("%d checks, %d failed\n", Cases, Failures);
    return Failures != 0;
}
