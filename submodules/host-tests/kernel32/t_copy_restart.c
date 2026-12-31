/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A restartable CopyFileEx with a file on a share continues where it was interrupted
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dll/win32/kernel32/client/file/copyrestart.c"
#include "dll/win32/kernel32/client/file/copying.c"
#include <hostcheck.h>

static PEB Peb;
static TEB Teb = { .NtTib.Self = &Teb.NtTib, .ProcessEnvironmentBlock = &Peb };
VOID HostUseProcessorBlock(PVOID Block);

#define BLOCK 0x10000
#define BLOCKS 0x14001
#define SAVED 56
#define SIZE (8 * 1048576 + 123)
#define HALF (4 * 1048576)
#define T0 0x01D9000011111100LL
#define R COPY_FILE_RESTARTABLE

typedef struct { BOOL Exists, Remote; LONGLONG Size, Created, Written; ULONG Attributes, Seed; } DISK_FILE;
typedef struct { DISK_FILE *Of; DWORD Access; LONGLONG At; } OPENED;
typedef enum { NOTHING, STOP, CANCEL, CANCEL_FLAG, QUIET, DIE } ACTION;
typedef struct { LONGLONG Total, Stream; DWORD Reason; } CALL;

static DISK_FILE Source, Target;
static UCHAR *Blocks[BLOCKS], *Durable[BLOCKS];
static OPENED Opens[4];
static DWORD LastError;
static ULONG Sector, Deletes, Operations, DieAt, SavedWrites, Calls;
static ULONGLONG BytesRead, BytesWritten;
static BOOL PowerLoss, Unflushed, CancelFlag, TakenWhenWritable;
static LONGLONG FailRead, FailWrite, ActAt;
static ULONG FailWriteLength, TornBytes;
static ACTION Action;
static CALL Call[200];
static jmp_buf Death;

static UCHAR Byte(ULONG Seed, LONGLONG Offset)
{
    return (UCHAR)(1 + ((ULONGLONG)Offset * 7 + ((ULONGLONG)Offset >> 9) * 13 + ((ULONGLONG)Offset >> 32) + Seed) % 251);
}

static UCHAR *TargetBlock(ULONG Index, BOOL Make)
{
    if (Blocks[Index] == NULL && Make)
        Blocks[Index] = calloc(1, BLOCK);
    return Blocks[Index];
}

static UCHAR TargetByte(LONGLONG Offset)
{
    UCHAR *Block = TargetBlock((ULONG)(Offset / BLOCK), FALSE);

    return Block != NULL ? Block[Offset % BLOCK] : 0;
}

static VOID SetTargetByte(LONGLONG Offset, UCHAR Value)
{
    TargetBlock((ULONG)(Offset / BLOCK), TRUE)[Offset % BLOCK] = Value;
}

static VOID EmptyTarget(VOID)
{
    ULONG i;

    for (i = 0; i < BLOCKS; i++)
    {
        free(Blocks[i]);
        Blocks[i] = NULL;
    }
    Target.Size = 0;
}

static VOID KeepDurable(BOOL Restore)
{
    UCHAR **To = Restore ? Blocks : Durable, **From = Restore ? Durable : Blocks;
    ULONG i;

    for (i = 0; i < BLOCKS; i++)
    {
        free(To[i]);
        To[i] = NULL;
        if (From[i] != NULL)
        {
            To[i] = malloc(BLOCK);
            memcpy(To[i], From[i], BLOCK);
        }
    }
}

static VOID Operation(VOID)
{
    if (++Operations == DieAt)
        longjmp(Death, 1);
}

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

DWORD WINAPI BaseSetLastNTError(NTSTATUS Status)
{
    return LastError = Status == STATUS_REQUEST_ABORTED ? ERROR_REQUEST_ABORTED : ERROR_GEN_FAILURE;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Name)
{
    HOST_CHECK(wcscmp(Name, L"target") == 0);
    return Target.Exists ? Target.Attributes : INVALID_FILE_ATTRIBUTES;
}

BOOL WINAPI SetFileAttributesW(LPCWSTR Name, DWORD Attributes)
{
    HOST_CHECK(wcscmp(Name, L"target") == 0);
    Target.Attributes = Attributes;
    return TRUE;
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { return calloc(1, Size); }
LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block) { free(Block); return TRUE; }
NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout) { return STATUS_SUCCESS; }
NTSTATUS BasepReadReparsePoint(HANDLE Handle, PREPARSE_DATA_BUFFER *Data) { return STATUS_NOT_A_REPARSE_POINT; }
NTSTATUS BasepWriteReparsePoint(HANDLE Handle, PREPARSE_DATA_BUFFER Data) { return STATUS_NOT_A_REPARSE_POINT; }

NTSTATUS BasepDeleteByHandle(HANDLE Handle)
{
    HOST_CHECK(((OPENED *)Handle)->Of == &Target && Target.Exists);
    EmptyTarget();
    Target.Exists = FALSE;
    Deletes++;
    return STATUS_SUCCESS;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    DISK_FILE *Of = wcscmp(Name, L"source") == 0 ? &Source : &Target;
    ULONG i;

    HOST_CHECK(Of == &Source || wcscmp(Name, L"target") == 0);
    LastError = ERROR_FILE_NOT_FOUND;
    if (Disposition == OPEN_EXISTING && !Of->Exists)
        return INVALID_HANDLE_VALUE;
    LastError = ERROR_FILE_EXISTS;
    if (Disposition == CREATE_NEW && Of->Exists)
        return INVALID_HANDLE_VALUE;
    LastError = ERROR_ACCESS_DENIED;
    if (Of->Exists && (Of->Attributes & FILE_ATTRIBUTE_READONLY) && ((Access & GENERIC_WRITE) || Disposition == CREATE_ALWAYS))
        return INVALID_HANDLE_VALUE;
    LastError = ERROR_SHARING_VIOLATION;
    if (Of == &Target && TakenWhenWritable && (Access & GENERIC_WRITE))
        return INVALID_HANDLE_VALUE;
    LastError = Disposition == CREATE_ALWAYS && Of->Exists ? ERROR_ALREADY_EXISTS : NO_ERROR;
    if (Disposition != OPEN_EXISTING)
    {
        HOST_CHECK(Of == &Target);
        EmptyTarget();
        Target.Exists = TRUE;
        Target.Attributes = Flags | FILE_ATTRIBUTE_ARCHIVE;
        Target.Created = Target.Written = 1;
    }
    for (i = 0; i < ARRAYSIZE(Opens) && Opens[i].Of != NULL; i++)
        ;
    HOST_CHECK(i < ARRAYSIZE(Opens));
    Opens[i] = (OPENED){ Of, Access, 0 };
    return &Opens[i];
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    ((OPENED *)Handle)->Of = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    DISK_FILE *Of = ((OPENED *)Handle)->Of;

    memset(Buffer, 0, Length);
    if (Class == FileStandardInformation)
    {
        ((PFILE_STANDARD_INFORMATION)Buffer)->EndOfFile.QuadPart = Of->Size;
    }
    else if (Class == FileBasicInformation)
    {
        PFILE_BASIC_INFORMATION Basic = Buffer;

        Basic->CreationTime.QuadPart = Of->Created;
        Basic->LastWriteTime.QuadPart = Of->Written;
        Basic->FileAttributes = Of->Attributes;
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
    HOST_CHECK(((OPENED *)Handle)->Of == &Target);
    Operation();
    if (Class == FileEndOfFileInformation)
    {
        Target.Size = ((PFILE_END_OF_FILE_INFORMATION)Buffer)->EndOfFile.QuadPart;
    }
    else
    {
        PFILE_BASIC_INFORMATION Basic = Buffer;

        HOST_CHECK(Class == FileBasicInformation);
        if (Basic->LastWriteTime.QuadPart != 0)
            Target.Written = Basic->LastWriteTime.QuadPart;
        if (Basic->FileAttributes != 0)
            Target.Attributes = Basic->FileAttributes;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length,
                                            FS_INFORMATION_CLASS Class)
{
    memset(Buffer, 0, Length);
    if (Class == FileFsSizeInformation)
    {
        ((PFILE_FS_SIZE_INFORMATION)Buffer)->BytesPerSector = Sector;
        return STATUS_SUCCESS;
    }
    if (Class == FileFsAttributeInformation)
        return STATUS_SUCCESS;
    HOST_CHECK(Class == FileFsDeviceInformation);
    ((PFILE_FS_DEVICE_INFORMATION)Buffer)->DeviceType = FILE_DEVICE_DISK;
    ((PFILE_FS_DEVICE_INFORMATION)Buffer)->Characteristics = ((OPENED *)Handle)->Of->Remote ? FILE_REMOTE_DEVICE : 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtAllocateVirtualMemory(HANDLE Process, PVOID *Address, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type, ULONG Protect)
{
    static UCHAR Region[0x100000];

    HOST_CHECK(*Size <= sizeof(Region));
    *Address = Region;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtFreeVirtualMemory(HANDLE Process, PVOID *Address, PSIZE_T Size, ULONG Type) { return STATUS_SUCCESS; }

NTSTATUS NTAPI NtFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(((OPENED *)Handle)->Of == &Target);
    Operation();
    if (PowerLoss)
        KeepDurable(FALSE);
    Unflushed = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
                          ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    OPENED *Opened = Handle;
    LONGLONG At = Offset != NULL ? Offset->QuadPart : Opened->At;
    ULONG i;

    HOST_CHECK(Opened->Access & GENERIC_READ);
    Operation();
    if (Opened->Of == &Source)
    {
        if (Sector != 0)
            HOST_CHECK_MSG(At % Sector == 0 && Length % Sector == 0, "a read of %u bytes at %lld", Length, At);
        if (FailRead >= 0 && FailRead >= At && FailRead < At + Length)
            return STATUS_FILE_LOCK_CONFLICT;
    }
    if (At >= Opened->Of->Size)
        return STATUS_END_OF_FILE;
    if (Length > Opened->Of->Size - At)
        Length = (ULONG)(Opened->Of->Size - At);
    for (i = 0; i < Length; i++)
        ((PUCHAR)Buffer)[i] = Opened->Of == &Source ? Byte(Source.Seed, At + i) : TargetByte(At + i);
    if (Opened->Of == &Source)
        BytesRead += Length;
    Opened->At = At + Length;
    Iosb->Information = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
                           ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    OPENED *Opened = Handle;
    LONGLONG At = Offset != NULL ? Offset->QuadPart : Opened->At;
    BOOL Position = At == 0 && Length == SAVED && *(PULONG)Buffer == 0x00387A9B;
    ULONG i;

    HOST_CHECK(Opened->Of == &Target && (Opened->Access & GENERIC_WRITE) && At + Length <= (LONGLONG)BLOCKS * BLOCK);
    Operation();
    if (FailWrite >= 0 && FailWrite >= At && FailWrite < At + Length && (FailWriteLength == 0 || FailWriteLength == Length))
    {
        for (i = 0; i < TornBytes; i++)
            SetTargetByte(At + i, ((PUCHAR)Buffer)[i]);
        return STATUS_CONNECTION_DISCONNECTED;
    }
    if (Position)
    {
        HOST_CHECK_MSG(!Unflushed, "the position %lld is saved before its data", ((PLONGLONG)Buffer)[5]);
        SavedWrites++;
    }
    else
    {
        Unflushed = TRUE;
    }
    for (i = 0; i < Length; i++)
    {
        SetTargetByte(At + i, ((PUCHAR)Buffer)[i]);
        if (Position && PowerLoss && Durable[0] != NULL)
            Durable[0][i] = ((PUCHAR)Buffer)[i];
    }
    if (At + Length > Target.Size)
        Target.Size = At + Length;
    BytesWritten += Length;
    Opened->At = At + Length;
    Iosb->Information = Length;
    return STATUS_SUCCESS;
}

static DWORD CALLBACK Progress(LARGE_INTEGER Size, LARGE_INTEGER Done, LARGE_INTEGER StreamSize, LARGE_INTEGER StreamDone,
                               DWORD Stream, DWORD Reason, HANDLE From, HANDLE To, LPVOID Data)
{
    HOST_CHECK(Size.QuadPart == Source.Size && StreamSize.QuadPart == Source.Size && Stream == 1);
    if (Calls < ARRAYSIZE(Call))
        Call[Calls] = (CALL){ Done.QuadPart, StreamDone.QuadPart, Reason };
    Calls++;
    if (Action == NOTHING || Done.QuadPart < ActAt)
        return PROGRESS_CONTINUE;
    if (Action == DIE)
        longjmp(Death, 1);
    if (Action == CANCEL_FLAG)
        CancelFlag = TRUE;
    return Action == STOP ? PROGRESS_STOP : Action == CANCEL ? PROGRESS_CANCEL : Action == QUIET ? PROGRESS_QUIET : PROGRESS_CONTINUE;
}

static BOOL Copy(DWORD Flags, ACTION Do, LONGLONG At)
{
    BOOL Copied = FALSE;
    ULONG i;

    Action = Do;
    ActAt = At;
    CancelFlag = Unflushed = FALSE;
    Calls = Operations = Deletes = SavedWrites = 0;
    BytesRead = BytesWritten = 0;
    LastError = NO_ERROR;
    if (setjmp(Death) == 0)
    {
        Copied = CopyFileExW(L"source", L"target", Progress, NULL, &CancelFlag, Flags);
        for (i = 0; i < ARRAYSIZE(Opens); i++)
            HOST_CHECK(Opens[i].Of == NULL);
    }
    memset(Opens, 0, sizeof(Opens));
    return Copied;
}

static VOID Start(LONGLONG Size, BOOL SourceRemote, BOOL TargetRemote)
{
    EmptyTarget();
    Source = (DISK_FILE){ TRUE, SourceRemote, Size, T0, T0, FILE_ATTRIBUTE_ARCHIVE, 0 };
    Target = (DISK_FILE){ FALSE, TargetRemote };
    Sector = DieAt = FailWriteLength = TornBytes = 0;
    TakenWhenWritable = FALSE;
    FailRead = FailWrite = -1;
}

static LONGLONG FirstWrong(LONGLONG From)
{
    LONGLONG i;

    for (i = From; i < Source.Size; i++)
        if (TargetByte(i) != Byte(Source.Seed, i))
            return i;
    return -1;
}

static VOID CheckWhole(PCSTR What)
{
    LONGLONG Wrong = Target.Exists ? FirstWrong(0) : 0;

    HOST_CHECK_MSG(Target.Exists && Target.Size == Source.Size && Wrong == -1, "%s: size %lld, first wrong byte %lld",
                   What, Target.Size, Wrong);
    HOST_CHECK_MSG(Target.Written == Source.Written, "%s: the time is %llx", What, Target.Written);
}

static VOID Mark(LONGLONG Offset) { SetTargetByte(Offset, (UCHAR)~Byte(Source.Seed, Offset)); }

static VOID CheckMark(PCSTR What, LONGLONG Offset, BOOL Continued)
{
    BOOL Left = TargetByte(Offset) != Byte(Source.Seed, Offset);

    HOST_CHECK_MSG(Left == Continued, "%s: %s", What, Left ? "continued" : "started over");
    SetTargetByte(Offset, Byte(Source.Seed, Offset));
}

static VOID Interrupt(PCSTR What)
{
    HOST_CHECK_MSG(!Copy(R, STOP, HALF) && LastError == ERROR_REQUEST_ABORTED, "%s: error %u", What, LastError);
    HOST_CHECK_MSG(Target.Exists && Deletes == 0, "%s: the unfinished target is gone", What);
}

static VOID SetField(ULONG Offset, LONGLONG Value, ULONG Length)
{
    USHORT Words[SAVED / 2];
    PUCHAR Saved = TargetBlock(0, TRUE);
    ULONG Sum = 0, i;

    memcpy(Saved + Offset, &Value, Length);
    memset(Saved + 52, 0, 4);
    memcpy(Words, Saved, SAVED);
    for (i = 0; i < ARRAYSIZE(Words); i++)
        Sum += Words[i];
    while (Sum >> 16)
        Sum = (Sum & 0xFFFF) + (Sum >> 16);
    memcpy(Saved + 52, &Sum, 4);
}

static VOID TestContinues(VOID)
{
    /* what Windows 11 10.0.26200 left for the same size, times and position */
    static const UCHAR Windows[SAVED] =
    {
        0x9b, 0x7a, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x00, 0x00, 0xd9, 0x01,
        0x00, 0x11, 0x11, 0x11, 0x00, 0x00, 0xd9, 0x01, 0x7b, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x7b, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xdd, 0xc4, 0x00, 0x00
    };
    static const struct { BOOL Source, Target; PCSTR Name; } Sides[] =
    {
        { FALSE, TRUE, "to a share" }, { TRUE, FALSE, "from a share" }, { TRUE, TRUE, "between shares" }
    };
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Sides); i++)
    {
        Start(SIZE, Sides[i].Source, Sides[i].Target);
        Interrupt(Sides[i].Name);
        HOST_CHECK(Calls == 65 && BytesRead == HALF && SavedWrites == 16 && Target.Size == SIZE);
        HOST_CHECK(Call[0].Reason == CALLBACK_STREAM_SWITCH && Call[0].Total == 0);
        HOST_CHECK(Call[1].Reason == CALLBACK_CHUNK_FINISHED && Call[1].Total == BLOCK && Call[1].Stream == BLOCK);
        for (j = 0; j < SAVED; j++)
            HOST_CHECK_MSG(TargetByte(j) == Windows[j], "%s: saved byte %u is %02x", Sides[i].Name, j, TargetByte(j));
        HOST_CHECK(Target.Written != Source.Written);

        Mark(1048576 + 77);
        HOST_CHECK_MSG(Copy(R, NOTHING, 0), "%s: error %u", Sides[i].Name, LastError);
        HOST_CHECK(Calls == 66 && BytesRead == SIZE - HALF + SAVED);
        HOST_CHECK(Call[0].Reason == CALLBACK_STREAM_SWITCH && Call[0].Total == HALF && Call[0].Stream == 0);
        HOST_CHECK(Call[1].Reason == CALLBACK_CHUNK_FINISHED && Call[1].Total == HALF + BLOCK && Call[1].Stream == HALF + BLOCK);
        HOST_CHECK(Call[65].Total == SIZE && Call[65].Stream == SIZE);
        CheckMark(Sides[i].Name, 1048576 + 77, TRUE);
        CheckWhole(Sides[i].Name);

        Start(SIZE, Sides[i].Source, Sides[i].Target);
        Copy(R, DIE, HALF);
        Copy(R, DIE, HALF + HALF / 2);
        Mark(HALF + 5);
        HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == HALF + HALF / 2);
        CheckMark("killed twice", HALF + 5, TRUE);
        CheckWhole("killed twice");

        Start(SIZE, Sides[i].Source, Sides[i].Target);
        HOST_CHECK(Copy(R, NOTHING, 0) && Calls == 130 && SavedWrites == 33 && BytesRead == SIZE + SAVED);
        CheckWhole("not interrupted");
        HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == 0 && BytesRead == SIZE + SAVED);
        CheckWhole("over a finished copy");

        Start(SIZE, Sides[i].Source, Sides[i].Target);
        HOST_CHECK(!Copy(R, CANCEL, HALF) && LastError == ERROR_REQUEST_ABORTED && !Target.Exists);
        HOST_CHECK(!Copy(R, CANCEL_FLAG, HALF) && LastError == ERROR_REQUEST_ABORTED && !Target.Exists);
        HOST_CHECK(Copy(R, QUIET, HALF) && Calls == 65);
        CheckWhole("quiet");
        Copy(R, STOP, HALF);
        HOST_CHECK(!Copy(R, CANCEL, 0) && !Target.Exists);
    }
}

static VOID TestOrdinary(VOID)
{
    static const struct { DWORD Flags; BOOL Remote; LONGLONG Size; ULONG Calls; } Cases[] =
    {
        { 0, FALSE, SIZE, 10 }, { R, FALSE, SIZE, 10 }, { 0, TRUE, SIZE, 10 }, { R, TRUE, 524287, 2 }, { R, TRUE, 524288, 9 },
        { R, TRUE, 0, 1 }, { R, TRUE, 1, 2 }, { R, TRUE, SAVED, 2 },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Start(Cases[i].Size, FALSE, Cases[i].Remote);
        HOST_CHECK_MSG(Copy(Cases[i].Flags, NOTHING, 0) && Calls == Cases[i].Calls, "case %u: %u calls", i, Calls);
        HOST_CHECK_MSG(Calls == 9 || (SavedWrites == 0 && BytesRead == Cases[i].Size && BytesWritten == Cases[i].Size),
                       "case %u: read %llu, wrote %llu", i, BytesRead, BytesWritten);
        CheckWhole("whole copy");
    }

    Start(SIZE, FALSE, FALSE);
    Copy(R, DIE, HALF);
    Mark(77777);
    HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == 0);
    CheckMark("local files", 77777, FALSE);
    CheckWhole("local files");
}

static VOID TestStartsOver(VOID)
{
    static const struct { PCSTR Name; ULONG Offset; LONGLONG Value; ULONG Length; } Fields[] =
    {
        { "signature", 0, 0x00387A9C, 4 }, { "streams", 4, 1, 4 }, { "creation time", 8, T0 + 1, 8 },
        { "write time", 16, T0 + 1, 8 }, { "size", 24, SIZE + 1, 8 }, { "total", 32, SIZE + 1, 8 },
        { "position 0", 40, 0, 8 }, { "position past the end", 40, SIZE + 1, 8 }, { "huge position", 40, 0x7FFFFFFF00000000, 8 },
        { "negative position", 40, -BLOCK, 8 }, { "position inside a chunk", 40, HALF + 1, 8 }, { "stream", 48, 1, 4 },
    };
    ULONG i;

    for (i = 0; i < SAVED; i++)
    {
        Start(SIZE, FALSE, TRUE);
        Interrupt("damaged");
        SetTargetByte(i, (UCHAR)~TargetByte(i));
        Mark(1048576 + 77);
        HOST_CHECK(Copy(R, NOTHING, 0));
        CheckMark("damaged saved byte", 1048576 + 77, FALSE);
        CheckWhole("damaged saved byte");
    }
    for (i = 0; i < ARRAYSIZE(Fields); i++)
    {
        Start(SIZE, FALSE, TRUE);
        Interrupt(Fields[i].Name);
        SetField(Fields[i].Offset, Fields[i].Value, Fields[i].Length);
        Mark(1048576 + 77);
        HOST_CHECK(Copy(R, NOTHING, 0));
        CheckMark(Fields[i].Name, 1048576 + 77, FALSE);
        CheckWhole(Fields[i].Name);
    }
    for (i = 0; i < 8; i++)
    {
        static const PCSTR Names[] = { "source written", "source created", "source grown", "source cut", "target cut",
                                       "target grown", "no flag", "target of 40 bytes" };

        Start(SIZE, FALSE, TRUE);
        Interrupt(Names[i]);
        Mark(1048576 + 77);
        if (i == 0) Source.Written++;
        if (i == 1) Source.Created++;
        if (i == 2) Source.Size += 1048576;
        if (i == 3) Source.Size -= 1048576;
        if (i == 4) Target.Size = HALF / 2;
        if (i == 5) Target.Size += 100000;
        if (i == 7) Target.Size = 40;
        HOST_CHECK(Copy(i == 6 ? 0 : R, NOTHING, 0) && Call[0].Total == 0);
        CheckMark(Names[i], 1048576 + 77, FALSE);
        CheckWhole(Names[i]);
    }

    /* neither system can see this one: the size and the times are the same */
    Start(SIZE, FALSE, TRUE);
    Interrupt("other content");
    Source.Seed = 5;
    HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == HALF && FirstWrong(HALF) == -1 && FirstWrong(SAVED) == SAVED);
}

static VOID TestExisting(VOID)
{
    Start(SIZE, FALSE, TRUE);
    Interrupt("existing");
    HOST_CHECK(!Copy(COPY_FILE_FAIL_IF_EXISTS, NOTHING, 0) && LastError == ERROR_FILE_EXISTS && Target.Exists);
    HOST_CHECK(Copy(R | COPY_FILE_FAIL_IF_EXISTS, NOTHING, 0) && Call[0].Total == HALF);
    CheckWhole("continued with FAIL_IF_EXISTS");
    HOST_CHECK(!Copy(R | COPY_FILE_FAIL_IF_EXISTS, NOTHING, 0) && LastError == ERROR_ALREADY_EXISTS);
    CheckWhole("finished with FAIL_IF_EXISTS");

    Start(0x7ffff, FALSE, TRUE);
    HOST_CHECK(Copy(R, NOTHING, 0));
    HOST_CHECK(!Copy(R | COPY_FILE_FAIL_IF_EXISTS, NOTHING, 0) && LastError == ERROR_FILE_EXISTS);

    Start(SIZE, FALSE, TRUE);
    Source.Attributes |= FILE_ATTRIBUTE_READONLY;
    Interrupt("read-only");
    HOST_CHECK(Target.Attributes == Source.Attributes);
    HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == HALF && Target.Attributes == Source.Attributes);
    CheckWhole("read-only");
    HOST_CHECK(!Copy(R, NOTHING, 0) && LastError == ERROR_ACCESS_DENIED && Target.Attributes == Source.Attributes);
    CheckWhole("finished read-only");

    Start(SIZE, FALSE, TRUE);
    Source.Attributes |= FILE_ATTRIBUTE_READONLY;
    Interrupt("read-only and taken");
    TakenWhenWritable = TRUE;
    HOST_CHECK(!Copy(R, NOTHING, 0) && LastError == ERROR_SHARING_VIOLATION);
    HOST_CHECK_MSG(Target.Exists && Target.Attributes == Source.Attributes, "taken: attributes %x", Target.Attributes);
    TakenWhenWritable = FALSE;
    HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == HALF);
    CheckWhole("read-only and taken");

    Start(SIZE, FALSE, TRUE);
    Interrupt("read-only target");
    Target.Attributes = FILE_ATTRIBUTE_READONLY;
    HOST_CHECK(!Copy(R, NOTHING, 0) && LastError == ERROR_ACCESS_DENIED && Target.Exists && BytesWritten == 0);
}

static VOID TestLarge(VOID)
{
    const LONGLONG Large = 5LL * 1024 * 1024 * 1024 + 123, Done = Large - 123 - 4 * 1048576;
    ULONG i;

    Start(Large, FALSE, TRUE);
    Target.Exists = TRUE;
    Target.Size = Large;
    Target.Attributes = FILE_ATTRIBUTE_ARCHIVE;
    SetField(0, 0x00387A9B, 8);
    SetField(8, T0, 8);
    SetField(16, T0, 8);
    SetField(24, Large, 8);
    SetField(32, Large, 8);
    SetField(40, Done, 8);
    Copy(R, DIE, 0);
    HOST_CHECK_MSG(Call[0].Total == Done, "past 4 GB: from %lld", Call[0].Total);
    if (Call[0].Total != Done)
        return;
    HOST_CHECK(!Copy(R, STOP, Done + 2 * 1048576) && Call[0].Total == Done);
    HOST_CHECK(Target.Exists && ((PLONGLONG)TargetBlock(0, FALSE))[5] == Done + 2 * 1048576);
    HOST_CHECK(Copy(R, NOTHING, 0) && Call[0].Total == Done + 2 * 1048576 && Call[Calls - 1].Total == Large);
    HOST_CHECK(FirstWrong(Done) == -1 && Target.Size == Large);
    for (i = 0; i < SAVED; i++)
        HOST_CHECK(TargetByte(i) == Byte(0, i));
    HOST_CHECK(TargetByte(BLOCK) == 0 && TargetByte(Done - 1) == 0);
}

static VOID TestErrors(VOID)
{
    static const struct { PCSTR Name; LONGLONG Read, Write; ULONG Length; LONGLONG From; } Cases[] =
    {
        { "reading in the middle", 5 * 1048576, -1, 0, 5 * 1048576 },
        { "writing in the middle", -1, 5 * 1048576 + BLOCK, 0, 5 * 1048576 },
        { "reading before the first saved position", 2 * BLOCK, -1, 0, 0 },
        { "saving the first position", -1, 0, SAVED, 0 },
    };
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Start(SIZE, FALSE, TRUE);
        FailRead = Cases[i].Read;
        FailWrite = Cases[i].Write;
        FailWriteLength = Cases[i].Length;
        HOST_CHECK_MSG(!Copy(R, NOTHING, 0) && LastError == ERROR_GEN_FAILURE, "%s: error %u", Cases[i].Name, LastError);
        HOST_CHECK_MSG(Target.Exists, "%s: the target is gone", Cases[i].Name);
        FailRead = FailWrite = -1;
        HOST_CHECK(Copy(R, NOTHING, 0));
        HOST_CHECK_MSG(Call[0].Total == Cases[i].From, "%s: from %lld", Cases[i].Name, Call[0].Total);
        CheckWhole(Cases[i].Name);
    }

    /* Windows 11 deletes the copy when it cannot read the first bytes again */
    Start(SIZE, FALSE, TRUE);
    Interrupt("reading the first bytes");
    FailRead = 0;
    HOST_CHECK(!Copy(R, NOTHING, 0) && LastError == ERROR_GEN_FAILURE && !Target.Exists);
    FailRead = -1;
    HOST_CHECK(Copy(R, NOTHING, 0));
    CheckWhole("after reading the first bytes failed");

    /* the share goes away while the first bytes are written, after any number of them */
    for (i = 0; i <= SAVED; i++)
    {
        Start(SIZE, FALSE, TRUE);
        Copy(R, STOP, SIZE);
        FailWrite = 0;
        FailWriteLength = SAVED;
        TornBytes = i;
        HOST_CHECK_MSG(!Copy(R, NOTHING, 0) && LastError == ERROR_GEN_FAILURE, "torn after %u: error %u", i, LastError);
        HOST_CHECK_MSG(Target.Exists && Deletes == 0, "torn after %u: the copy is gone", i);
        HOST_CHECK(Target.Written != Source.Written);
        FailWrite = -1;
        HOST_CHECK(Copy(R, NOTHING, 0));
        HOST_CHECK_MSG(Call[0].Total == (i == 0 ? SIZE : 0), "torn after %u: from %lld", i, Call[0].Total);
        CheckWhole("torn");
    }
    for (i = 1; i < SAVED; i++)
    {
        Start(SIZE, FALSE, TRUE);
        Interrupt("torn from the end");
        for (j = i; j < SAVED; j++)
            SetTargetByte(j, Byte(Source.Seed, j));
        HOST_CHECK_MSG(Copy(R, NOTHING, 0) && Call[0].Total == 0, "torn from %u: from %lld", i, Call[0].Total);
        CheckWhole("torn from the end");
    }

    Start(SIZE, FALSE, TRUE);
    Sector = 4096;
    HOST_CHECK(!Copy(R | COPY_FILE_NO_BUFFERING, STOP, HALF) && Target.Exists);
    HOST_CHECK(Copy(R | COPY_FILE_NO_BUFFERING, NOTHING, 0) && Call[0].Total == HALF);
    CheckWhole("unbuffered");
}

/* the machine or the program dies at every single step of the copy, and then again at a step of the second copy */
static VOID TestEveryStep(VOID)
{
    const LONGLONG Size = 1048576 + 123;
    ULONG Steps, Lost, i, Continued = 0;

    Start(Size, FALSE, TRUE);
    HOST_CHECK(Copy(R, NOTHING, 0));
    Steps = Operations;
    HOST_CHECK(Steps > 40);
    for (Lost = 0; Lost < 2; Lost++)
    {
        for (i = 1; i <= Steps; i++)
        {
            Start(Size, FALSE, TRUE);
            PowerLoss = Lost;
            KeepDurable(FALSE);
            DieAt = i;
            Copy(R, NOTHING, 0);
            if (Lost)
                KeepDurable(TRUE);
            DieAt = i / 2 + 1;
            Copy(R, NOTHING, 0);
            if (Lost)
                KeepDurable(TRUE);
            DieAt = 0;
            HOST_CHECK_MSG(Copy(R, NOTHING, 0), "step %u: error %u", i, LastError);
            Continued += Call[0].Total != 0;
            CheckWhole(Lost ? "power lost" : "killed");
            PowerLoss = FALSE;
        }
    }
    HOST_CHECK_MSG(Continued > Steps, "%u of %u continued", Continued, 2 * Steps);
}

int main(void)
{
    HostUseProcessorBlock(&Teb);
    TestContinues();
    TestOrdinary();
    TestStartsOver();
    TestExisting();
    TestLarge();
    TestErrors();
    TestEveryStep();
    return HOST_CHECK_DONE();
}
