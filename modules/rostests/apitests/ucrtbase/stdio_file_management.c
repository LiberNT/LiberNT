/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for stdio file removal and renaming
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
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

#define CHECK_LL(label, expression, result, error_value, dos_error, handler_count) \
    do \
    { \
        long long CheckedValue; \
        int CheckedErrno; \
        unsigned long CheckedDosErrno; \
        unsigned CheckedHandlerCalls; \
        ResetState(); \
        CheckedValue = (long long)(expression); \
        CheckedErrno = errno; \
        CheckedDosErrno = (unsigned long)_doserrno; \
        CheckedHandlerCalls = HandlerCalls; \
        ok(CheckedValue == (long long)(result), \
           "%s returned %lld, expected %lld\n", \
           label, CheckedValue, (long long)(result)); \
        ok(CheckedErrno == (error_value), "%s errno is %d, expected %d\n", \
           label, CheckedErrno, (error_value)); \
        ok(CheckedDosErrno == (dos_error), "%s doserrno is %lu, expected %d\n", \
           label, CheckedDosErrno, (int)(dos_error)); \
        ok(CheckedHandlerCalls == (handler_count), \
           "%s invoked the invalid-parameter handler %u times, expected %u\n", \
           label, CheckedHandlerCalls, (unsigned)(handler_count)); \
    } while (0)

static void CheckMissing(const char *Label, const char *Name)
{
    ok(_access(Name, 0) != 0, "%s still exists\n", Label);
}

static void CheckExists(const char *Label, const char *Name)
{
    ok(_access(Name, 0) == 0, "%s is missing\n", Label);
}

static void CheckFileBytes(const char *Label,
                           const char *Name,
                           const unsigned char *Expected,
                           size_t ExpectedLength)
{
    unsigned char Actual[16];
    HANDLE File;
    DWORD Length = 0;

    memset(Actual, 0, sizeof(Actual));
    File = CreateFileA(Name, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok((ULONG_PTR)File != (ULONG_PTR)-1, "%s could not be opened\n", Label);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return;
    ok(ReadFile(File, Actual, sizeof(Actual), &Length, NULL) != FALSE,
       "%s could not be read\n", Label);
    CloseHandle(File);
    ok(Length == (DWORD)ExpectedLength, "%s is %lu bytes, expected %u\n",
       Label, (unsigned long)Length, (unsigned)ExpectedLength);
    ok(memcmp(Actual, Expected, ExpectedLength) == 0, "%s bytes differ\n", Label);
}

static void SeedFile(const char *Name, const char *Text)
{
    FILE *Stream = fopen(Name, "wb");

    ok(Stream != NULL, "failed to seed %s\n", Name);
    if (!Stream)
        return;
    fwrite(Text, 1, strlen(Text), Stream);
    fclose(Stream);
}

static void RemoveTestFiles(void)
{
    _unlink("stdio-manage-a.tmp");
    _unlink("stdio-manage-b.tmp");
    _unlink("stdio-manage-c.tmp");
    RemoveDirectoryA("stdio-manage-dir");
    RemoveDirectoryA("stdio-manage-dir2");
}

static void TestRemove(void)
{
    FILE *OpenStream;

    RemoveTestFiles();
    CHECK_LL("remove reports a null path", remove(NULL), -1, ENOENT, 3, 0);
    CHECK_LL("remove reports an empty path", remove(""), -1, ENOENT, 3, 0);
    CHECK_LL("remove reports a missing file", remove("stdio-manage-a.tmp"), -1, ENOENT, 2, 0);
    CHECK_LL("remove reports a missing directory", remove("no-such-directory\\stdio-manage-a.tmp"),
             -1, ENOENT, 3, 0);

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("remove deletes a file", remove("stdio-manage-a.tmp"), 0, 7, 7, 0);
    CheckMissing("removed file", "stdio-manage-a.tmp");

    ok(CreateDirectoryA("stdio-manage-dir", NULL) != FALSE, "failed to create the remove test directory\n");
    CHECK_LL("remove rejects a directory", remove("stdio-manage-dir"), -1, EACCES, 5, 0);
    CheckExists("directory after remove failure", "stdio-manage-dir");
    RemoveDirectoryA("stdio-manage-dir");

    SeedFile("stdio-manage-a.tmp", "abc");
    OpenStream = fopen("stdio-manage-a.tmp", "r");
    ok(OpenStream != NULL, "failed to open the remove sharing test file\n");
    if (OpenStream)
    {
        CHECK_LL("remove rejects an open file", remove("stdio-manage-a.tmp"), -1, EACCES, 32, 0);
        CheckExists("open file after remove failure", "stdio-manage-a.tmp");
        fclose(OpenStream);
    }
    remove("stdio-manage-a.tmp");

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("_wremove deletes a file", _wremove(L"stdio-manage-a.tmp"), 0, 7, 7, 0);
    CheckMissing("wide-removed file", "stdio-manage-a.tmp");
    CHECK_LL("_wremove reports a null path", _wremove(NULL), -1, ENOENT, 3, 0);
    CHECK_LL("_wremove reports a missing file", _wremove(L"stdio-manage-a.tmp"), -1, ENOENT, 2, 0);

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("_unlink deletes a file", _unlink("stdio-manage-a.tmp"), 0, 7, 7, 0);
    CheckMissing("unlinked file", "stdio-manage-a.tmp");
    CHECK_LL("_unlink reports a missing file", _unlink("stdio-manage-a.tmp"), -1, ENOENT, 2, 0);

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("_wunlink deletes a file", _wunlink(L"stdio-manage-a.tmp"), 0, 7, 7, 0);
    CheckMissing("wide-unlinked file", "stdio-manage-a.tmp");
    CHECK_LL("_wunlink reports a missing file", _wunlink(L"stdio-manage-a.tmp"), -1, ENOENT, 2, 0);
    RemoveTestFiles();
}

static void TestRename(void)
{
    static const unsigned char AbcBytes[] = { 'a', 'b', 'c' };
    static const unsigned char DefBytes[] = { 'd', 'e', 'f' };
    FILE *OpenStream;

    RemoveTestFiles();
    CHECK_LL("rename reports a null source", rename(NULL, "stdio-manage-b.tmp"), -1, ENOENT, 3, 0);

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("rename reports a null target", rename("stdio-manage-a.tmp", NULL), -1, ENOENT, 3, 0);
    CheckExists("source after null-target rename", "stdio-manage-a.tmp");
    remove("stdio-manage-a.tmp");

    CHECK_LL("rename reports an empty source", rename("", "stdio-manage-b.tmp"), -1, ENOENT, 3, 0);
    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("rename reports an empty target", rename("stdio-manage-a.tmp", ""), -1, ENOENT, 3, 0);
    CheckExists("source after empty-target rename", "stdio-manage-a.tmp");
    remove("stdio-manage-a.tmp");

    CHECK_LL("rename reports a missing source", rename("stdio-manage-a.tmp", "stdio-manage-b.tmp"),
             -1, ENOENT, 2, 0);

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("rename moves a file", rename("stdio-manage-a.tmp", "stdio-manage-b.tmp"), 0, 7, 7, 0);
    CheckMissing("rename source", "stdio-manage-a.tmp");
    CheckExists("rename target", "stdio-manage-b.tmp");
    CheckFileBytes("renamed file bytes", "stdio-manage-b.tmp", AbcBytes, sizeof(AbcBytes));
    RemoveTestFiles();

    SeedFile("stdio-manage-a.tmp", "abc");
    SeedFile("stdio-manage-b.tmp", "def");
    CHECK_LL("rename rejects an existing target", rename("stdio-manage-a.tmp", "stdio-manage-b.tmp"),
             -1, EEXIST, 183, 0);
    CheckExists("existing-target source", "stdio-manage-a.tmp");
    CheckExists("existing-target target", "stdio-manage-b.tmp");
    CheckFileBytes("existing-target bytes", "stdio-manage-b.tmp", DefBytes, sizeof(DefBytes));
    RemoveTestFiles();

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("rename accepts the same source and target", rename("stdio-manage-a.tmp", "stdio-manage-a.tmp"),
             0, 7, 7, 0);
    CheckExists("same-name file", "stdio-manage-a.tmp");
    CheckFileBytes("same-name bytes", "stdio-manage-a.tmp", AbcBytes, sizeof(AbcBytes));
    RemoveTestFiles();

    ok(CreateDirectoryA("stdio-manage-dir", NULL) != FALSE, "failed to create the rename test directory\n");
    CHECK_LL("rename moves a directory", rename("stdio-manage-dir", "stdio-manage-dir2"), 0, 7, 7, 0);
    CheckMissing("renamed directory source", "stdio-manage-dir");
    CheckExists("renamed directory target", "stdio-manage-dir2");
    RemoveDirectoryA("stdio-manage-dir2");

    SeedFile("stdio-manage-a.tmp", "abc");
    OpenStream = fopen("stdio-manage-a.tmp", "r");
    ok(OpenStream != NULL, "failed to open the rename sharing test file\n");
    if (OpenStream)
    {
        CHECK_LL("rename rejects an open file", rename("stdio-manage-a.tmp", "stdio-manage-c.tmp"),
                 -1, EACCES, 32, 0);
        CheckExists("open rename source", "stdio-manage-a.tmp");
        CheckMissing("open rename target", "stdio-manage-c.tmp");
        fclose(OpenStream);
    }
    RemoveTestFiles();

    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("_wrename moves a file", _wrename(L"stdio-manage-a.tmp", L"stdio-manage-b.tmp"), 0, 7, 7, 0);
    CheckMissing("wide rename source", "stdio-manage-a.tmp");
    CheckExists("wide rename target", "stdio-manage-b.tmp");
    CheckFileBytes("wide renamed file bytes", "stdio-manage-b.tmp", AbcBytes, sizeof(AbcBytes));
    RemoveTestFiles();

    CHECK_LL("_wrename reports a null source", _wrename(NULL, L"stdio-manage-b.tmp"), -1, ENOENT, 3, 0);
    SeedFile("stdio-manage-a.tmp", "abc");
    CHECK_LL("_wrename reports a null target", _wrename(L"stdio-manage-a.tmp", NULL), -1, ENOENT, 3, 0);
    CheckExists("source after wide null-target rename", "stdio-manage-a.tmp");
    RemoveTestFiles();
    CHECK_LL("_wrename reports a missing source", _wrename(L"stdio-manage-a.tmp", L"stdio-manage-b.tmp"),
             -1, ENOENT, 2, 0);
    RemoveTestFiles();
}

START_TEST(stdio_file_management)
{
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    TestRemove();
    TestRename();
    _set_invalid_parameter_handler(OldHandler);
}
