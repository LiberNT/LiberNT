/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow file search enumeration and validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "filesearch_testlib.h"

static void
CheckFirstFailure(const char *Label, const char *Pattern, struct _finddata32_t *Data,
                  int ExpectedErrno, unsigned ExpectedHandlers)
{
    intptr_t Handle;

    FileSearchReset();
    Handle = _findfirst32(Pattern, Data);
    ok(Handle == -1, "%s handle is valid\n", Label);
    ok(errno == ExpectedErrno, "%s errno %d expected %d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(FileSearchHandlerCalls == ExpectedHandlers, "%s handlers %u expected %u\n",
       Label, FileSearchHandlerCalls, ExpectedHandlers);
}

static void
CheckSingle(const char *Label, const char *Pattern, const char *ExpectedName)
{
    struct _finddata32_t Data;
    intptr_t Handle;
    int CloseResult;

    FileSearchReset();
    Handle = _findfirst32(Pattern, &Data);
    ok(Handle != -1, "%s handle invalid\n", Label);
    ok(errno == 7, "%s errno %d\n", Label, errno);
    ok((unsigned long)_doserrno == 0, "%s doserrno %lu\n", Label, (unsigned long)_doserrno);
    ok(FileSearchHandlerCalls == 0, "%s handlers %u\n", Label, FileSearchHandlerCalls);
    if (Handle == -1)
        return;
    ok(!strcmp(Data.name, ExpectedName), "%s name %s expected %s\n", Label, Data.name, ExpectedName);
    CloseResult = _findclose(Handle);
    ok(CloseResult == 0, "%s close result %d\n", Label, CloseResult);
    ok(errno == 7, "%s close errno %d\n", Label, errno);
}

static void
CheckAlpha32(const char *Label, const struct _finddata32_t *Data)
{
    long long ExpectedAccess = FileSearchExpectedAccessTime();

    ok(Data->attrib == _A_ARCH, "%s alpha attrib %x\n", Label, Data->attrib);
    ok(Data->size == 3, "%s alpha size %lu\n", Label, (unsigned long)Data->size);
    ok(Data->time_create == FS_CREATE_TIME, "%s alpha create %ld expected %ld\n",
       Label, (long)Data->time_create, (long)FS_CREATE_TIME);
    ok(Data->time_access == ExpectedAccess, "%s alpha access %ld expected %ld\n",
       Label, (long)Data->time_access, (long)ExpectedAccess);
    ok(Data->time_write == FileSearchExpectedWriteTime(), "%s alpha write %ld expected %ld\n",
       Label, (long)Data->time_write, (long)FileSearchExpectedWriteTime());
}

static void
CheckEntry32(const struct _finddata32_t *Data, int Index)
{
    switch (Index)
    {
    case 0:
    case 1:
    case 4:
        ok(Data->attrib == _A_SUBDIR, "%s attrib %x expected subdir\n", Data->name, Data->attrib);
        ok(Data->size == 0, "%s size %lu\n", Data->name, (unsigned long)Data->size);
        break;
    case 2:
        CheckAlpha32("enum", Data);
        break;
    case 3:
        ok(Data->attrib == _A_ARCH, "beta attrib %x\n", Data->attrib);
        ok(Data->size == 0, "beta size %lu\n", (unsigned long)Data->size);
        break;
    case 5:
        ok(Data->attrib == _A_HIDDEN, "hidden attrib %x\n", Data->attrib);
        ok(Data->size == 1, "hidden size %lu\n", (unsigned long)Data->size);
        break;
    case 6:
        ok(Data->attrib == _A_RDONLY, "readonly attrib %x\n", Data->attrib);
        ok(Data->size == 1, "readonly size %lu\n", (unsigned long)Data->size);
        break;
    default:
        ok(0, "unexpected entry %s\n", Data->name);
        break;
    }
}

static void
CheckEnumerationAll(void)
{
    struct _finddata32_t Data;
    intptr_t Handle;
    int Seen[7] = {0};
    int Count = 0;
    int Result;
    int EndErrno = 0;
    unsigned long EndDoserrno = 999;
    int CloseResult;

    FileSearchReset();
    Handle = _findfirst32("fsearch\\*", &Data);
    ok(Handle != -1, "all first handle invalid\n");
    ok(errno == 7, "all first errno %d\n", errno);
    ok(FileSearchHandlerCalls == 0, "all first handlers %u\n", FileSearchHandlerCalls);
    if (Handle == -1)
        return;

    for (;;)
    {
        int Index = FileSearchNameIndex(Data.name);
        ok(Index >= 0, "unexpected all entry %s\n", Data.name);
        if (Index >= 0)
        {
            ok(!Seen[Index], "duplicate all entry %s\n", Data.name);
            Seen[Index] = 1;
            CheckEntry32(&Data, Index);
        }
        ++Count;
        if (Count > 20)
        {
            ok(0, "all enumeration did not terminate\n");
            break;
        }
        Result = _findnext32(Handle, &Data);
        if (Result != 0)
        {
            EndErrno = errno;
            EndDoserrno = (unsigned long)_doserrno;
            break;
        }
    }

    ok(Result == -1, "all end result %d\n", Result);
    ok(EndErrno == ENOENT, "all end errno %d expected %d\n", EndErrno, ENOENT);
    ok(EndDoserrno == 0, "all end doserrno %lu\n", EndDoserrno);
    ok(Count == 7, "all count %d expected 7\n", Count);
    CloseResult = _findclose(Handle);
    ok(CloseResult == 0, "all close result %d\n", CloseResult);
    ok(errno == ENOENT, "all close errno %d expected %d\n", errno, ENOENT);
    ok(FileSearchHandlerCalls == 0, "all handlers %u\n", FileSearchHandlerCalls);
}

static void
CheckTxtEnumeration(void)
{
    struct _finddata32_t Data;
    intptr_t Handle;
    int Alpha = 0;
    int Hidden = 0;
    int ReadOnly = 0;
    int Other = 0;
    int Count = 0;
    int Result;

    FileSearchReset();
    Handle = _findfirst32("fsearch\\*.txt", &Data);
    ok(Handle != -1, "txt first handle invalid\n");
    if (Handle == -1)
        return;
    do
    {
        if (!strcmp(Data.name, "alpha.txt")) Alpha = 1;
        else if (!strcmp(Data.name, "hidden.txt")) Hidden = 1;
        else if (!strcmp(Data.name, "read.txt")) ReadOnly = 1;
        else Other = 1;
        ++Count;
        if (Count > 20)
        {
            ok(0, "txt enumeration did not terminate\n");
            break;
        }
        Result = _findnext32(Handle, &Data);
    } while (Result == 0);
    ok(Count == 3, "txt count %d expected 3\n", Count);
    ok(Alpha, "txt missing alpha\n");
    ok(Hidden, "txt missing hidden\n");
    ok(ReadOnly, "txt missing readonly\n");
    ok(!Other, "txt had unexpected entry\n");
    ok(_findclose(Handle) == 0, "txt close failed\n");
}

START_TEST(filesearch_narrow)
{
    struct _finddata32_t Data;
    intptr_t Handle;
    int SetupOk;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(FileSearchInvalidHandler);
    SetupOk = FileSearchSetup();
    ok(SetupOk, "file search fixture setup failed\n");
    if (!SetupOk)
    {
        FileSearchLeave();
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }

    CheckFirstFailure("null-pattern", NULL, &Data, EINVAL, 1);
    CheckFirstFailure("null-data", "fsearch\\*", NULL, EINVAL, 1);
    CheckFirstFailure("empty-pattern", "", &Data, ENOENT, 0);
    CheckFirstFailure("missing", "fsearch\\missing.zzz", &Data, ENOENT, 0);

    CheckSingle("exact", "fsearch\\alpha.txt", "alpha.txt");
    CheckSingle("question", "fsearch\\a?pha.txt", "alpha.txt");
    CheckSingle("case", "fsearch\\ALPHA.TXT", "alpha.txt");
    CheckEnumerationAll();
    CheckTxtEnumeration();

    FileSearchReset();
    Data.name[0] = 0;
    ok(_findnext32(-1, &Data) == -1, "bad-handle next result\n");
    ok(errno == EINVAL, "bad-handle next errno %d\n", errno);
    ok(FileSearchHandlerCalls == 1, "bad-handle next handlers %u\n", FileSearchHandlerCalls);

    FileSearchReset();
    Handle = _findfirst32("fsearch\\alpha.txt", &Data);
    ok(Handle != -1, "valid next fixture handle invalid\n");
    if (Handle != -1)
    {
        ok(_findnext32(Handle, NULL) == -1, "null-data next result\n");
        ok(errno == ENOENT, "null-data next errno %d\n", errno);
        ok(FileSearchHandlerCalls == 0, "null-data next handlers %u\n", FileSearchHandlerCalls);
        ok(_findclose(Handle) == 0, "valid next fixture close failed\n");
    }

    FileSearchReset();
    ok(_findclose(-1) == -1, "bad close result\n");
    ok(errno == EINVAL, "bad close errno %d\n", errno);
    ok(FileSearchHandlerCalls == 0, "bad close handlers %u\n", FileSearchHandlerCalls);

    FileSearchReset();
    ok(_findclose(12345) == -1, "random close result\n");
    ok(errno == EINVAL, "random close errno %d\n", errno);
    ok(FileSearchHandlerCalls == 0, "random close handlers %u\n", FileSearchHandlerCalls);

    FileSearchLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
