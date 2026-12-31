/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A restartable CopyFileEx to a share with a source that has named streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include "dll/win32/kernel32/client/file/copyrestart.c"
#include "dll/win32/kernel32/client/file/copying.c"
#include <hostcheck.h>

static PEB Peb;
static TEB Teb = { .NtTib.Self = &Teb.NtTib, .ProcessEnvironmentBlock = &Peb };
VOID HostUseProcessorBlock(PVOID Block);

#define STREAMS 6
#define ROOM 0x100000
#define SAVED 56
#define T0 0x01D9000011111100LL
#define R COPY_FILE_RESTARTABLE

typedef struct { BOOL Exists; LONGLONG Size; UCHAR *Data; BOOL Unflushed; } STREAM;
typedef struct { STREAM *Of; BOOL Target; ULONG Index; DWORD Access; } OPENED;
typedef struct { LONGLONG Done, Size, StreamDone; DWORD Stream, Reason; } CALL;
typedef struct { ULONG Bytes, Stream, Sum, Resumed; } WINDOWS_STATE;

static STREAM Source[STREAMS], Target[STREAMS];
static OPENED Opens[8];
static ULONG SourceStreams, Calls, StopAt;
static DWORD LastError, Answer;
static BOOL TargetHasStreams;
static CALL Call[64];

static UCHAR Byte(LONGLONG Offset) { return (UCHAR)(1 + (Offset * 7 + (Offset >> 9) * 13) % 251); }

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
DWORD WINAPI BaseSetLastNTError(NTSTATUS Status) { return LastError = ERROR_GEN_FAILURE; }
DWORD WINAPI GetFileAttributesW(LPCWSTR Name) { return FILE_ATTRIBUTE_ARCHIVE; }
BOOL WINAPI SetFileAttributesW(LPCWSTR Name, DWORD Attributes) { return TRUE; }
PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { return calloc(1, Size); }
LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block) { free(Block); return TRUE; }
NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout) { return STATUS_SUCCESS; }
NTSTATUS BasepReadReparsePoint(HANDLE Handle, PREPARSE_DATA_BUFFER *Data) { return STATUS_NOT_A_REPARSE_POINT; }
NTSTATUS BasepWriteReparsePoint(HANDLE Handle, PREPARSE_DATA_BUFFER Data) { return STATUS_NOT_A_REPARSE_POINT; }

NTSTATUS BasepDeleteByHandle(HANDLE Handle)
{
    ULONG i;

    HOST_CHECK(((OPENED *)Handle)->Of == &Target[0]);
    for (i = 0; i < STREAMS; i++)
        Target[i].Exists = FALSE;
    return STATUS_SUCCESS;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    BOOL OfTarget = wcsncmp(Name, L"target", 6) == 0;
    STREAM *Of = OfTarget ? Target : Source;
    ULONG Index = 0, i;

    HOST_CHECK(OfTarget || wcsncmp(Name, L"source", 6) == 0);
    if (Name[6] == L':')
        Index = Name[8] - L'0' + 1;
    HOST_CHECK(Index < STREAMS && (Index == 0 || (Name[7] == L's' && wcscmp(Name + 9, L":$DATA") == 0)));
    Of += Index;
    LastError = ERROR_FILE_NOT_FOUND;
    if (Disposition == OPEN_EXISTING && !Of->Exists)
        return INVALID_HANDLE_VALUE;
    LastError = NO_ERROR;
    if (Disposition != OPEN_EXISTING)
    {
        HOST_CHECK(OfTarget && Disposition == CREATE_ALWAYS);
        for (i = Index; i < (Index == 0 ? STREAMS : Index + 1); i++)
        {
            Target[i].Exists = i == Index;
            Target[i].Size = 0;
        }
    }
    for (i = 0; i < ARRAYSIZE(Opens) && Opens[i].Of; i++)
        ;
    HOST_CHECK(i < ARRAYSIZE(Opens));
    Opens[i] = (OPENED){ Of, OfTarget, Index, Access };
    return &Opens[i];
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    ((OPENED *)Handle)->Of = NULL;
    return STATUS_SUCCESS;
}

static VOID ListStreams(PUCHAR Buffer, PIO_STATUS_BLOCK Iosb)
{
    PFILE_STREAM_INFORMATION Entry = NULL;
    ULONG Offset = 0, i;

    for (i = 0; i <= SourceStreams; i++)
    {
        WCHAR Name[] = L":s0:$DATA";

        if (i == 0)
            wcscpy(Name, L"::$DATA");
        else
            Name[2] += i - 1;
        if (Entry)
            Entry->NextEntryOffset = 64;
        Entry = (PFILE_STREAM_INFORMATION)(Buffer + Offset);
        Entry->NextEntryOffset = 0;
        Entry->StreamNameLength = (ULONG)wcslen(Name) * sizeof(WCHAR);
        Entry->StreamSize.QuadPart = Source[i].Size;
        memcpy(Entry->StreamName, Name, Entry->StreamNameLength);
        Offset += 64;
    }
    Iosb->Information = Offset;
}

NTSTATUS NTAPI NtQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    OPENED *Opened = Handle;

    memset(Buffer, 0, Length);
    if (Class == FileStandardInformation)
    {
        ((PFILE_STANDARD_INFORMATION)Buffer)->EndOfFile.QuadPart = Opened->Of->Size;
    }
    else if (Class == FileBasicInformation)
    {
        ((PFILE_BASIC_INFORMATION)Buffer)->CreationTime.QuadPart = T0;
        ((PFILE_BASIC_INFORMATION)Buffer)->LastWriteTime.QuadPart = T0;
        ((PFILE_BASIC_INFORMATION)Buffer)->FileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    }
    else if (Class == FileStreamInformation)
    {
        HOST_CHECK(!Opened->Target);
        ListStreams(Buffer, Iosb);
    }
    else
    {
        HOST_CHECK(Class == FileNameInformation);
        ((PFILE_NAME_INFORMATION)Buffer)->FileNameLength = 7 * sizeof(WCHAR);
        memcpy(((PFILE_NAME_INFORMATION)Buffer)->FileName, L"\\source", 7 * sizeof(WCHAR));
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    OPENED *Opened = Handle;

    HOST_CHECK(Opened->Target);
    if (Class == FileEndOfFileInformation)
        Opened->Of->Size = ((PFILE_END_OF_FILE_INFORMATION)Buffer)->EndOfFile.QuadPart;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                            FS_INFORMATION_CLASS Class)
{
    BOOL OfTarget = ((OPENED *)Handle)->Target;

    memset(Buffer, 0, Length);
    if (Class == FileFsAttributeInformation)
        ((PFILE_FS_ATTRIBUTE_INFORMATION)Buffer)->FileSystemAttributes = !OfTarget || TargetHasStreams ? FILE_NAMED_STREAMS : 0;
    else if (Class == FileFsDeviceInformation)
        ((PFILE_FS_DEVICE_INFORMATION)Buffer)->Characteristics = OfTarget ? FILE_REMOTE_DEVICE : 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtAllocateVirtualMemory(HANDLE Process, PVOID *Address, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type, ULONG Protect)
{
    static UCHAR Region[0x100000];

    *Address = Region;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtFreeVirtualMemory(HANDLE Process, PVOID *Address, PSIZE_T Size, ULONG Type) { return STATUS_SUCCESS; }

NTSTATUS NTAPI NtFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb)
{
    ((OPENED *)Handle)->Of->Unflushed = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
                          ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    STREAM *Of = ((OPENED *)Handle)->Of;
    LONGLONG At = Offset->QuadPart;

    HOST_CHECK(((OPENED *)Handle)->Access & GENERIC_READ);
    if (At >= Of->Size)
        return STATUS_END_OF_FILE;
    Iosb->Information = min(Length, Of->Size - At);
    memcpy(Buffer, Of->Data + At, Iosb->Information);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
                           ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    OPENED *Opened = Handle;
    LONGLONG At = Offset->QuadPart;
    ULONG i;

    HOST_CHECK(Opened->Target && (Opened->Access & GENERIC_WRITE) && At + Length <= ROOM);
    if (Opened->Index == 0 && At == 0 && Length == SAVED && *(PULONG)Buffer == 0x00387A9B)
    {
        for (i = 0; i < STREAMS; i++)
            HOST_CHECK_MSG(!Target[i].Unflushed, "the position is saved before the data of stream %u", i);
    }
    else
    {
        Opened->Of->Unflushed = TRUE;
    }
    if (At > Opened->Of->Size)
        memset(Opened->Of->Data + Opened->Of->Size, 0, At - Opened->Of->Size);
    memcpy(Opened->Of->Data + At, Buffer, Length);
    Opened->Of->Size = max(Opened->Of->Size, At + Length);
    Iosb->Information = Length;
    return STATUS_SUCCESS;
}

static DWORD CALLBACK Progress(LARGE_INTEGER Size, LARGE_INTEGER Done, LARGE_INTEGER StreamSize, LARGE_INTEGER StreamDone,
                               DWORD Stream, DWORD Reason, HANDLE From, HANDLE To, LPVOID Data)
{
    HOST_CHECK(Calls < ARRAYSIZE(Call));
    Call[Calls++] = (CALL){ Done.QuadPart, StreamSize.QuadPart, StreamDone.QuadPart, Stream, Reason };
    return Calls == StopAt ? Answer : PROGRESS_CONTINUE;
}

static BOOL Copy(ULONG Stop, DWORD With)
{
    BOOL Copied;
    ULONG i;

    StopAt = Stop;
    Answer = With;
    Calls = 0;
    LastError = 77;
    for (i = 0; i < STREAMS; i++)
        Target[i].Unflushed = FALSE;
    Copied = CopyFileExW(L"source", L"target", Progress, NULL, NULL, R);
    for (i = 0; i < ARRAYSIZE(Opens); i++)
        HOST_CHECK(Opens[i].Of == NULL);
    return Copied;
}

static VOID Start(ULONG Main, const ULONG *Sizes, ULONG Count)
{
    ULONG i;

    TargetHasStreams = TRUE;
    SourceStreams = Count;
    for (i = 0; i < STREAMS; i++)
    {
        Source[i].Exists = i <= Count;
        Source[i].Size = i == 0 ? Main : i <= Count ? Sizes[i - 1] : 0;
        Target[i].Exists = FALSE;
    }
}

static VOID CheckWhole(PCSTR What, ULONG Case)
{
    ULONG i;

    for (i = 0; i <= SourceStreams; i++)
    {
        HOST_CHECK_MSG(Target[i].Exists && Target[i].Size == Source[i].Size &&
                       memcmp(Target[i].Data, Source[i].Data, Source[i].Size) == 0,
                       "%s %u: stream %u is wrong, size %lld", What, Case, i, Target[i].Size);
    }
}

static VOID CheckState(PCSTR What, ULONG Case, const WINDOWS_STATE *Expected)
{
    COPY_RESTART_STATE State;

    memcpy(&State, Target[0].Data, sizeof(State));
    HOST_CHECK_MSG(Target[0].Exists && Target[0].Size == max(Source[0].Size, SAVED), "%s %u: size %lld", What, Case,
                   Target[0].Size);
    HOST_CHECK_MSG(State.Signature == 0x00387A9B && State.AlternateStreams == SourceStreams &&
                   State.BytesCopied.QuadPart == Expected->Bytes && State.Stream == Expected->Stream &&
                   State.Checksum == Expected->Sum, "%s %u: position %lld of stream %u, sum %x",
                   What, Case, State.BytesCopied.QuadPart, State.Stream, State.Checksum);
}

static VOID CheckCall(ULONG Index, LONGLONG Done, DWORD Stream, LONGLONG Size, LONGLONG StreamDone, DWORD Reason)
{
    const CALL *Seen = &Call[Index - 1];

    HOST_CHECK_MSG(Seen->Done == Done && Seen->Stream == Stream && Seen->Size == Size && Seen->StreamDone == StreamDone &&
                   Seen->Reason == Reason, "call %u: %lld, stream %u at %lld of %lld, reason %u", Index, Seen->Done,
                   Seen->Stream, Seen->StreamDone, Seen->Size, Seen->Reason);
}

/* what Windows 11 10.0.26200 left after a stop at each call, and the number of calls it took to continue, 0 when it did not */
static VOID TestEveryStop(VOID)
{
    static const ULONG Sizes[] = { 100, 600000, 0, 262144, 300000 };
    static const WINDOWS_STATE Expected[] =
    {
        { 0, 0, 0, 36 }, { 0, 0, 0, 36 }, { 0, 0, 0, 36 }, { 0, 0, 0, 36 },
        { 262144, 0, 0xce58, 32 }, { 262144, 0, 0xce58, 32 }, { 262144, 0, 0xce58, 32 }, { 262144, 0, 0xce58, 32 },
        { 524288, 0, 0xce5c, 28 }, { 524288, 0, 0xce5c, 28 }, { 600000, 0, 0xf61d, 26 }, { 600000, 0, 0xf61d, 26 },
        { 100, 1, 0xceb9 }, { 100, 1, 0xceb9 }, { 100, 1, 0xceb9 }, { 100, 1, 0xceb9 }, { 100, 1, 0xceb9 },
        { 262144, 2, 0xce5a, 20 }, { 262144, 2, 0xce5a, 20 }, { 262144, 2, 0xce5a, 20 }, { 262144, 2, 0xce5a, 20 },
        { 524288, 2, 0xce5e, 16 }, { 524288, 2, 0xce5e, 16 }, { 600000, 2, 0xf61f }, { 600000, 2, 0xf61f },
        { 600000, 2, 0xf61f }, { 600000, 2, 0xf61f }, { 600000, 2, 0xf61f }, { 600000, 2, 0xf61f },
        { 262144, 4, 0xce5c }, { 262144, 4, 0xce5c }, { 262144, 4, 0xce5c }, { 262144, 4, 0xce5c }, { 262144, 4, 0xce5c },
        { 262144, 5, 0xce5d, 3 }, { 300000, 5, 0x623e },
    };
    ULONG i, Again;
    BOOL Copied;

    Start(600000, Sizes, ARRAYSIZE(Sizes));
    HOST_CHECK(Copy(0, 0) && Calls == 36);
    CheckWhole("not interrupted", 0);
    CheckCall(13, 600100, 2, 100, 100, CALLBACK_CHUNK_FINISHED);
    CheckCall(25, 1200100, 4, 0, 0, CALLBACK_STREAM_SWITCH);

    for (i = 0; i < ARRAYSIZE(Expected); i++)
    {
        Start(600000, Sizes, ARRAYSIZE(Sizes));
        HOST_CHECK(!Copy(i + 1, PROGRESS_STOP) && LastError == ERROR_REQUEST_ABORTED);
        if (Expected[i].Bytes != 0)
            CheckState("stop", i + 1, &Expected[i]);
        else
            HOST_CHECK(*(PULONG)Target[0].Data != 0x00387A9B);

        for (Again = 0; Again < 2; Again++)
        {
            Copied = Copy(0, 0);
            if (Expected[i].Resumed != 0)
            {
                HOST_CHECK_MSG(Copied && Calls == Expected[i].Resumed, "stop %u: error %u, %u calls", i + 1, LastError, Calls);
                CheckWhole("stop", i + 1);
                break;
            }
            HOST_CHECK_MSG(!Copied && LastError == ERROR_SUCCESS && Calls == 2, "stop %u: error %u, %u calls", i + 1, LastError, Calls);
            CheckState("not continued", i + 1, &Expected[i]);
        }
        if (i + 1 == 18)
        {
            CheckCall(1, 600000, 2, 600000, 600000, CALLBACK_STREAM_SWITCH);
            CheckCall(2, 862244, 3, 600000, 0, CALLBACK_STREAM_SWITCH);
            CheckCall(3, 927780, 3, 600000, 327680, CALLBACK_CHUNK_FINISHED);
        }
        else if (i + 1 == 12)
        {
            CheckCall(1, 600000, 1, 600000, 0, CALLBACK_STREAM_SWITCH);
            CheckCall(2, 600000, 2, 100, 0, CALLBACK_STREAM_SWITCH);
        }
    }
}

static VOID TestSmallMain(VOID)
{
    static const ULONG Named[] = { 600000 };
    static const struct { ULONG Main, Stop; WINDOWS_STATE State; } Cases[] =
    {
        { 1, 2, { 1, 0, 0xea74, 12 } }, { 1, 8, { 262144, 1, 0xea78, 8 } }, { 8, 2, { 8, 0, 0xea89, 12 } },
        { 8, 9, { 262144, 1, 0xea86, 8 } }, { 55, 2, { 55, 0, 0xeb16, 12 } }, { 55, 8, { 262144, 1, 0xeae4, 8 } },
        { 56, 2, { 56, 0, 0xeb19, 12 } }, { 57, 2, { 57, 0, 0xeb1c, 12 } }, { 57, 8, { 262144, 1, 0xeae8, 8 } },
        { 100, 2, { 100, 0, 0xeb9d, 12 } }, { 100, 11, { 524288, 1, 0xeb42, 4 } },
        { 200000, 5, { 200000, 0, 0x123b, 12 } }, { 262145, 6, { 262145, 0, 0xea80, 12 } },
        { 300000, 5, { 262144, 0, 0x123f, 13 } }, { 300000, 16, { 524288, 1, 0x1244, 4 } },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Start(Cases[i].Main, Named, 1);
        HOST_CHECK(!Copy(Cases[i].Stop, PROGRESS_STOP));
        CheckState("small", i, &Cases[i].State);
        HOST_CHECK_MSG(Copy(0, 0) && Calls == Cases[i].State.Resumed, "small %u: error %u, %u calls", i, LastError, Calls);
        CheckWhole("small", i);
    }

    /* Windows 11 leaves its 56 bytes in this copy */
    Start(0, Named, 1);
    HOST_CHECK(!Copy(8, PROGRESS_STOP) && Target[0].Size == 0);
    HOST_CHECK(Copy(0, 0) && Calls == 12);
    CheckWhole("empty", 0);
}

static VOID TestChanged(VOID)
{
    static const ULONG Sizes[] = { 600000, 300000 }, Moved[] = { 599999, 300001 }, Grown[] = { 600001, 300000 };
    ULONG i;

    /* the first stream is finished here */
    Start(600000, Sizes, 2);
    Copy(26, PROGRESS_STOP);
    Target[1].Exists = FALSE;
    HOST_CHECK(!Copy(0, 0) && LastError == ERROR_FILE_NOT_FOUND && Calls == 1 && Target[0].Exists);

    Start(600000, Sizes, 2);
    Copy(26, PROGRESS_STOP);
    for (i = 0; i < 2; i++)
        Source[i + 1].Size = Moved[i];
    HOST_CHECK(!Copy(0, 0) && LastError == ERROR_NO_SYSTEM_RESOURCES && Calls == 2 && Target[0].Exists);

    Start(600000, Sizes, 2);
    Copy(26, PROGRESS_STOP);
    for (i = 0; i < 2; i++)
        Source[i + 1].Size = Grown[i];
    HOST_CHECK(Copy(0, 0) && Calls == 28 && Call[0].Done == 0);
    CheckWhole("grown", 0);

    /* 262144 bytes of the first stream are there */
    Start(600000, Sizes, 2);
    Copy(17, PROGRESS_STOP);
    Target[1].Size = 100000;
    HOST_CHECK(Copy(0, 0));
    CheckWhole("cut", 0);

    Start(600000, Sizes, 2);
    Copy(17, PROGRESS_STOP);
    HOST_CHECK(!Copy(4, PROGRESS_CANCEL) && LastError == ERROR_REQUEST_ABORTED && !Target[0].Exists);

    /* the volume of the target keeps no named streams */
    Start(600000, Sizes, 2);
    TargetHasStreams = FALSE;
    HOST_CHECK(!Copy(6, PROGRESS_STOP) && ((PCOPY_RESTART_STATE)Target[0].Data)->AlternateStreams == 0);
    HOST_CHECK(((PCOPY_RESTART_STATE)Target[0].Data)->TotalSize.QuadPart == 600000);
    HOST_CHECK(Copy(0, 0) && Call[0].Done == 262144 && Calls == 7 && !Target[1].Exists);
    Start(300000, Sizes, 2);
    TargetHasStreams = FALSE;
    HOST_CHECK(Copy(0, 0) && Calls == 2 && !Target[1].Exists);
}

int main(void)
{
    ULONG i;
    LONGLONG j;

    HostUseProcessorBlock(&Teb);
    for (i = 0; i < STREAMS; i++)
    {
        Source[i].Data = malloc(ROOM);
        Target[i].Data = calloc(1, ROOM);
        for (j = 0; j < ROOM; j++)
            Source[i].Data[j] = Byte(j);
    }
    TestEveryStop();
    TestSmallMain();
    TestChanged();
    return HOST_CHECK_DONE();
}
