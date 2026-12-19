# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An exFAT file larger than its volume is refused, so a looping chain is never walked for its size
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "ff.h"
#include "diskio.h"

#define SECTOR 512
#define SECTORS (16 * 1024)
static BYTE Disk[SECTORS * SECTOR];
static unsigned long Steps, MaxSteps;
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }

DSTATUS disk_status(BYTE d) { return 0; }
DSTATUS disk_initialize(BYTE d) { return 0; }
DRESULT disk_read(BYTE d, BYTE *b, LBA_t s, UINT n) { if (s + n > SECTORS) return RES_PARERR; memcpy(b, Disk + s * SECTOR, n * SECTOR); return RES_OK; }
DRESULT disk_write(BYTE d, const BYTE *b, LBA_t s, UINT n) { if (s + n > SECTORS) return RES_PARERR; memcpy(Disk + s * SECTOR, b, n * SECTOR); return RES_OK; }
DRESULT disk_ioctl(BYTE d, BYTE c, void *b)
{
    switch (c)
    {
        case CTRL_SYNC: return RES_OK;
        case GET_SECTOR_COUNT: *(LBA_t *)b = SECTORS; return RES_OK;
        case GET_SECTOR_SIZE: *(WORD *)b = SECTOR; return RES_OK;
        case GET_BLOCK_SIZE: *(DWORD *)b = 1; return RES_OK;
        case CTRL_TRIM: return RES_OK;
    }
    return RES_PARERR;
}
DWORD get_fattime(void) { return (46u << 25) | (12u << 21) | (16u << 16); }
void *ff_memalloc(UINT n) { return malloc(n); }
void ff_memfree(void *p) { free(p); }
PARTITION VolToPart[FF_VOLUMES] = {{0, 0}};
'''

MAIN = r'''
static FATFS Fs;
static BYTE Work[FF_MAX_SS * 4];
static BYTE Data[8192];

/* A fresh exFAT volume with a file A of two clusters followed on the FAT */
static DWORD MakeVolume(void)
{
    static const MKFS_PARM Parm = {FM_EXFAT, 0, 0, 0, 4096};
    FIL File;
    UINT Done;
    DWORD Start;
    MaxSteps = (unsigned long)-1;
    memset(Disk, 0, sizeof(Disk));
    if (f_mkfs("0:", &Parm, Work, sizeof(Work)) != FR_OK) { printf("cannot format\n"); exit(2); }
    if (f_mount(&Fs, "0:", 1) != FR_OK) { printf("cannot mount\n"); exit(2); }
    if (f_open(&File, "0:A", FA_CREATE_ALWAYS | FA_WRITE) != FR_OK || f_write(&File, Data, sizeof(Data), &Done) != FR_OK || Done != sizeof(Data) || f_close(&File) != FR_OK) { printf("cannot write A\n"); exit(2); }
    if (f_open(&File, "0:A", FA_READ) != FR_OK) { printf("cannot open A\n"); exit(2); }
    Start = File.obj.sclust;
    if (File.obj.stat != 0) { printf("A is not followed on the FAT (status %u)\n", File.obj.stat); exit(2); }
    f_close(&File);
    Steps = 0;
    MaxSteps = 4 * (unsigned long)Fs.n_fatent;
    return Start;
}

/* Point the FAT entry of a cluster at another one, as a damaged volume would */
static void Link(DWORD From, DWORD To)
{
    BYTE *Entry = Disk + (size_t)Fs.fatbase * SECTOR + (size_t)From * 4;
    f_unmount("0:");
    Entry[0] = (BYTE)To; Entry[1] = (BYTE)(To >> 8); Entry[2] = (BYTE)(To >> 16); Entry[3] = (BYTE)(To >> 24);
    if (f_mount(&Fs, "0:", 1) != FR_OK) { printf("cannot mount again\n"); exit(2); }
    Steps = 0;
}

/* Write a size into the directory entry block of A, as a damaged volume would */
static void SetSize(QWORD Size)
{
    FIL File;
    DIR Dir;
    if (f_open(&File, "0:A", FA_READ | FA_WRITE) != FR_OK || load_obj_xdir(&Dir, &File.obj) != FR_OK) { printf("cannot load the entry of A\n"); exit(2); }
    st_64(Fs.dirbuf + XDIR_FileSize, Size);
    st_64(Fs.dirbuf + XDIR_ValidFileSize, Size);
    if (store_xdir(&Dir) != FR_OK || sync_fs(&Fs) != FR_OK) { printf("cannot store the entry of A\n"); exit(2); }
    File.flag = 0;
    f_close(&File);
}

static QWORD Capacity(void) { return (QWORD)(Fs.n_fatent - 2) * Fs.csize * SECTOR; }

/* A file of a size the volume holds is still read to its end */
static int ReadWhole(void)
{
    FIL File;
    UINT Done;
    MakeVolume();
    if (f_open(&File, "0:A", FA_READ) != FR_OK) Fail("does not open A");
    if (f_lseek(&File, sizeof(Data) - 1) != FR_OK || f_read(&File, Data, 1, &Done) != FR_OK || Done != 1) Fail("does not read the end of A");
    return 1;
}

/* A file as large as the whole volume is still opened */
static int AsLargeAsVolume(void)
{
    FIL File;
    MakeVolume();
    SetSize(Capacity());
    if (f_open(&File, "0:A", FA_READ) != FR_OK) Fail("does not open a file as large as the volume");
    return 1;
}

/* A file larger than the volume whose chain loops is refused before its chain is walked */
static int LoopingChain(void)
{
    DWORD Start = MakeVolume();
    FIL File;
    FRESULT Result;
    SetSize((QWORD)1 << 40);
    Link(Start + 1, Start);
    Result = f_open(&File, "0:A", FA_READ);
    if (Result == FR_OK) Result = f_lseek(&File, ((QWORD)1 << 40) - 1);
    if (Result != FR_INT_ERR) { printf("  result %d\n", Result); Fail("does not refuse a file larger than the volume"); }
    return 1;
}

/* A file one byte larger than the volume is refused */
static int LargerThanVolume(void)
{
    FIL File;
    FRESULT Result;
    MakeVolume();
    SetSize(Capacity() + 1);
    Result = f_open(&File, "0:A", FA_READ);
    if (Result != FR_INT_ERR) { printf("  result %d\n", Result); Fail("opens a file larger than the volume"); }
    return 1;
}

static int Cases, Failures;
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child, Ended;
    fflush(stdout);
    Child = fork();
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child) { printf("a case could not run\n"); exit(2); }
    Cases++;
    if (WIFEXITED(Result) && !WEXITSTATUS(Result)) return;
    if (WIFEXITED(Result) && WEXITSTATUS(Result) == 2) { printf("a case could not set up its volume\n"); exit(2); }
    Failures++;
    printf("FAIL %s\n", What);
}

int main(void)
{
    Case("a file the volume holds", ReadWhole);
    Case("a file as large as the volume", AsLargeAsVolume);
    Case("a file larger than the volume whose chain loops", LoopingChain);
    Case("a file one byte larger than the volume", LargerThanVolume);
    printf("%d cases, %d failed\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
fatfs = Path(args.root) / 'sdk/lib/3rdparty/fatfs'
source = (fatfs / 'ff.c').read_text()
definition = 'static DWORD get_fat (\t\t/* 0xFFFFFFFF:Disk error, 1:Internal error, 2..0x7FFFFFFF:Cluster status */'
if source.count(definition) != 1:
    raise SystemExit('get_fat not found')
# Every link the chain walks is a call: a walk that never ends stops the case instead of the test
source = source.replace(definition, 'static DWORD Step(void) { if (++Steps > MaxSteps) Fail("the walk never ends"); return 0; }\n'
                        '#define get_fat(o, c) (Step(), get_fat_real(o, c))\nstatic DWORD get_fat_real (')
source, inline = re.subn(r'do \{(\s*/\* Same loads and checks as get_fat\(\) \*/)', r'do { Step();\1', source)
if inline != 1:
    raise SystemExit('the inline walk of f_lseek not found')

with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'test.c').write_text(PREFIX + source + MAIN)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-w', '-D__LIBERNT__', '-I', str(fatfs), '-o', str(work / 'test'), str(work / 'test.c'), str(fatfs / 'ffunicode.c')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
