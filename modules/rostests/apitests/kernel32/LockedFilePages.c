/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page of a mapped file that a pending transfer holds, while the file is written through a handle or cut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <apitest.h>
#include <strsafe.h>

#define ANY_SHARE (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define PAGE 0x1000
#define FILE_PAGES 16
#define FILL_BYTES (4 * 1024 * 1024)
#define PARTS 4
#define PART (PAGE / PARTS)

typedef enum _HOLD
{
    NotHeld,
    HeldForReading,
    HeldForWriting
} HOLD;

typedef struct _WRITE_CASE
{
    PCSTR Name;
    HOLD Hold;
    BOOL Changed;
    BOOL Unmapped;
    DWORD Flags;
    DWORD Offset;
    DWORD Length;
    CHAR Sent;
    CHAR Last;
} WRITE_CASE;

/* A device that reads the page sees a write through the cache; one that writes the page has the last word over it */
static const WRITE_CASE WriteCases[] =
{
    { "no transfer, no buffering", NotHeld, FALSE, FALSE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 0, 'B' },
    { "sent, no buffering", HeldForReading, FALSE, FALSE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 'A', 'B' },
    { "changed and sent, no buffering", HeldForReading, TRUE, FALSE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 'M', 'B' },
    { "sent, view gone, no buffering", HeldForReading, FALSE, TRUE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 'A', 'B' },
    { "received, no buffering", HeldForWriting, FALSE, FALSE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 0, 'B' },
    { "changed and received, no buffering", HeldForWriting, TRUE, FALSE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 0, 'B' },
    { "received, view gone, no buffering", HeldForWriting, FALSE, TRUE, FILE_FLAG_NO_BUFFERING, 0, PAGE, 0, 'B' },
    { "no transfer, write-through", NotHeld, FALSE, FALSE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 0, 'B' },
    { "sent, write-through", HeldForReading, FALSE, FALSE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 'B', 'B' },
    { "changed and sent, write-through", HeldForReading, TRUE, FALSE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 'B', 'B' },
    { "sent, view gone, write-through", HeldForReading, FALSE, TRUE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 'B', 'B' },
    { "sent, part written through", HeldForReading, FALSE, FALSE, FILE_FLAG_WRITE_THROUGH, 100, 1000, 'B', 'B' },
    { "sent, cached", HeldForReading, FALSE, FALSE, 0, 0, PAGE, 'B', 'B' },
    { "received, write-through", HeldForWriting, FALSE, FALSE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 0, 'D' },
    { "changed and received, write-through", HeldForWriting, TRUE, FALSE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 0, 'D' },
    { "received, view gone, write-through", HeldForWriting, FALSE, TRUE, FILE_FLAG_WRITE_THROUGH, 0, PAGE, 0, 'D' },
    { "received, part written through", HeldForWriting, FALSE, FALSE, FILE_FLAG_WRITE_THROUGH, 100, 1000, 0, 'D' },
    { "received, cached", HeldForWriting, FALSE, FALSE, 0, 0, PAGE, 0, 'D' },
};

typedef enum _CUT_KIND
{
    CutEndOfFile,
    CutAllocation,
    CutByOverwriting,
    CutByDeleting
} CUT_KIND;

typedef struct _CUT_CASE
{
    PCSTR Name;
    CUT_KIND Kind;
    LONGLONG Size;
    DWORD Error;
} CUT_CASE;

/* What Windows 11 answers while a transfer writes to the second page, wherever the new end is */
static const CUT_CASE CutCases[] =
{
    { "end of file at 0", CutEndOfFile, 0, ERROR_USER_MAPPED_FILE },
    { "end of file in front of the page", CutEndOfFile, PAGE, ERROR_USER_MAPPED_FILE },
    { "end of file in the page", CutEndOfFile, PAGE + 100, ERROR_USER_MAPPED_FILE },
    { "end of file behind the page", CutEndOfFile, 8 * PAGE, ERROR_USER_MAPPED_FILE },
    { "end of file one page less", CutEndOfFile, (FILE_PAGES - 1) * PAGE, ERROR_USER_MAPPED_FILE },
    { "end of file unchanged", CutEndOfFile, FILE_PAGES * PAGE, ERROR_SUCCESS },
    { "end of file further away", CutEndOfFile, 2 * FILE_PAGES * PAGE, ERROR_SUCCESS },
    { "allocation in front of the page", CutAllocation, PAGE, ERROR_USER_MAPPED_FILE },
    { "allocation behind the page", CutAllocation, 8 * PAGE, ERROR_USER_MAPPED_FILE },
    { "overwritten", CutByOverwriting, 0, ERROR_USER_MAPPED_FILE },
    { "deleted", CutByDeleting, FILE_PAGES * PAGE, ERROR_ACCESS_DENIED },
};

typedef struct _TRANSFER
{
    OVERLAPPED Io;
    WSABUF Data;
    SOCKET Socket;
    BOOL Pending;
} TRANSFER;

static WCHAR Name[MAX_PATH];
static PCHAR Aligned, Filler;
static SOCKET Sender, Receiver;
static HANDLE File;
static PCHAR View;
static TRANSFER Fill, Held[PARTS];

static HANDLE
Open(_In_ DWORD Disposition, _In_ DWORD Flags)
{
    HANDLE Handle = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, ANY_SHARE, NULL, Disposition, Flags, NULL);

    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    return Handle;
}

static VOID
Put(_In_ HANDLE Handle, _In_ DWORD Offset, _In_ DWORD Length, _In_ CHAR Letter)
{
    OVERLAPPED At = { 0 };
    DWORD Done = 0;

    At.Offset = Offset;
    FillMemory(Aligned, Length, Letter);
    ok(WriteFile(Handle, Aligned, Length, &Done, &At) && Done == Length, "WriteFile failed: %lu, %lu bytes\n",
       GetLastError(), Done);
}

static VOID
CheckBytes(_In_ PCSTR Case, _In_ PCSTR When, _In_ PCSTR Where, _In_ const CHAR *Data, _In_ DWORD Length, _In_ CHAR Letter)
{
    DWORD i;

    for (i = 0; i < Length && Data[i] == Letter; i++);
    ok(i == Length, "%s, %s: byte %lu of the %s is '%c' and not '%c'\n", Case, When, i, Where,
       i == Length || !Data[i] ? '0' : Data[i], Letter ? Letter : '0');
}

/* The page through the view, a new view, a cached and an uncached handle */
static VOID
CheckPage(_In_ PCSTR Case, _In_ PCSTR When, _In_ DWORD Offset, _In_ DWORD Length, _In_ CHAR Letter)
{
    HANDLE Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    PCHAR Other = Mapping ? MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
    ULONG i;

    ok(Other != NULL, "%s, %s: mapping the file failed: %lu\n", Case, When, GetLastError());
    if (View)
        CheckBytes(Case, When, "view", View + PAGE + Offset, Length, Letter);
    if (Other)
        CheckBytes(Case, When, "new view", Other + PAGE + Offset, Length, Letter);
    for (i = 0; i < 2; i++)
    {
        HANDLE Reader = Open(OPEN_EXISTING, i ? FILE_FLAG_NO_BUFFERING : 0);
        OVERLAPPED At = { 0 };
        DWORD Done = 0;

        At.Offset = PAGE;
        ok(ReadFile(Reader, Aligned, PAGE, &Done, &At) && Done == PAGE, "%s, %s: ReadFile failed: %lu\n", Case, When,
           GetLastError());
        CheckBytes(Case, When, i ? "uncached file" : "cached file", Aligned + Offset, Length, Letter);
        CloseHandle(Reader);
    }
    if (Other)
        UnmapViewOfFile(Other);
    if (Mapping)
        CloseHandle(Mapping);
}

static BOOL
Connect(VOID)
{
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in Address = { 0 };
    int Size = sizeof(Address), Zero = 0;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) && !listen(Listener, 1) &&
       !getsockname(Listener, (struct sockaddr *)&Address, &Size), "listening failed: %d\n", WSAGetLastError());
    Sender = WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(!setsockopt(Sender, SOL_SOCKET, SO_SNDBUF, (PCHAR)&Zero, sizeof(Zero)), "setsockopt failed: %d\n", WSAGetLastError());
    ok(!connect(Sender, (struct sockaddr *)&Address, sizeof(Address)), "connect failed: %d\n", WSAGetLastError());
    Receiver = accept(Listener, NULL, NULL);
    ok(Receiver != INVALID_SOCKET, "accept failed: %d\n", WSAGetLastError());
    closesocket(Listener);
    return Receiver != INVALID_SOCKET;
}

static BOOL
Begin(_Out_ TRANSFER *Transfer, _In_ BOOL Send, _In_ PCHAR Data, _In_ ULONG Length)
{
    DWORD Done, Flags = 0;
    int Result;

    ZeroMemory(Transfer, sizeof(*Transfer));
    Transfer->Io.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Transfer->Data.buf = Data;
    Transfer->Data.len = Length;
    Transfer->Socket = Send ? Sender : Receiver;
    Result = Send ? WSASend(Sender, &Transfer->Data, 1, &Done, 0, &Transfer->Io, NULL)
                  : WSARecv(Receiver, &Transfer->Data, 1, &Done, &Flags, &Transfer->Io, NULL);
    Transfer->Pending = Result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING;
    ok(Transfer->Pending, "the transfer returned %d, error %d\n", Result, WSAGetLastError());
    return Transfer->Pending;
}

static VOID
End(_Inout_ TRANSFER *Transfer)
{
    DWORD Done = 0, Flags;

    ok(WSAGetOverlappedResult(Transfer->Socket, &Transfer->Io, &Done, TRUE, &Flags) && Done == Transfer->Data.len,
       "the transfer ended with error %d, %lu bytes\n", WSAGetLastError(), Done);
    CloseHandle(Transfer->Io.hEvent);
    ZeroMemory(Transfer, sizeof(*Transfer));
}

static VOID
Drop(_Inout_ TRANSFER *Transfer)
{
    if (Transfer->Pending)
    {
        CancelIoEx((HANDLE)Transfer->Socket, &Transfer->Io);
        WaitForSingleObject(Transfer->Io.hEvent, INFINITE);
    }
    if (Transfer->Io.hEvent)
        CloseHandle(Transfer->Io.hEvent);
    ZeroMemory(Transfer, sizeof(*Transfer));
}

static VOID
Receive(_Out_writes_bytes_(Length) PCHAR Data, _In_ DWORD Length)
{
    DWORD At = 0;
    int Got = 1;

    while (At < Length && Got > 0)
    {
        Got = recv(Receiver, Data + At, Length - At, 0);
        if (Got > 0)
            At += Got;
    }
    ok(At == Length, "recv failed: %d, %lu bytes\n", WSAGetLastError(), At);
}

static VOID
Unmap(VOID)
{
    if (View)
        UnmapViewOfFile(View);
    View = NULL;
}

/* A new file, mapped, whose second page a transfer holds until EndHold */
static BOOL
BeginHold(_In_ HOLD Hold, _In_ BOOL Changed, _In_ BOOL Unmapped)
{
    HANDLE Mapping;
    BOOL Pending = TRUE;
    ULONG i;

    File = Open(CREATE_ALWAYS, 0);
    FillMemory(Aligned, FILE_PAGES * PAGE, 'A');
    Put(File, 0, FILE_PAGES * PAGE, 'A');
    FlushFileBuffers(File);
    Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    View = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(View != NULL, "mapping the file failed: %lu\n", GetLastError());
    if (Mapping)
        CloseHandle(Mapping);
    if (!View || (Hold != NotHeld && !Connect()))
        return FALSE;
    if (Changed)
        FillMemory(View + PAGE, PAGE, 'M');
    if (Hold == HeldForReading)
    {
        /* Fills the window of the connection, so that the page has to wait */
        Pending = Begin(&Fill, TRUE, Filler, FILL_BYTES) && Begin(&Held[0], TRUE, View + PAGE, PAGE);
    }
    else if (Hold == HeldForWriting)
    {
        /* Each part fits into one segment, so that it ends its receive whole */
        for (i = 0; i < PARTS && Pending; i++)
            Pending = Begin(&Held[i], FALSE, View + PAGE + i * PART, PART);
    }
    if (!Pending)
    {
        Drop(&Fill);
        for (i = 0; i < PARTS; i++)
            Drop(&Held[i]);
        closesocket(Sender);
        closesocket(Receiver);
        return FALSE;
    }
    if (Unmapped)
        Unmap();
    return TRUE;
}

/* What was checked before this was checked while the transfer had the page */
static VOID
CheckHeld(_In_ PCSTR Case, _In_ HOLD Hold)
{
    ULONG Count = Hold == NotHeld ? 0 : Hold == HeldForReading ? 1 : PARTS;
    ULONG i;

    for (i = 0; i < Count; i++)
        ok(WaitForSingleObject(Held[i].Io.hEvent, 0) == WAIT_TIMEOUT, "%s: transfer %lu ended before the check\n", Case, i);
}

static VOID
EndHold(_In_ PCSTR Case, _In_ HOLD Hold, _In_ DWORD Offset, _In_ DWORD Length, _In_ CHAR Sent)
{
    ULONG i;

    if (Hold == HeldForReading)
    {
        Receive(Filler + FILL_BYTES, FILL_BYTES);
        Receive(Aligned, PAGE);
        End(&Fill);
        End(&Held[0]);
        CheckBytes(Case, "sent", "transfer", Aligned + Offset, Length, Sent);
    }
    else if (Hold == HeldForWriting)
    {
        FillMemory(Aligned, PART, 'D');
        for (i = 0; i < PARTS; i++)
        {
            ok(send(Sender, Aligned, PART, 0) == PART, "send failed: %d\n", WSAGetLastError());
            End(&Held[i]);
        }
    }
    if (Hold != NotHeld)
    {
        closesocket(Sender);
        closesocket(Receiver);
    }
}

static VOID
CheckAfter(_In_ PCSTR Case, _In_ DWORD Offset, _In_ DWORD Length, _In_ CHAR Letter)
{
    CheckPage(Case, "after the transfer", Offset, Length, Letter);
    if (View)
        ok(FlushViewOfFile(View, 0), "%s: FlushViewOfFile failed: %lu\n", Case, GetLastError());
    ok(FlushFileBuffers(File), "%s: FlushFileBuffers failed: %lu\n", Case, GetLastError());
    CheckPage(Case, "after a flush", Offset, Length, Letter);
    Unmap();
    CheckPage(Case, "after the view is gone", Offset, Length, Letter);
    CloseHandle(File);
    File = Open(OPEN_EXISTING, 0);
    CheckPage(Case, "opened again", Offset, Length, Letter);
}

static VOID
Finish(VOID)
{
    Unmap();
    CloseHandle(File);
    ok(DeleteFileW(Name), "DeleteFileW failed: %lu\n", GetLastError());
}

static VOID
TestWrite(_In_ const WRITE_CASE *Case)
{
    CHAR Around = Case->Hold == HeldForWriting ? 'D' : 'A';
    HANDLE Writer;

    if (BeginHold(Case->Hold, Case->Changed, Case->Unmapped))
    {
        Writer = Open(OPEN_EXISTING, Case->Flags);
        Put(Writer, PAGE + Case->Offset, Case->Length, 'B');
        CloseHandle(Writer);
        CheckPage(Case->Name, "during the transfer", Case->Offset, Case->Length, 'B');
        if (Case->Offset)
            CheckPage(Case->Name, "in front, during the transfer", 0, Case->Offset, 'A');
        CheckHeld(Case->Name, Case->Hold);
        EndHold(Case->Name, Case->Hold, Case->Offset, Case->Length, Case->Sent);
        if (Case->Offset)
        {
            CheckPage(Case->Name, "in front", 0, Case->Offset, Around);
            CheckPage(Case->Name, "behind", Case->Offset + Case->Length, PAGE - Case->Offset - Case->Length, Around);
        }
        CheckAfter(Case->Name, Case->Offset, Case->Length, Case->Last);
    }
    Finish();
}

static DWORD
Cut(_In_ const CUT_CASE *Case)
{
    FILE_ALLOCATION_INFO Allocation;
    FILE_DISPOSITION_INFO Disposition = { TRUE };
    LARGE_INTEGER Size;
    DWORD Error = ERROR_SUCCESS;
    HANDLE Handle;

    Size.QuadPart = Case->Size;
    Allocation.AllocationSize.QuadPart = Case->Size;
    if (Case->Kind == CutEndOfFile)
    {
        if (!SetFilePointerEx(File, Size, NULL, FILE_BEGIN) || !SetEndOfFile(File))
            Error = GetLastError();
        return Error;
    }
    if (Case->Kind == CutAllocation)
    {
        if (!SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation)))
            Error = GetLastError();
        return Error;
    }
    Handle = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE | DELETE, ANY_SHARE, NULL,
                         Case->Kind == CutByOverwriting ? CREATE_ALWAYS : OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (Case->Kind == CutByDeleting)
    {
        if (!SetFileInformationByHandle(Handle, FileDispositionInfo, &Disposition, sizeof(Disposition)))
            Error = GetLastError();
        Disposition.DeleteFile = FALSE;
        if (Error == ERROR_SUCCESS)
            ok(SetFileInformationByHandle(Handle, FileDispositionInfo, &Disposition, sizeof(Disposition)),
               "%s: keeping the file failed: %lu\n", Case->Name, GetLastError());
    }
    CloseHandle(Handle);
    return Error;
}

static BOOL
CheckCut(_In_ const CUT_CASE *Case, _In_ PCSTR When, _In_ DWORD Expected)
{
    LONGLONG Left = Expected == ERROR_SUCCESS ? Case->Size : FILE_PAGES * PAGE;
    DWORD Error = Cut(Case);
    LARGE_INTEGER Size = { 0 };

    ok(Error == Expected, "%s, %s: error %lu and not %lu\n", Case->Name, When, Error, Expected);
    ok(GetFileSizeEx(File, &Size) && Size.QuadPart == Left, "%s, %s: the file has %I64d bytes and not %I64d\n",
       Case->Name, When, Size.QuadPart, Left);
    return Size.QuadPart == Left;
}

static VOID
TestCut(_In_ const CUT_CASE *Case, _In_ HOLD Hold, _In_ BOOL Changed)
{
    CUT_CASE Whole = { Case->Name, CutEndOfFile, FILE_PAGES * PAGE, ERROR_SUCCESS };
    DWORD Kept = Case->Size > PAGE && Case->Size < 2 * PAGE ? (DWORD)Case->Size - PAGE : PAGE;
    BOOL Good;

    if (BeginHold(Hold, Changed, TRUE))
    {
        Good = CheckCut(Case, Hold == HeldForWriting ? "receiving" : "sending",
                        Hold == HeldForWriting ? Case->Error : ERROR_SUCCESS);
        CheckHeld(Case->Name, Hold);
        if (Hold == HeldForWriting && Case->Error != ERROR_SUCCESS)
        {
            EndHold(Case->Name, Hold, 0, PAGE, 0);
            if (Good)
                CheckPage(Case->Name, "received", 0, PAGE, 'D');
        }
        else
        {
            EndHold(Case->Name, Hold, 0, Kept, Changed ? 'M' : 'A');
            CheckBytes(Case->Name, "sent behind the new end", "transfer", Aligned + Kept, PAGE - Kept, 0);
        }
        CheckCut(Case, "after the transfer", ERROR_SUCCESS);
        Good = CheckCut(&Whole, "whole again", ERROR_SUCCESS);
        if (Good && Case->Size <= PAGE)
            CheckPage(Case->Name, "whole again", 0, PAGE, 0);
    }
    Finish();
}

START_TEST(LockedFilePages)
{
    WCHAR Folder[MAX_PATH];
    WSADATA Data;
    ULONG i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    ok(GetTempPathW(_countof(Folder), Folder) && GetTempFileNameW(Folder, L"lfp", 0, Name), "no name for the file\n");
    Aligned = VirtualAlloc(NULL, FILE_PAGES * PAGE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Filler = VirtualAlloc(NULL, 2 * FILL_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Aligned || !Filler)
    {
        skip("no memory\n");
        return;
    }
    for (i = 0; i < _countof(WriteCases); i++)
        TestWrite(&WriteCases[i]);
    for (i = 0; i < 4 * _countof(CutCases); i++)
        TestCut(&CutCases[i / 4], (i & 1) ? HeldForWriting : HeldForReading, (i & 2) != 0);
    VirtualFree(Filler, 0, MEM_RELEASE);
    VirtualFree(Aligned, 0, MEM_RELEASE);
    WSACleanup();
}
