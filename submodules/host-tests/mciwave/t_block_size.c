/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wave player attaches no sound to a device when the format of the file has no block size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include "dll/win32/mciwave/mciwave.c"
#include <mmreg.h>
#include <hostcheck.h>

#define DEVICE 1
#define DATA_SIZE 1000
#define DIVIDED_BY_ZERO 0x0BADD1

typedef struct _FORMAT_CASE
{
    const char *Name;
    LONG FormatSize;
    WAVEFORMATEX Format;
    DWORD OpenResult;
    DWORD SeekResult;
    BOOL NoData;
} FORMAT_CASE;

static const FORMAT_CASE Cases[] =
{
    { "plain", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8 }, 0, 0 },
    { "plain with a wrong block size", 16, { WAVE_FORMAT_PCM, 2, 8000, 8000, 1, 16 }, 0, 0 },
    { "coded", 18, { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 }, 0, 0 },
    { "plain without a block size", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 0, 8 }, 0, MCIERR_UNSUPPORTED_FUNCTION },
    { "coded without a block size", 18, { WAVE_FORMAT_MULAW, 1, 8000, 8000, 0, 8 }, 0, MCIERR_UNSUPPORTED_FUNCTION },
    { "plain without channels", 16, { WAVE_FORMAT_PCM, 0, 8000, 8000, 1, 8 }, MCIERR_WAVE_OUTPUTSUNSUITABLE },
    { "plain with half bytes", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 4 }, MCIERR_WAVE_OUTPUTSUNSUITABLE },
    { "plain with too many channels", 16, { WAVE_FORMAT_PCM, 0x8000, 8000, 8000, 1, 16 },
      MCIERR_WAVE_OUTPUTSUNSUITABLE },
    { "cut", 14, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8 }, MCIERR_INVALID_FILE },
    { "plain without data", 16, { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8 }, MCIERR_INVALID_FILE, 0, TRUE },
    { "coded without data", 18, { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 }, MCIERR_INVALID_FILE, 0, TRUE },
};

static const FORMAT_CASE *Current;
static DWORD_PTR DriverData;
static sigjmp_buf DivideError;
static LONG OpenFiles;
static LONG Allocations;

void *__real_malloc(size_t Size);
void __real_free(void *Memory);

void *__wrap_malloc(size_t Size)
{
    Allocations++;
    return __real_malloc(Size);
}

void __wrap_free(void *Memory)
{
    if (Memory)
        Allocations--;
    __real_free(Memory);
}

DWORD_PTR WINAPI mciGetDriverData(MCIDEVICEID Device)
{
    return Device == DEVICE ? DriverData : 0;
}

BOOL WINAPI mciSetDriverData(MCIDEVICEID Device, DWORD_PTR Data)
{
    DriverData = Data;
    return TRUE;
}

DWORD WINAPI GetFullPathNameW(LPCWSTR Name, DWORD Length, LPWSTR Path, LPWSTR *Part)
{
    if (Path)
        memcpy(Path, Name, 2 * sizeof(WCHAR));
    return Path ? 1 : 2;
}

HMMIO WINAPI mmioOpenW(LPWSTR Name, LPMMIOINFO Info, DWORD Flags)
{
    OpenFiles++;
    return (HMMIO)(ULONG_PTR)1;
}

MMRESULT WINAPI mmioClose(HMMIO File, UINT Flags)
{
    OpenFiles--;
    return 0;
}

LONG WINAPI mmioSeek(HMMIO File, LONG Offset, int Origin)
{
    return Offset;
}

MMRESULT WINAPI mmioDescend(HMMIO File, LPMMCKINFO Chunk, const MMCKINFO *Parent, UINT Flags)
{
    if (!Parent)
    {
        Chunk->ckid = FOURCC_RIFF;
        Chunk->fccType = mmioFOURCC('W', 'A', 'V', 'E');
    }
    else if (Current->NoData && Chunk->ckid == mmioFOURCC('d', 'a', 't', 'a'))
    {
        return MMIOERR_CHUNKNOTFOUND;
    }
    else
    {
        Chunk->cksize = Chunk->ckid == mmioFOURCC('d', 'a', 't', 'a') ? DATA_SIZE : Current->FormatSize;
    }
    return 0;
}

MMRESULT WINAPI mmioAscend(HMMIO File, LPMMCKINFO Chunk, UINT Flags)
{
    return 0;
}

LONG WINAPI mmioRead(HMMIO File, HPSTR Buffer, LONG Size)
{
    memcpy(Buffer, &Current->Format, Size);
    return Size;
}

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
}

static DWORD Send(UINT Message, DWORD_PTR Flags, void *Parameters)
{
    if (sigsetjmp(DivideError, 1))
        return DIVIDED_BY_ZERO;
    return (DWORD)MCIWAVE_DriverProc(DEVICE, NULL, Message, Flags, (LPARAM)Parameters);
}

static void CheckResult(const char *Command, DWORD Result, DWORD Expected)
{
    HOST_CHECK_MSG(Result == Expected, "%s: %s returned %u, expected %u", Current->Name, Command,
                   (unsigned int)Result, (unsigned int)Expected);
}

static void CheckFile(void)
{
    static const WCHAR Name[] = { 'a', 0 };
    MCI_OPEN_DRIVER_PARMSW Driver = { DEVICE };
    MCI_WAVE_OPEN_PARMSW Open = { 0 };
    MCI_SEEK_PARMS Seek = { 0, 11 };
    MCI_WAVE_DELETE_PARMS Delete = { 0, 11, DATA_SIZE };
    MCI_STATUS_PARMS Status = { 0, 0, MCI_STATUS_LENGTH };
    MCI_PLAY_PARMS Play = { 0, 12, 12 };
    MCI_GENERIC_PARMS Generic = { 0 };
    DWORD Result;

    MCIWAVE_DriverProc(0, NULL, DRV_OPEN, 0, (LPARAM)&Driver);
    Allocations = 0;
    Open.lpstrElementName = Name;
    Result = Send(MCI_OPEN_DRIVER, MCI_OPEN_ELEMENT, &Open);
    CheckResult("open", Result, Current->OpenResult);
    if (Result == 0 && Current->OpenResult == 0)
    {
        ((WINE_MCIWAVE *)DriverData)->dwMciTimeFormat = MCI_FORMAT_BYTES;
        CheckResult("seek", Send(MCI_SEEK, MCI_TO, &Seek), Current->SeekResult);
        CheckResult("play", Send(MCI_PLAY, MCI_FROM | MCI_TO | MCI_WAIT, &Play), Current->SeekResult);
        CheckResult("status", Send(MCI_STATUS, MCI_STATUS_ITEM, &Status), Current->SeekResult);
        CheckResult("delete", Send(MCI_DELETE, MCI_FROM | MCI_TO, &Delete), Current->SeekResult);
        CheckResult("stop", Send(MCI_STOP, 0, &Generic), Current->SeekResult);
        CheckResult("close", Send(MCI_CLOSE_DRIVER, 0, &Generic), 0);
    }
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations are left", Current->Name, (int)Allocations);
    HOST_CHECK_MSG(OpenFiles == 0, "%s: %d files stay open", Current->Name, (int)OpenFiles);
    OpenFiles = 0;
}

int main(void)
{
    ULONG Index;

    signal(SIGFPE, OnDivideError);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Current = &Cases[Index];
        CheckFile();
    }
    return HOST_CHECK_DONE();
}
