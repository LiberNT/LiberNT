/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that file transfers act as the connected user and stay below the transfer root
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_LEAN_AND_MEAN
#include <apitest.h>
#include <aclapi.h>
#include <sddl.h>
#include <lm.h>
#include <winpr/custom-crypto.h>
#include "transfer.h"
#include "rdpclient.h"

#define TRANSFER_USER "rdpxfer"
#define ROOT L"C:\\RdpTransferTest"
#define OUTSIDE L"C:\\RdpTransferOutside"
#define JOB "0123456789abcdef0123456789abcdef"
#define STATUS_NO_SUCH_FILE_CODE 0xC000000F
#define STATUS_END_OF_FILE_CODE 0xC0000011

enum { FILE_REQUEST = 1, FILE_SOURCE, FILE_RESULT, FILE_DOWNLOAD };

typedef struct _FAKE_SHARE
{
    char Request[2048];
    BYTE Source[64];
    UINT32 SourceSize;
    char Result[2048];
    UINT32 ResultSize;
    BYTE Download[256];
    UINT32 DownloadSize;
    HANDLE ResultDone;
    void (*OnSourceOpen)(VOID);
    void (*OnSourceRead)(VOID);
} FAKE_SHARE;

static FAKE_SHARE Share;

static void
TransferLog(const char *Format, ...)
{
    char Line[512];
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Line, sizeof(Line) - 1, Format, Args);
    va_end(Args);
    Line[sizeof(Line) - 1] = 0;
    trace("%s\n", Line);
}

static UINT
FakeStart(RdpdrServerContext *Context)
{
    (void)Context;
    return CHANNEL_RC_OK;
}

static UINT
FakeStop(RdpdrServerContext *Context)
{
    (void)Context;
    return CHANNEL_RC_OK;
}

static UINT
FakeOpen(RdpdrServerContext *Context, void *Data, UINT32 Device, const char *Path, UINT32 Access, UINT32 Disposition)
{
    UINT32 Status = 0, File = 0;

    (void)Access;
    (void)Disposition;
    if (!strcmp(Path, "request.txt"))
    {
        if (Share.Request[0])
            File = FILE_REQUEST;
        else
            Status = STATUS_NO_SUCH_FILE_CODE;
    }
    else if (!strcmp(Path, "src.bin"))
    {
        File = FILE_SOURCE;
        if (Share.OnSourceOpen)
            Share.OnSourceOpen();
    }
    else if (!strcmp(Path, "results/" JOB ".txt"))
        File = FILE_RESULT;
    else if (!strcmp(Path, "out.bin"))
        File = FILE_DOWNLOAD;
    else
        Status = STATUS_NO_SUCH_FILE_CODE;
    Context->OnDriveOpenFileComplete(Context, Data, Status, Device, File);
    return CHANNEL_RC_OK;
}

static UINT
FakeRead(RdpdrServerContext *Context, void *Data, UINT32 Device, UINT32 File, UINT32 Length, UINT64 Offset)
{
    const BYTE *Bytes = NULL;
    UINT32 Size = 0;

    (void)Device;
    if (File == FILE_REQUEST)
    {
        Bytes = (const BYTE *)Share.Request;
        Size = (UINT32)strlen(Share.Request);
    }
    else if (File == FILE_SOURCE)
    {
        Bytes = Share.Source;
        Size = Share.SourceSize;
        if (Share.OnSourceRead)
            Share.OnSourceRead();
    }
    if (!Bytes || Offset >= Size)
    {
        Context->OnDriveReadFileComplete(Context, Data, STATUS_END_OF_FILE_CODE, NULL, 0);
        return CHANNEL_RC_OK;
    }
    Size = min(Size - (UINT32)Offset, Length);
    Context->OnDriveReadFileComplete(Context, Data, 0, (const char *)Bytes + Offset, Size);
    return CHANNEL_RC_OK;
}

static UINT
FakeWrite(RdpdrServerContext *Context, void *Data, UINT32 Device, UINT32 File, const char *Buffer, UINT32 Length,
          UINT64 Offset)
{
    char *Target = NULL;
    UINT32 Capacity = 0, *Size = NULL;

    (void)Device;
    if (File == FILE_RESULT)
    {
        Target = Share.Result;
        Capacity = sizeof(Share.Result) - 1;
        Size = &Share.ResultSize;
    }
    else if (File == FILE_DOWNLOAD)
    {
        Target = (char *)Share.Download;
        Capacity = sizeof(Share.Download);
        Size = &Share.DownloadSize;
    }
    if (!Target || Offset > Capacity || Length > Capacity - Offset)
    {
        Context->OnDriveWriteFileComplete(Context, Data, ERROR_DISK_FULL, 0);
        return CHANNEL_RC_OK;
    }
    memcpy(Target + Offset, Buffer, Length);
    *Size = max(*Size, (UINT32)Offset + Length);
    Context->OnDriveWriteFileComplete(Context, Data, 0, Length);
    return CHANNEL_RC_OK;
}

static UINT
FakeClose(RdpdrServerContext *Context, void *Data, UINT32 Device, UINT32 File)
{
    (void)Device;
    Context->OnDriveCloseFileComplete(Context, Data, 0);
    if (File == FILE_RESULT)
        SetEvent(Share.ResultDone);
    return CHANNEL_RC_OK;
}

static BOOL
RunJob(HANDLE Token, const char *Items)
{
    RdpdrServerContext Channel = { 0 };
    RdpdrDevice Device = { 0 };
    RDP_TRANSFER *Transfer;
    DWORD Wait;

    Share.Result[0] = 0;
    Share.ResultSize = 0;
    Share.DownloadSize = 0;
    _snprintf(Share.Request, sizeof(Share.Request), "RDPFILES1\t" JOB "\n%s", Items);
    Share.Request[sizeof(Share.Request) - 1] = 0;
    Share.ResultDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    Channel.Start = FakeStart;
    Channel.Stop = FakeStop;
    Channel.DriveOpenFile = FakeOpen;
    Channel.DriveReadFileEx = FakeRead;
    Channel.DriveWriteFileEx = FakeWrite;
    Channel.DriveCloseFile = FakeClose;
    Transfer = TransferAttach(&Channel, ROOT, Token, TransferLog);
    ok(Transfer != NULL, "TransferAttach failed: %lu\n", GetLastError());
    if (!Transfer)
    {
        CloseHandle(Share.ResultDone);
        return FALSE;
    }
    Device.DeviceType = RDPDR_DTYP_FILESYSTEM;
    Device.DeviceId = 7;
    strcpy(Device.PreferredDosName, "ROSXFER");
    Channel.OnDriveCreate(&Channel, &Device);
    Wait = WaitForSingleObject(Share.ResultDone, 60000);
    ok(Wait == WAIT_OBJECT_0, "The transfer wrote no result: %lu\n", Wait);
    TransferDetach(Transfer);
    CloseHandle(Share.ResultDone);
    Share.Result[Share.ResultSize] = 0;
    trace("Result:\n%s", Share.Result);
    return Wait == WAIT_OBJECT_0;
}

static BOOL
ItemStatus(unsigned Index, DWORD *Status)
{
    char Prefix[16];
    const char *Line;

    _snprintf(Prefix, sizeof(Prefix), "\n%u\t", Index);
    Prefix[sizeof(Prefix) - 1] = 0;
    Line = strstr(Share.Result, Prefix);
    if (!Line)
        return FALSE;
    *Status = strtoul(Line + strlen(Prefix), NULL, 16);
    return TRUE;
}

static VOID
ExpectItem(unsigned Index, DWORD Expected, const char *What)
{
    DWORD Status = 0xdeadbeef;

    ok(ItemStatus(Index, &Status), "%s has no result\n", What);
    ok(Status == Expected, "%s: status %08lx, expected %08lx\n", What, Status, Expected);
}

static BOOL
SetSddl(PCWSTR Path, PCWSTR Sddl)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Set;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, NULL))
        return FALSE;
    Set = SetFileSecurityW(Path, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, Descriptor);
    LocalFree(Descriptor);
    return Set;
}

static BOOL
WriteLocal(PCWSTR Path, const char *Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Done;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
    CloseHandle(File);
    return Done;
}

static VOID
RemoveTree(PCWSTR Path)
{
    WCHAR Pattern[MAX_PATH], Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    DWORD Attributes = GetFileAttributesW(Path);

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return;
    if (!(Attributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Path);
        return;
    }
    if (!(Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        _snwprintf(Pattern, MAX_PATH, L"%ls\\*", Path);
        Find = FindFirstFileW(Pattern, &Data);
        if (Find != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                    continue;
                _snwprintf(Child, MAX_PATH, L"%ls\\%ls", Path, Data.cFileName);
                RemoveTree(Child);
            } while (FindNextFileW(Find, &Data));
            FindClose(Find);
        }
    }
    RemoveDirectoryW(Path);
}

static VOID
SourceSha256(char *Hex)
{
    BYTE Digest[32];
    unsigned i;

    winpr_Digest(WINPR_MD_SHA256, Share.Source, Share.SourceSize, Digest, sizeof(Digest));
    for (i = 0; i < 32; i++)
        sprintf(Hex + i * 2, "%02x", Digest[i]);
}

static VOID
TestUserRights(VOID)
{
    WCHAR Password[32];
    char Items[1024], Hash[65];
    HANDLE Token;

    RemoveTree(ROOT);
    if (!CreateDirectoryW(ROOT, NULL) || !SetSddl(ROOT, L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)") ||
        !WriteLocal(ROOT L"\\public.txt", "public") || !WriteLocal(ROOT L"\\secret.txt", "secret") ||
        !SetSddl(ROOT L"\\secret.txt", L"D:P(A;;FA;;;SY)(A;;FA;;;BA)"))
    {
        skip("Cannot prepare %ls: %lu\n", ROOT, GetLastError());
        RemoveTree(ROOT);
        return;
    }
    if (!RdpTestAddUser(L"" TRANSFER_USER))
    {
        RemoveTree(ROOT);
        return;
    }
    MultiByteToWideChar(CP_ACP, 0, RdpTestPassword(), -1, Password, ARRAYSIZE(Password));
    if (!LogonUserW(L"" TRANSFER_USER, L".", Password, LOGON32_LOGON_NETWORK, LOGON32_PROVIDER_DEFAULT, &Token))
    {
        ok(0, "LogonUserW(%s) failed: %lu\n", TRANSFER_USER, GetLastError());
        NetUserDel(NULL, L"" TRANSFER_USER);
        RemoveTree(ROOT);
        return;
    }
    memcpy(Share.Source, "uploaded", 8);
    Share.SourceSize = 8;
    SourceSha256(Hash);
    _snprintf(Items, sizeof(Items), "GET\t0\t-\tpublic.txt\tout.bin\nGET\t0\t-\tsecret.txt\tout.bin\n"
              "PUT\t%u\t%s\tsrc.bin\tplaced.bin\nMKDIR\t0\t-\t-\tmade\n", Share.SourceSize, Hash);
    Items[sizeof(Items) - 1] = 0;
    if (RunJob(Token, Items))
    {
        ExpectItem(0, 0, "Reading a file the user may read");
        ExpectItem(1, ERROR_ACCESS_DENIED, "Reading a file only administrators may read");
        ExpectItem(2, ERROR_ACCESS_DENIED, "Writing where the user may not write");
        ExpectItem(3, ERROR_ACCESS_DENIED, "Creating a directory where the user may not");
        ok(GetFileAttributesW(ROOT L"\\placed.bin") == INVALID_FILE_ATTRIBUTES, "The upload was written for the user\n");
        ok(GetFileAttributesW(ROOT L"\\made") == INVALID_FILE_ATTRIBUTES, "The directory was created for the user\n");
    }
    CloseHandle(Token);
    NetUserDel(NULL, L"" TRANSFER_USER);
    RemoveTree(ROOT);
}

static BOOL SwapMoved, SwapLinked, Escaped;

static void
SwapDirectoryForJunction(VOID)
{
    SwapMoved = MoveFileW(ROOT L"\\sub", ROOT L"\\sub.old");
    if (SwapMoved)
        SwapLinked = RdpTestCreateJunction(ROOT L"\\sub", L"\\??\\" OUTSIDE);
}

static void
LookOutside(VOID)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW(OUTSIDE L"\\*.part", &Data);

    if (Find != INVALID_HANDLE_VALUE)
    {
        Escaped = TRUE;
        FindClose(Find);
    }
}

static VOID
TestParentSwap(VOID)
{
    char Items[512], Hash[65];
    DWORD Status = 0;

    RemoveTree(ROOT);
    RemoveTree(OUTSIDE);
    if (!CreateDirectoryW(ROOT, NULL) || !CreateDirectoryW(ROOT L"\\sub", NULL) || !CreateDirectoryW(OUTSIDE, NULL))
    {
        skip("Cannot prepare %ls: %lu\n", ROOT, GetLastError());
        RemoveTree(ROOT);
        RemoveTree(OUTSIDE);
        return;
    }
    SwapMoved = SwapLinked = Escaped = FALSE;
    memcpy(Share.Source, "swapped!", 8);
    Share.SourceSize = 8;
    SourceSha256(Hash);
    _snprintf(Items, sizeof(Items), "PUT\t%u\t%s\tsrc.bin\tsub/f.bin\n", Share.SourceSize, Hash);
    Items[sizeof(Items) - 1] = 0;
    Share.OnSourceOpen = SwapDirectoryForJunction;
    Share.OnSourceRead = LookOutside;
    if (RunJob(NULL, Items))
    {
        ok(ItemStatus(0, &Status), "The upload has no result\n");
        ok(!Escaped, "The upload wrote below %ls through a junction (moved %d, linked %d)\n", OUTSIDE, SwapMoved,
           SwapLinked);
        if (!SwapMoved)
        {
            ok(Status == 0, "The upload failed: %08lx\n", Status);
            ok(GetFileAttributesW(ROOT L"\\sub\\f.bin") != INVALID_FILE_ATTRIBUTES, "The upload is missing\n");
        }
    }
    Share.OnSourceOpen = NULL;
    Share.OnSourceRead = NULL;
    RemoveDirectoryW(ROOT L"\\sub");
    RemoveTree(ROOT);
    RemoveTree(OUTSIDE);
}

START_TEST(TransferFiles)
{
    TestUserRights();
    TestParentSwap();
}
