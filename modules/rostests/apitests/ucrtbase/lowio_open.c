/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test lowio narrow and wide open and sharing behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include "lowio_testlib.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <wchar.h>

static unsigned HandlerCalls;

static void __cdecl InvalidHandler(const wchar_t *Expression,
                                   const wchar_t *Function,
                                   const wchar_t *File,
                                   unsigned int Line,
                                   uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++HandlerCalls;
}

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
    HandlerCalls = 0;
}

static void CheckState(const char *Label, int ExpectedErrno,
                       unsigned long ExpectedDosErrno, unsigned ExpectedHandlerCalls)
{
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n",
       Label, errno, ExpectedErrno);
    ok(DosError() == ExpectedDosErrno,
       "%s doserrno is %lu, expected %lu\n",
       Label, DosError(), ExpectedDosErrno);
    ok(HandlerCalls == ExpectedHandlerCalls,
       "%s invoked the invalid-parameter handler %u times, expected %u\n",
       Label, HandlerCalls, ExpectedHandlerCalls);
}

static void SeedFile(const char *Path, const char *Text)
{
    FILE *Stream;

    DeleteFileA(Path);
    Stream = fopen(Path, "wb");
    ok(Stream != NULL, "failed to seed %s\n", Path);
    if (!Stream)
        return;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
}

static long FileSize(const char *Path)
{
    HANDLE File;
    DWORD Size = INVALID_FILE_SIZE;

    File = CreateFileA(Path, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != LongToHandle(-1))
    {
        Size = GetFileSize(File, NULL);
        CloseHandle(File);
    }
    return (long)Size;
}

static int FileBytesEqual(const char *Path, const char *Expected, size_t Count)
{
    char Actual[16];
    HANDLE File;
    DWORD Length = 0;
    int Result = 0;

    memset(Actual, 0, sizeof(Actual));
    File = CreateFileA(Path, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == LongToHandle(-1))
        return 0;
    if (ReadFile(File, Actual, sizeof(Actual), &Length, NULL) && Length == Count)
        Result = memcmp(Actual, Expected, Count) == 0;
    CloseHandle(File);
    return Result;
}

static void CloseDescriptor(int Descriptor)
{
    if (Descriptor >= 0)
        ok(_close(Descriptor) == 0, "close of %d failed\n", Descriptor);
}

static void OpenFailure(const char *Label, const char *Path, int Flags, int Pmode,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Descriptor;

    ResetState();
    Descriptor = _open(Path, Flags, Pmode);
    ok(Descriptor == -1, "%s returned %d, expected -1\n", Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
    CloseDescriptor(Descriptor);
}

static void WideOpenFailure(const char *Label, const wchar_t *Path, int Flags,
                            int ExpectedErrno, unsigned long ExpectedDosErrno,
                            unsigned ExpectedHandlerCalls)
{
    int Descriptor;

    ResetState();
    Descriptor = _wopen(Path, Flags, 0);
    ok(Descriptor == -1, "%s returned %d, expected -1\n", Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
    CloseDescriptor(Descriptor);
}

static void SharedOpenFailure(const char *Label, const char *Path, int Flags, int Share,
                              int ExpectedErrno, unsigned long ExpectedDosErrno,
                              unsigned ExpectedHandlerCalls)
{
    int Descriptor;

    ResetState();
    Descriptor = _sopen(Path, Flags, Share, _S_IREAD | _S_IWRITE);
    ok(Descriptor == -1, "%s returned %d, expected -1\n", Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
    CloseDescriptor(Descriptor);
}

static void WideSharedOpenFailure(const char *Label, const wchar_t *Path, int Flags, int Share,
                                  int ExpectedErrno, unsigned long ExpectedDosErrno,
                                  unsigned ExpectedHandlerCalls)
{
    int Descriptor;

    ResetState();
    Descriptor = _wsopen(Path, Flags, Share, 0);
    ok(Descriptor == -1, "%s returned %d, expected -1\n", Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
    CloseDescriptor(Descriptor);
}

static void OpenSizeCase(const char *Label, int Flags, long ExpectedSize)
{
    const char *Path = "lo-open-size.tmp";
    int Descriptor;

    SeedFile(Path, "abc");
    ResetState();
    Descriptor = _open(Path, Flags | _O_BINARY, _S_IREAD | _S_IWRITE);
    ok(Descriptor >= 0, "%s returned %d\n", Label, Descriptor);
    CheckState(Label, 7, 7, 0);
    ok(FileSize(Path) == ExpectedSize, "%s size is %ld, expected %ld\n",
       Label, FileSize(Path), ExpectedSize);
    if (Descriptor >= 0)
        ok(_tell(Descriptor) == 0, "%s initial position is %ld, expected 0\n",
           Label, _tell(Descriptor));
    CloseDescriptor(Descriptor);
    DeleteFileA(Path);
}

static void ShareCase(const char *Label, int FirstFlags, int FirstShare,
                      int SecondFlags, int ExpectSuccess)
{
    const char *Path = "lo-open-share.tmp";
    int First;
    int Second;

    SeedFile(Path, "abcd");
    First = _sopen(Path, FirstFlags | _O_BINARY, FirstShare, _S_IREAD | _S_IWRITE);
    ok(First >= 0, "%s first open returned %d\n", Label, First);
    ResetState();
    Second = _sopen(Path, SecondFlags | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE);
    if (ExpectSuccess)
    {
        ok(Second >= 0, "%s second open returned %d\n", Label, Second);
        CheckState(Label, 7, 7, 0);
    }
    else
    {
        ok(Second == -1, "%s second open returned %d, expected -1\n", Label, Second);
        CheckState(Label, EACCES, ERROR_SHARING_VIOLATION, 0);
    }
    CloseDescriptor(Second);
    CloseDescriptor(First);
    DeleteFileA(Path);
}

static void TestValidation(void)
{
    OpenFailure("_open rejects a null path", NULL, _O_RDONLY, 0, EINVAL, 7, 1);
    WideOpenFailure("_wopen rejects a null path", NULL, _O_RDONLY, EINVAL, 7, 1);
    SharedOpenFailure("_sopen rejects a null path", NULL, _O_RDONLY, _SH_DENYNO, EINVAL, 7, 1);
    WideSharedOpenFailure("_wsopen rejects a null path", NULL, _O_RDONLY, _SH_DENYNO, EINVAL, 7, 1);

    OpenFailure("_open rejects an empty path", "", _O_RDONLY, 0, ENOENT, ERROR_PATH_NOT_FOUND, 0);
    WideOpenFailure("_wopen rejects an empty path", L"", _O_RDONLY, ENOENT, ERROR_PATH_NOT_FOUND, 0);
    SharedOpenFailure("_sopen rejects an empty path", "", _O_RDONLY, _SH_DENYNO, ENOENT, ERROR_PATH_NOT_FOUND, 0);
    OpenFailure("_open reports a missing file", "lo-open-missing.tmp", _O_RDONLY, 0,
                ENOENT, ERROR_FILE_NOT_FOUND, 0);

    SeedFile("lo-open-valid.tmp", "abcd");
    OpenFailure("_open rejects combined write and read-write access", "lo-open-valid.tmp",
                _O_WRONLY | _O_RDWR, 0, EACCES, ERROR_ACCESS_DENIED, 1);
    SharedOpenFailure("_sopen rejects legacy compatibility sharing", "lo-open-valid.tmp",
                      _O_RDONLY, 0, EINVAL, 0, 1);
    SharedOpenFailure("_sopen rejects sharing mode one", "lo-open-valid.tmp",
                      _O_RDONLY, 1, EINVAL, 0, 1);
    DeleteFileA("lo-open-valid.tmp");
}

static void TestOpenModes(void)
{
    int Descriptor;

    OpenSizeCase("_open opens an existing file", _O_RDONLY, 3);
    OpenSizeCase("_open ignores exclusive without create", _O_RDONLY | _O_EXCL, 3);
    OpenSizeCase("_open create keeps an existing file", _O_CREAT | _O_RDWR, 3);
    OpenSizeCase("_open truncates an existing file", _O_TRUNC | _O_RDWR, 0);
    OpenSizeCase("_open create-truncate truncates", _O_CREAT | _O_TRUNC | _O_RDWR, 0);

    SeedFile("lo-open-truncfail.tmp", "abc");
    OpenFailure("_open read-only truncate fails", "lo-open-truncfail.tmp",
                _O_TRUNC | _O_RDONLY, 0, EINVAL, ERROR_INVALID_PARAMETER, 0);
    ok(FileSize("lo-open-truncfail.tmp") == 3, "read-only truncate changed the file\n");
    DeleteFileA("lo-open-truncfail.tmp");

    DeleteFileA("lo-open-exclusive.tmp");
    ResetState();
    Descriptor = _open("lo-open-exclusive.tmp", _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                       _S_IREAD | _S_IWRITE);
    ok(Descriptor >= 0, "exclusive create returned %d\n", Descriptor);
    CheckState("exclusive create", 7, 7, 0);
    CloseDescriptor(Descriptor);
    OpenFailure("exclusive create rejects an existing file", "lo-open-exclusive.tmp",
                _O_CREAT | _O_EXCL | _O_WRONLY, _S_IREAD | _S_IWRITE,
                EEXIST, ERROR_FILE_EXISTS, 0);
    DeleteFileA("lo-open-exclusive.tmp");

    DeleteFileA("lo-open-highflag.tmp");
    SeedFile("lo-open-highflag.tmp", "abc");
    ResetState();
    Descriptor = _open("lo-open-highflag.tmp", _O_RDONLY | _O_BINARY | 0x02000000, 0);
    ok(Descriptor >= 0, "unknown high open flag returned %d\n", Descriptor);
    CheckState("unknown high open flag", 7, 7, 0);
    CloseDescriptor(Descriptor);
    DeleteFileA("lo-open-highflag.tmp");

    DeleteFileA("lo-open-badpmode.tmp");
    ResetState();
    Descriptor = _open("lo-open-badpmode.tmp", _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                       _S_IWRITE | 0x2000);
    ok(Descriptor >= 0, "non-secure invalid pmode returned %d\n", Descriptor);
    CheckState("non-secure invalid pmode", 7, 7, 0);
    CloseDescriptor(Descriptor);
    DeleteFileA("lo-open-badpmode.tmp");
}

static void TestWideAndSharedOpen(void)
{
    int Descriptor;

    SeedFile("lo-open-wide.tmp", "abcd");

    ResetState();
    Descriptor = _wopen(L"lo-open-wide.tmp", _O_RDONLY | _O_BINARY, 0);
    ok(Descriptor >= 0, "_wopen existing returned %d\n", Descriptor);
    CheckState("_wopen existing", 7, 7, 0);
    CloseDescriptor(Descriptor);

    ResetState();
    Descriptor = _sopen("lo-open-wide.tmp", _O_RDONLY | _O_BINARY, _SH_DENYNO, 0);
    ok(Descriptor >= 0, "_sopen existing returned %d\n", Descriptor);
    CheckState("_sopen existing", 7, 7, 0);
    CloseDescriptor(Descriptor);

    ResetState();
    Descriptor = _wsopen(L"lo-open-wide.tmp", _O_RDONLY | _O_BINARY, _SH_DENYNO, 0);
    ok(Descriptor >= 0, "_wsopen existing returned %d\n", Descriptor);
    CheckState("_wsopen existing", 7, 7, 0);
    CloseDescriptor(Descriptor);

    DeleteFileA("lo-open-wide.tmp");
}


static void DispatchFailure(const char *Label, int Wide, const char *PathA,
                            const wchar_t *PathW, int Pmode, int Secure,
                            int ExpectedErrno, unsigned long ExpectedDosErrno,
                            unsigned ExpectedHandlerCalls)
{
    int Descriptor = 1357;
    errno_t Result;

    ResetState();
    if (Wide)
        Result = _wsopen_dispatch(PathW, _O_RDONLY | _O_BINARY, _SH_DENYNO,
                                  Pmode, &Descriptor, Secure);
    else
        Result = _sopen_dispatch(PathA, _O_RDONLY | _O_BINARY, _SH_DENYNO,
                                 Pmode, &Descriptor, Secure);
    ok(Result == ExpectedErrno, "%s returned %d, expected %d\n",
       Label, Result, ExpectedErrno);
    ok(Descriptor == -1, "%s output descriptor is %d, expected -1\n",
       Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

static void DispatchNullOutput(const char *Label, int Wide)
{
    errno_t Result;

    ResetState();
    if (Wide)
        Result = _wsopen_dispatch(L"lo-dispatch-null.tmp", _O_RDONLY | _O_BINARY,
                                  _SH_DENYNO, 0, NULL, 0);
    else
        Result = _sopen_dispatch("lo-dispatch-null.tmp", _O_RDONLY | _O_BINARY,
                                 _SH_DENYNO, 0, NULL, 0);
    ok(Result == EINVAL, "%s returned %d, expected %d\n", Label, Result, EINVAL);
    CheckState(Label, EINVAL, 7, 1);
}

static void DispatchCreateCase(const char *Label, int Wide, int Pmode, int Secure)
{
    const char *Path = Wide ? "lo-dispatch-wide.tmp" : "lo-dispatch-narrow.tmp";
    int Descriptor = 1357;
    errno_t Result;

    DeleteFileA(Path);
    ResetState();
    if (Wide)
        Result = _wsopen_dispatch(L"lo-dispatch-wide.tmp",
                                  _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                                  _SH_DENYNO, Pmode, &Descriptor, Secure);
    else
        Result = _sopen_dispatch("lo-dispatch-narrow.tmp",
                                 _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                                 _SH_DENYNO, Pmode, &Descriptor, Secure);
    ok(Result == 0, "%s returned %d, expected 0\n", Label, Result);
    ok(Descriptor >= 0, "%s output descriptor is %d\n", Label, Descriptor);
    CheckState(Label, 7, 7, 0);
    CloseDescriptor(Descriptor);
    DeleteFileA(Path);
}

static void TestDispatch(void)
{
    DispatchNullOutput("_sopen_dispatch rejects a null output", 0);
    DispatchNullOutput("_wsopen_dispatch rejects a null output", 1);
    DispatchFailure("_sopen_dispatch rejects a null path", 0, NULL, NULL, 0, 0,
                    EINVAL, 7, 1);
    DispatchFailure("_wsopen_dispatch rejects a null path", 1, NULL, NULL, 0, 0,
                    EINVAL, 7, 1);
    DispatchFailure("secure _sopen_dispatch rejects invalid pmode", 0,
                    "lo-dispatch-unused.tmp", NULL, _S_IWRITE | 0x2000, 1,
                    EINVAL, 7, 1);
    DispatchFailure("secure _wsopen_dispatch rejects invalid pmode", 1,
                    NULL, L"lo-dispatch-unused.tmp", _S_IWRITE | 0x2000, 1,
                    EINVAL, 7, 1);
    DispatchCreateCase("nonsecure _sopen_dispatch accepts invalid pmode", 0,
                       _S_IWRITE | 0x2000, 0);
    DispatchCreateCase("nonsecure _wsopen_dispatch accepts invalid pmode", 1,
                       _S_IWRITE | 0x2000, 0);
    DispatchCreateCase("secure _sopen_dispatch accepts valid pmode", 0,
                       _S_IREAD | _S_IWRITE, 1);
    DispatchCreateCase("secure _wsopen_dispatch accepts valid pmode", 1,
                       _S_IREAD | _S_IWRITE, 1);
}

static void TestSharing(void)
{
    ShareCase("deny-read-write blocks read", _O_RDWR, _SH_DENYRW, _O_RDONLY, 0);
    ShareCase("deny-read-write blocks write", _O_RDWR, _SH_DENYRW, _O_WRONLY, 0);
    ShareCase("deny-write allows read", _O_RDWR, _SH_DENYWR, _O_RDONLY, 1);
    ShareCase("deny-write blocks write", _O_RDWR, _SH_DENYWR, _O_WRONLY, 0);
    ShareCase("deny-read blocks read", _O_RDWR, _SH_DENYRD, _O_RDONLY, 0);
    ShareCase("deny-read allows write", _O_RDWR, _SH_DENYRD, _O_WRONLY, 1);
    ShareCase("deny-none allows read", _O_RDWR, _SH_DENYNO, _O_RDONLY, 1);
    ShareCase("deny-none allows write", _O_RDWR, _SH_DENYNO, _O_WRONLY, 1);
    ShareCase("secure read allows read", _O_RDONLY, _SH_SECURE, _O_RDONLY, 1);
    ShareCase("secure read blocks write", _O_RDONLY, _SH_SECURE, _O_WRONLY, 0);
    ShareCase("secure write blocks read", _O_WRONLY, _SH_SECURE, _O_RDONLY, 0);
}

static void TestAppendInitialPosition(void)
{
    const char *Path = "lo-open-append.tmp";
    int Descriptor;

    SeedFile(Path, "abc");
    ResetState();
    Descriptor = _open(Path, _O_WRONLY | _O_APPEND | _O_BINARY, 0);
    ok(Descriptor >= 0, "append open returned %d\n", Descriptor);
    CheckState("append open", 7, 7, 0);
    if (Descriptor >= 0)
    {
        ok(_tell(Descriptor) == 0, "append initial position is %ld, expected 0\n",
           _tell(Descriptor));
        int Result = _write(Descriptor, "X", 1);
        ok(Result == 1, "append write returned %d, expected 1\n", Result);
        ok(_tell(Descriptor) == 4, "append final position is %ld, expected 4\n",
           _tell(Descriptor));
    }
    CloseDescriptor(Descriptor);
    ok(FileBytesEqual(Path, "abcX", 4), "append file bytes differ\n");
    DeleteFileA(Path);
}

static void RunLowioOpen(void)
{
    _set_invalid_parameter_handler(InvalidHandler);
    TestValidation();
    TestOpenModes();
    TestWideAndSharedOpen();
    TestDispatch();
    TestSharing();
    TestAppendInitialPosition();
    _set_invalid_parameter_handler(NULL);
}

START_TEST(lowio_open)
{
    char OriginalDirectory[MAX_PATH];
    _invalid_parameter_handler OldHandler;

    if (!StartLowioWorkDir(OriginalDirectory, ARRAYSIZE(OriginalDirectory)))
    {
        ok(0, "failed to create the lowio test directory\n");
        return;
    }
    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    RunLowioOpen();
    _set_invalid_parameter_handler(OldHandler);
    EndLowioWorkDir(OriginalDirectory);
}
