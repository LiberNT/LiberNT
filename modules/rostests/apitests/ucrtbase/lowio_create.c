/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for lowio narrow and wide file creation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <errno.h>
#include <io.h>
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

static void ResetState(void)
{
    errno = 7;
    _doserrno = 7;
    HandlerCalls = 0;
}

static void CheckState(const char *Label, int ExpectedErrno,
                       unsigned long ExpectedDosErrno, unsigned ExpectedHandlerCalls)
{
    ok(errno == ExpectedErrno, "%s errno is %d, expected %d\n",
       Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno,
       "%s doserrno is %lu, expected %lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(HandlerCalls == ExpectedHandlerCalls,
       "%s invoked the invalid-parameter handler %u times, expected %u\n",
       Label, HandlerCalls, ExpectedHandlerCalls);
}

static int CreateNarrowChecked(const char *Label, const char *Name, int Mode)
{
    int Descriptor;

    ResetState();
    Descriptor = _creat(Name, Mode);
    ok(Descriptor >= 0, "%s returned %d\n", Label, Descriptor);
    CheckState(Label, EINVAL, ERROR_NEGATIVE_SEEK, 0);
    return Descriptor;
}

static int CreateWideChecked(const char *Label, const wchar_t *Name, int Mode)
{
    int Descriptor;

    ResetState();
    Descriptor = _wcreat(Name, Mode);
    ok(Descriptor >= 0, "%s returned %d\n", Label, Descriptor);
    CheckState(Label, EINVAL, ERROR_NEGATIVE_SEEK, 0);
    return Descriptor;
}

static void CreateNarrowFailure(const char *Label, const char *Name, int Mode,
                                int ExpectedErrno, unsigned long ExpectedDosErrno,
                                unsigned ExpectedHandlerCalls)
{
    int Descriptor;

    ResetState();
    Descriptor = _creat(Name, Mode);
    ok(Descriptor == -1, "%s returned %d, expected -1\n", Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
    if (Descriptor >= 0)
        _close(Descriptor);
}

static void CreateWideFailure(const char *Label, const wchar_t *Name, int Mode,
                              int ExpectedErrno, unsigned long ExpectedDosErrno,
                              unsigned ExpectedHandlerCalls)
{
    int Descriptor;

    ResetState();
    Descriptor = _wcreat(Name, Mode);
    ok(Descriptor == -1, "%s returned %d, expected -1\n", Label, Descriptor);
    CheckState(Label, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
    if (Descriptor >= 0)
        _close(Descriptor);
}

static void CloseChecked(const char *Label, int Descriptor)
{
    int Result;

    ResetState();
    Result = _close(Descriptor);
    ok(Result == 0, "%s returned %d\n", Label, Result);
    CheckState(Label, 7, 7, 0);
}

static void RemoveNarrow(const char *Name)
{
    SetFileAttributesA(Name, FILE_ATTRIBUTE_NORMAL);
    DeleteFileA(Name);
}

static void RemoveWide(const wchar_t *Name)
{
    SetFileAttributesW(Name, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Name);
}

static int SeedNarrow(const char *Name, const char *Text)
{
    FILE *Stream = fopen(Name, "wb");
    size_t Written;
    int CloseResult;
    int Ok = 1;

    ok(Stream != NULL, "failed to seed %s\n", Name);
    if (!Stream)
        return 0;
    Written = fwrite(Text, 1, strlen(Text), Stream);
    ok(Written == strlen(Text), "seed write of %s wrote %u of %u\n",
       Name, (unsigned)Written, (unsigned)strlen(Text));
    CloseResult = fclose(Stream);
    ok(CloseResult == 0, "seed close of %s failed %d\n", Name, CloseResult);
    if (Written != strlen(Text) || CloseResult != 0)
        Ok = 0;
    return Ok;
}

static void CheckNarrowFile(const char *Label, const char *Name,
                            const char *Expected, unsigned ExpectedLength)
{
    char Actual[32];
    HANDLE File;
    DWORD Length = 0;

    memset(Actual, 0, sizeof(Actual));
    File = CreateFileA(Name, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok((ULONG_PTR)File != (ULONG_PTR)-1, "%s could not be opened, error %lu\n",
       Label, GetLastError());
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return;
    ok(ReadFile(File, Actual, sizeof(Actual), &Length, NULL) != FALSE,
       "%s could not be read\n", Label);
    CloseHandle(File);
    ok(Length == ExpectedLength, "%s is %lu bytes, expected %u\n",
       Label, Length, ExpectedLength);
    ok(memcmp(Actual, Expected, ExpectedLength) == 0, "%s bytes differ\n", Label);
}

static void CheckWideFileLength(const char *Label, const wchar_t *Name,
                                unsigned ExpectedLength)
{
    HANDLE File;
    DWORD Length;

    File = CreateFileW(Name, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok((ULONG_PTR)File != (ULONG_PTR)-1, "%s could not be opened, error %lu\n",
       Label, GetLastError());
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return;
    Length = GetFileSize(File, NULL);
    CloseHandle(File);
    ok(Length == ExpectedLength, "%s is %lu bytes, expected %u\n",
       Label, Length, ExpectedLength);
}

static void CheckNarrowAttribute(const char *Label, const char *Name, int ExpectReadOnly)
{
    DWORD Attributes = GetFileAttributesA(Name);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "%s attributes are unavailable\n", Label);
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        ok(((Attributes & FILE_ATTRIBUTE_READONLY) != 0) == ExpectReadOnly,
           "%s attributes are 0x%lx\n", Label, Attributes);
}

static void CheckWideAttribute(const char *Label, const wchar_t *Name, int ExpectReadOnly)
{
    DWORD Attributes = GetFileAttributesW(Name);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "%s attributes are unavailable\n", Label);
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        ok(((Attributes & FILE_ATTRIBUTE_READONLY) != 0) == ExpectReadOnly,
           "%s attributes are 0x%lx\n", Label, Attributes);
}

static void TestValidation(void)
{
    CreateNarrowFailure("_creat rejects a null path", NULL, _S_IWRITE, EINVAL, 7, 1);
    CreateWideFailure("_wcreat rejects a null path", NULL, _S_IWRITE, EINVAL, 7, 1);
    CreateNarrowFailure("_creat rejects an empty path", "", _S_IWRITE, ENOENT, 3, 0);
    CreateWideFailure("_wcreat rejects an empty path", L"", _S_IWRITE, ENOENT, 3, 0);
    CreateNarrowFailure("_creat rejects permission bits outside the mask",
                        "creat-invalid.tmp", _S_IWRITE | 0x2000, EINVAL, 7, 1);
    CreateWideFailure("_wcreat rejects permission bits outside the mask",
                      L"creat-invalidw.tmp", _S_IWRITE | 0x2000, EINVAL, 7, 1);
    CreateNarrowFailure("_creat reports a missing parent",
                        "creat-missing-parent\\file.tmp", _S_IWRITE, ENOENT, 3, 0);
    CreateWideFailure("_wcreat reports a missing parent",
                      L"creat-missing-parent\\file.tmp", _S_IWRITE, ENOENT, 3, 0);
}

static void TestNewFileAndAccess(void)
{
    static const char One[] = "x";
    char Character = 0;
    int Descriptor;
    long Position;
    int Count;

    RemoveNarrow("creat-new.tmp");
    Descriptor = CreateNarrowChecked("_creat creates a narrow file", "creat-new.tmp", _S_IWRITE);
    if (Descriptor >= 0)
    {
        ResetState();
        Count = _write(Descriptor, "x", 1);
        ok(Count == 1, "write after create returned %d\n", Count);
        CheckState("write after create", 7, 7, 0);
        CloseChecked("close after create", Descriptor);
    }
    CheckNarrowFile("created narrow file", "creat-new.tmp", One, 1);
    CheckNarrowAttribute("created narrow file", "creat-new.tmp", 0);
    RemoveNarrow("creat-new.tmp");

    RemoveNarrow("creat-readwrite.tmp");
    Descriptor = CreateNarrowChecked("_creat opens a file read/write", "creat-readwrite.tmp", _S_IWRITE);
    if (Descriptor >= 0)
    {
        Count = _write(Descriptor, "q", 1);
        ok(Count == 1, "write before reread returned %d\n", Count);
        ResetState();
        Position = _lseek(Descriptor, 0, SEEK_SET);
        ok(Position == 0, "seek before reread returned %ld\n", Position);
        CheckState("seek before reread", 7, 7, 0);
        ResetState();
        Count = _read(Descriptor, &Character, 1);
        ok(Count == 1, "read through a created descriptor returned %d\n", Count);
        CheckState("read through a created descriptor", 7, 7, 0);
        ok(Character == 'q', "read through a created descriptor returned 0x%02x\n",
           (unsigned char)Character);
        CloseChecked("close after reread", Descriptor);
    }
    RemoveNarrow("creat-readwrite.tmp");
}

static void TestTruncationAndSharing(void)
{
    int Descriptor;
    HANDLE Second;

    RemoveNarrow("creat-truncate.tmp");
    if (SeedNarrow("creat-truncate.tmp", "abcdef"))
    {
        Descriptor = CreateNarrowChecked("_creat truncates an existing file", "creat-truncate.tmp", _S_IWRITE);
        if (Descriptor >= 0)
        {
            Second = CreateFileA("creat-truncate.tmp", GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            ok((ULONG_PTR)Second != (ULONG_PTR)-1,
               "shared reopen failed with error %lu\n", GetLastError());
            if ((ULONG_PTR)Second != (ULONG_PTR)-1)
                CloseHandle(Second);
            CloseChecked("close after truncation", Descriptor);
        }
        CheckNarrowFile("truncated file", "creat-truncate.tmp", "", 0);
    }
    else
    {
        skip("truncation scenario unseeded\n");
    }
    RemoveNarrow("creat-truncate.tmp");
}

static void TestPermissions(void)
{
    int Descriptor;

    RemoveNarrow("creat-writeonly.tmp");
    Descriptor = CreateNarrowChecked("_creat honors write permission", "creat-writeonly.tmp", _S_IWRITE);
    if (Descriptor >= 0)
        CloseChecked("close write-permission file", Descriptor);
    CheckNarrowAttribute("write-permission file", "creat-writeonly.tmp", 0);
    RemoveNarrow("creat-writeonly.tmp");

    RemoveNarrow("creat-readonly.tmp");
    Descriptor = CreateNarrowChecked("_creat honors read-only permission", "creat-readonly.tmp", _S_IREAD);
    if (Descriptor >= 0)
        CloseChecked("close read-only file", Descriptor);
    CheckNarrowAttribute("read-only file", "creat-readonly.tmp", 1);

    CreateNarrowFailure("_creat cannot recreate a read-only file",
                        "creat-readonly.tmp", _S_IWRITE, EACCES, 5, 0);
    RemoveNarrow("creat-readonly.tmp");

    RemoveNarrow("creat-zero-mode.tmp");
    Descriptor = CreateNarrowChecked("_creat accepts a zero permission mode", "creat-zero-mode.tmp", 0);
    if (Descriptor >= 0)
        CloseChecked("close zero-mode file", Descriptor);
    CheckNarrowAttribute("zero-mode file", "creat-zero-mode.tmp", 1);
    RemoveNarrow("creat-zero-mode.tmp");

    RemoveNarrow("creat-existing-mode.tmp");
    if (SeedNarrow("creat-existing-mode.tmp", "abcd"))
    {
        Descriptor = CreateNarrowChecked("_creat ignores mode for an existing writable file",
                                         "creat-existing-mode.tmp", _S_IREAD);
        if (Descriptor >= 0)
            CloseChecked("close existing-mode file", Descriptor);
        CheckNarrowAttribute("existing-mode file", "creat-existing-mode.tmp", 1);
        CheckNarrowFile("existing-mode truncation", "creat-existing-mode.tmp", "", 0);
    }
    else
    {
        skip("existing-mode scenario unseeded\n");
    }
    RemoveNarrow("creat-existing-mode.tmp");
}

static void TestWideAndDirectory(void)
{
    int Descriptor;

    RemoveWide(L"creat-wide.tmp");
    Descriptor = CreateWideChecked("_wcreat creates a wide file", L"creat-wide.tmp", _S_IWRITE);
    if (Descriptor >= 0)
    {
        int Count = _write(Descriptor, "w", 1);
        ok(Count == 1, "write through a wide descriptor returned %d\n", Count);
        CloseChecked("close wide file", Descriptor);
    }
    CheckWideFileLength("created wide file", L"creat-wide.tmp", 1);
    CheckWideAttribute("created wide file", L"creat-wide.tmp", 0);
    RemoveWide(L"creat-wide.tmp");

    RemoveWide(L"creat-wide-readonly.tmp");
    Descriptor = CreateWideChecked("_wcreat honors read-only permission", L"creat-wide-readonly.tmp", _S_IREAD);
    if (Descriptor >= 0)
        CloseChecked("close wide read-only file", Descriptor);
    CheckWideAttribute("wide read-only file", L"creat-wide-readonly.tmp", 1);
    RemoveWide(L"creat-wide-readonly.tmp");

    RemoveDirectoryA("creat-dir");
    ok(CreateDirectoryA("creat-dir", NULL) != FALSE,
       "failed to create directory, error %lu\n", GetLastError());
    CreateNarrowFailure("_creat rejects a directory path", "creat-dir", _S_IWRITE, EACCES, 5, 0);
    CreateWideFailure("_wcreat rejects a directory path", L"creat-dir", _S_IWRITE, EACCES, 5, 0);
    RemoveDirectoryA("creat-dir");
}

START_TEST(lowio_create)
{
    _invalid_parameter_handler OldHandler;
    char Original[MAX_PATH];
    char Temp[MAX_PATH];
    char Work[MAX_PATH];
    DWORD Length;
    unsigned int Attempt;

    Length = GetCurrentDirectoryA(ARRAY_SIZE(Original), Original);
    ok(Length && Length < ARRAY_SIZE(Original), "Cannot save working directory\n");
    if (!Length || Length >= ARRAY_SIZE(Original))
        return;
    Length = GetTempPathA(ARRAY_SIZE(Temp), Temp);
    /* Reserve space for the directory name. */
    ok(Length && Length + 30 < sizeof(Temp), "Invalid temp path length %lu\n", Length);
    if (!Length || Length + 30 >= sizeof(Temp))
        return;
    for (Attempt = 0; ; ++Attempt)
    {
        snprintf(Work, sizeof(Work), "%slowiocreate-%lx-%u",
                 Temp, GetCurrentProcessId(), Attempt);
        if (CreateDirectoryA(Work, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS || Attempt == 255)
        {
            ok(0, "Cannot create a private test directory, error %lu\n", GetLastError());
            return;
        }
    }
    if (!SetCurrentDirectoryA(Work))
    {
        ok(0, "Cannot enter private test directory, error %lu\n", GetLastError());
    }
    else
    {
        OldHandler = _set_invalid_parameter_handler(InvalidHandler);
        TestValidation();
        TestNewFileAndAccess();
        TestTruncationAndSharing();
        TestPermissions();
        TestWideAndDirectory();
        _set_invalid_parameter_handler(OldHandler);
        ok(SetCurrentDirectoryA(Original), "Cannot restore working directory, error %lu\n",
           GetLastError());
    }
    ok(RemoveDirectoryA(Work), "Private test directory still contains files, error %lu\n",
       GetLastError());
}
