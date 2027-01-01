/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The parts of Windows that the metadata library and its tests use: one file, and memory with a guarded end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <sys/mman.h>
#include <apitest.h>
#include <sanitizer/asan_interface.h>
#include <sanitizer/lsan_interface.h>

#define MAX_BLOCKS 64

static struct
{
    BYTE *Start;
    SIZE_T Size;
} Blocks[MAX_BLOCKS];

static struct
{
    BOOL Exists;
    BYTE Data[0x4000];
    ULONG Size;
    struct
    {
        DWORD Access;
        DWORD Share;
    } Opens[4];
} File;

static int Mapping;
static DWORD LastError;
ULONG BadReads;

const char *__asan_default_options(void)
{
    return "halt_on_error=0:suppress_equal_pcs=0:handle_segv=0:print_legend=0:leak_check_at_exit=0";
}

static void OnBadRead(const char *Report)
{
    BadReads++;
}

void __assert_fail(const char *Expression, const char *Name, unsigned int Line, const char *Function)
{
    fprintf(stderr, "%s:%u: assertion failed: %s\n", Name, Line, Expression);
    HostSehRaise(STATUS_ASSERTION_FAILURE, __builtin_return_address(0));
    abort();
}

/* Windows formats: long has 32 bits, I marks a size, and S is a wide string */
void PrintMessage(const char *Format, ...)
{
    const WCHAR *Wide;
    va_list Arguments;
    char Item[16];
    ULONG Length;
    BOOL Large;

    va_start(Arguments, Format);
    for (; *Format; Format++)
    {
        if (*Format != '%')
        {
            fputc(*Format, stderr);
            continue;
        }
        Item[0] = '%';
        Length = 1;
        Large = FALSE;
        for (Format++; !strchr("cdpsSux", *Format); Format++)
        {
            if (*Format == 'I')
                Large = TRUE;
            else if (*Format != 'l')
                Item[Length++] = *Format;
        }
        if (Large)
            Item[Length++] = 'l';
        Item[Length++] = *Format;
        Item[Length] = 0;
        if (*Format == 'S')
        {
            for (Wide = va_arg(Arguments, const WCHAR *); *Wide; Wide++)
                fputc(*Wide < 0x80 ? *Wide : '?', stderr);
        }
        else if (Large || *Format == 's' || *Format == 'p')
            fprintf(stderr, Item, va_arg(Arguments, void *));
        else
            fprintf(stderr, Item, va_arg(Arguments, ULONG));
    }
    va_end(Arguments);
}

const char *wine_dbgstr_w(const WCHAR *Wide)
{
    static char Buffers[4][64];
    static ULONG Next;
    char *Buffer = Buffers[Next++ % 4];
    ULONG Length = 0;

    for (; *Wide && Length < 56; Wide++)
        Length += sprintf(Buffer + Length, *Wide < 0x80 ? "%c" : "\\x%04x", *Wide);
    Buffer[Length] = 0;
    return Buffer;
}

int RunTest(void (*Test)(void))
{
    __asan_set_error_report_callback(OnBadRead);
    StartSeh()
        Test();
    EndSeh(STATUS_SUCCESS)
    HOST_CHECK_MSG(!__lsan_do_recoverable_leak_check(), "memory was not freed");
    return HOST_CHECK_DONE();
}

DWORD WINAPI GetLastError(VOID) { return LastError; }
BOOL WINAPI DisableThreadLibraryCalls(HMODULE Module) { return TRUE; }

LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protection)
{
    ULONG Index;

    for (Index = 0; Index < MAX_BLOCKS && Blocks[Index].Start; Index++)
        continue;
    if (Index == MAX_BLOCKS)
        return NULL;
    Address = mmap(NULL, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Address == MAP_FAILED)
        return NULL;
    Blocks[Index].Start = Address;
    Blocks[Index].Size = Size;
    return Address;
}

BOOL WINAPI VirtualProtect(LPVOID Address, SIZE_T Size, DWORD Protection, PDWORD Old)
{
    return !mprotect(Address, Size, Protection == PAGE_NOACCESS ? PROT_NONE : PROT_READ | PROT_WRITE);
}

SIZE_T WINAPI VirtualQuery(LPCVOID Address, PMEMORY_BASIC_INFORMATION Information, SIZE_T Length)
{
    ULONG Index;

    for (Index = 0; Index < MAX_BLOCKS; Index++)
    {
        const BYTE *Start = Blocks[Index].Start;

        if (!Start || (const BYTE *)Address < Start || (const BYTE *)Address >= Start + Blocks[Index].Size)
            continue;
        Information->AllocationBase = Blocks[Index].Start;
        return sizeof(*Information);
    }
    return 0;
}

BOOL WINAPI VirtualFree(LPVOID Address, SIZE_T Size, DWORD Type)
{
    ULONG Index;

    for (Index = 0; Index < MAX_BLOCKS && Blocks[Index].Start != Address; Index++)
        continue;
    if (Index == MAX_BLOCKS)
        return FALSE;
    Blocks[Index].Start = NULL;
    return !munmap(Address, Blocks[Index].Size);
}

static DWORD
NeededShare(DWORD Access)
{
    return Access == GENERIC_WRITE ? FILE_SHARE_WRITE : Access == DELETE ? FILE_SHARE_DELETE : FILE_SHARE_READ;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Attributes, HANDLE Template)
{
    ULONG Index, Free = ARRAYSIZE(File.Opens);

    if (!File.Exists)
    {
        LastError = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    for (Index = 0; Index < ARRAYSIZE(File.Opens); Index++)
    {
        if (!File.Opens[Index].Access)
            Free = Index;
        else if (!(Share & NeededShare(File.Opens[Index].Access)) || !(File.Opens[Index].Share & NeededShare(Access)))
        {
            LastError = ERROR_SHARING_VIOLATION;
            return INVALID_HANDLE_VALUE;
        }
    }
    File.Opens[Free].Access = Access;
    File.Opens[Free].Share = Share;
    return &File.Opens[Free];
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(File.Opens); Index++)
    {
        if (Handle != &File.Opens[Index] || !File.Opens[Index].Access)
            continue;
        File.Opens[Index].Access = 0;
        return TRUE;
    }
    HOST_CHECK(Handle == &Mapping);
    return Handle == &Mapping;
}

BOOL WINAPI WriteFile(HANDLE Handle, LPCVOID Data, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    if (Size > sizeof(File.Data))
        return FALSE;
    memcpy(File.Data, Data, Size);
    *Written = File.Size = Size;
    return TRUE;
}

BOOL WINAPI GetFileSizeEx(HANDLE Handle, PLARGE_INTEGER Size)
{
    Size->QuadPart = File.Size;
    return TRUE;
}

HANDLE WINAPI CreateFileMappingW(HANDLE Handle, LPSECURITY_ATTRIBUTES Security, DWORD Protection, DWORD SizeHigh,
                                 DWORD SizeLow, LPCWSTR Name)
{
    if (File.Size)
        return &Mapping;
    LastError = ERROR_FILE_INVALID;
    return NULL;
}

LPVOID WINAPI MapViewOfFile(HANDLE Handle, DWORD Access, DWORD OffsetHigh, DWORD OffsetLow, SIZE_T Size)
{
    return memcpy(malloc(File.Size), File.Data, File.Size);
}

BOOL WINAPI UnmapViewOfFile(LPCVOID View)
{
    free((void *)View);
    return TRUE;
}

BOOL WINAPI DeleteFileW(LPCWSTR Name)
{
    BOOL Existed = File.Exists;

    File.Exists = FALSE;
    return Existed;
}

DWORD WINAPI GetTempPathW(DWORD Size, LPWSTR Path)
{
    wcscpy(Path, L"T:\\");
    return wcslen(Path);
}

UINT WINAPI GetTempFileNameW(LPCWSTR Path, LPCWSTR Prefix, UINT Number, LPWSTR Name)
{
    wcscpy(Name, L"T:\\file");
    File.Exists = TRUE;
    File.Size = 0;
    return 1;
}

/* Characters of the ANSI code page are single bytes, and Windows never writes past the end of a buffer that is too short */
INT WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Wide, INT Size)
{
    INT Count = 0, Left = Length < 0 ? strlen(Text) + 1 : Length, Bytes;
    ULONG Character;

    for (; Left > 0; Left -= Bytes, Text += Bytes, Count++)
    {
        Character = (BYTE)*Text;
        Bytes = Page != CP_UTF8 || Character < 0x80 ? 1 : Character < 0xe0 ? 2 : 3;
        if (Bytes > Left)
        {
            Character = 0xfffd;
            Bytes = Left;
        }
        else if (Bytes == 2)
            Character = (Character & 0x1f) << 6 | (Text[1] & 0x3f);
        else if (Bytes == 3)
            Character = (Character & 0x0f) << 12 | (Text[1] & 0x3f) << 6 | (Text[2] & 0x3f);
        if (Size && Count >= Size)
        {
            LastError = ERROR_INSUFFICIENT_BUFFER;
            return 0;
        }
        if (Size)
            Wide[Count] = Character;
    }
    return Count;
}

INT WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Wide, INT Length, LPSTR Text, INT Size, LPCSTR Default,
                               LPBOOL UsedDefault)
{
    INT Count = 0, Left = Length < 0 ? wcslen(Wide) + 1 : Length, Bytes, Index;
    BYTE Sequence[3];

    for (; Left > 0; Left--, Wide++, Count += Bytes)
    {
        if (Page != CP_UTF8 || *Wide < 0x80)
        {
            Bytes = 1;
            Sequence[0] = *Wide < 0x100 ? *Wide : '?';
        }
        else if (*Wide < 0x800)
        {
            Bytes = 2;
            Sequence[0] = 0xc0 | *Wide >> 6;
            Sequence[1] = 0x80 | (*Wide & 0x3f);
        }
        else
        {
            Bytes = 3;
            Sequence[0] = 0xe0 | *Wide >> 12;
            Sequence[1] = 0x80 | (*Wide >> 6 & 0x3f);
            Sequence[2] = 0x80 | (*Wide & 0x3f);
        }
        if (Size && Count + Bytes > Size)
        {
            LastError = ERROR_INSUFFICIENT_BUFFER;
            return 0;
        }
        for (Index = 0; Size && Index < Bytes; Index++)
            Text[Count + Index] = Sequence[Index];
    }
    return Count;
}
