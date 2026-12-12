/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test file search size and time representation variants
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "filesearch_testlib.h"

static void
CheckCommon(const char *Label, unsigned int Attrib, long long Size,
            long long Create, long long Access, long long Write)
{
    long long ExpectedAccess = FileSearchExpectedAccessTime();

    ok(Attrib == _A_ARCH, "%s attrib %x\n", Label, Attrib);
    ok(Size == 3, "%s size %lld\n", Label, Size);
    ok(Create == FS_CREATE_TIME, "%s create %lld\n", Label, Create);
    ok(Access == ExpectedAccess, "%s access %lld expected %lld\n",
       Label, Access, ExpectedAccess);
    ok(Write == FileSearchExpectedWriteTime(), "%s write %lld\n", Label, Write);
}

static void
CheckNamedEntry(const char *Label, const char *Name, unsigned int Attrib,
                long long Size, long long Create, long long Access,
                long long Write)
{
    if (!strcmp(Name, "alpha.txt"))
    {
        CheckCommon(Label, Attrib, Size, Create, Access, Write);
        return;
    }

    if (!strcmp(Name, ".") || !strcmp(Name, "..") || !strcmp(Name, "dirx"))
    {
        ok(Attrib == _A_SUBDIR, "%s %s attrib %x expected subdir\n", Label, Name, Attrib);
        ok(Size == 0, "%s %s size %lld\n", Label, Name, Size);
    }
    else if (!strcmp(Name, "beta.bin"))
    {
        ok(Attrib == _A_ARCH, "%s beta attrib %x\n", Label, Attrib);
        ok(Size == 0, "%s beta size %lld\n", Label, Size);
    }
    else if (!strcmp(Name, "hidden.txt"))
    {
        ok(Attrib == _A_HIDDEN, "%s hidden attrib %x\n", Label, Attrib);
        ok(Size == 1, "%s hidden size %lld\n", Label, Size);
    }
    else if (!strcmp(Name, "read.txt"))
    {
        ok(Attrib == _A_RDONLY, "%s readonly attrib %x\n", Label, Attrib);
        ok(Size == 1, "%s readonly size %lld\n", Label, Size);
    }
    else
    {
        ok(0, "%s unexpected entry %s\n", Label, Name);
    }
}

static const char *
CopyNarrowName(const char *Input, char Output[260])
{
    (void)Output;
    return Input;
}

static const char *
CopyWideName(const wchar_t *Input, char Output[260])
{
    unsigned int i;

    for (i = 0; i < 259 && Input[i]; ++i)
        Output[i] = (char)Input[i];
    Output[i] = 0;
    return Output;
}

#define CHECK_FIRST_NARROW(Func, Data, Label) \
    do \
    { \
        intptr_t Handle; \
        FileSearchReset(); \
        Handle = Func("fsearch\\alpha.txt", &Data); \
        ok(Handle != -1, Label " first handle invalid\n"); \
        ok(errno == 7, Label " first errno %d\n", errno); \
        ok(FileSearchHandlerCalls == 0, Label " first handlers %u\n", FileSearchHandlerCalls); \
        if (Handle != -1) \
        { \
            ok(!strcmp(Data.name, "alpha.txt"), Label " first name differs\n"); \
            CheckCommon(Label, Data.attrib, (long long)Data.size, \
                        (long long)Data.time_create, (long long)Data.time_access, \
                        (long long)Data.time_write); \
            ok(_findclose(Handle) == 0, Label " first close failed\n"); \
        } \
    } while (0)

#define CHECK_FIRST_WIDE(Func, Data, Label) \
    do \
    { \
        intptr_t Handle; \
        FileSearchReset(); \
        Handle = Func(L"fsearch\\alpha.txt", &Data); \
        ok(Handle != -1, Label " first handle invalid\n"); \
        ok(errno == 7, Label " first errno %d\n", errno); \
        ok(FileSearchHandlerCalls == 0, Label " first handlers %u\n", FileSearchHandlerCalls); \
        if (Handle != -1) \
        { \
            ok(!wcscmp(Data.name, L"alpha.txt"), Label " first name differs\n"); \
            CheckCommon(Label, Data.attrib, (long long)Data.size, \
                        (long long)Data.time_create, (long long)Data.time_access, \
                        (long long)Data.time_write); \
            ok(_findclose(Handle) == 0, Label " first close failed\n"); \
        } \
    } while (0)

#define CHECK_NULL_FIRST_NARROW(Func, Data, Label) \
    do \
    { \
        intptr_t Handle; \
        FileSearchReset(); \
        Handle = Func(NULL, &Data); \
        ok(Handle == -1, Label " null first handle is valid\n"); \
        ok(errno == EINVAL, Label " null first errno %d\n", errno); \
        ok(FileSearchHandlerCalls == 1, Label " null first handlers %u\n", FileSearchHandlerCalls); \
        if (Handle != -1) \
            _findclose(Handle); \
    } while (0)

#define CHECK_NULL_FIRST_WIDE(Func, Data, Label) \
    do \
    { \
        intptr_t Handle; \
        FileSearchReset(); \
        Handle = Func(NULL, &Data); \
        ok(Handle == -1, Label " null first handle is valid\n"); \
        ok(errno == EINVAL, Label " null first errno %d\n", errno); \
        ok(FileSearchHandlerCalls == 1, Label " null first handlers %u\n", FileSearchHandlerCalls); \
        if (Handle != -1) \
            _findclose(Handle); \
    } while (0)

#define CHECK_BAD_NEXT(Func, Data, Label) \
    do \
    { \
        int Result; \
        FileSearchReset(); \
        Result = Func(-1, &Data); \
        ok(Result == -1, Label " bad next result %d\n", Result); \
        ok(errno == EINVAL, Label " bad next errno %d\n", errno); \
        ok(FileSearchHandlerCalls == 1, Label " bad next handlers %u\n", FileSearchHandlerCalls); \
    } while (0)

#define CHECK_ENUMERATION(First, Next, Data, Label, Pattern, NameFunc) \
    do \
    { \
        intptr_t Handle; \
        int Seen[7] = {0}; \
        int Count = 0; \
        int Result = 0; \
        int EndErrno = 0; \
        FileSearchReset(); \
        Handle = First(Pattern, &Data); \
        ok(Handle != -1, Label " enumeration handle invalid\n"); \
        ok(errno == 7, Label " enumeration errno %d\n", errno); \
        ok(FileSearchHandlerCalls == 0, Label " enumeration handlers %u\n", FileSearchHandlerCalls); \
        if (Handle != -1) \
        { \
            for (;;) \
            { \
                char Narrow[260]; \
                const char *Name = NameFunc(Data.name, Narrow); \
                int Index = FileSearchNameIndex(Name); \
                ok(Index >= 0, Label " unexpected entry %s\n", Name); \
                if (Index >= 0) \
                { \
                    ok(!Seen[Index], Label " duplicate entry %s\n", Name); \
                    Seen[Index] = 1; \
                } \
                CheckNamedEntry(Label, Name, Data.attrib, (long long)Data.size, \
                                (long long)Data.time_create, (long long)Data.time_access, \
                                (long long)Data.time_write); \
                ++Count; \
                if (Count > 20) \
                { \
                    ok(0, Label " enumeration did not terminate\n"); \
                    break; \
                } \
                Result = Next(Handle, &Data); \
                if (Result != 0) \
                { \
                    EndErrno = errno; \
                    break; \
                } \
            } \
            ok(Result == -1, Label " end result %d\n", Result); \
            ok(EndErrno == ENOENT, Label " end errno %d expected %d\n", EndErrno, ENOENT); \
            ok(Count == 7, Label " count %d expected 7\n", Count); \
            ok(_findclose(Handle) == 0, Label " enumeration close failed\n"); \
        } \
    } while (0)

START_TEST(filesearch_variants)
{
    struct _finddata32_t F32;
    struct _finddata32i64_t F32I64;
    struct _finddata64i32_t F64I32;
    struct __finddata64_t F64;
    struct _wfinddata32_t W32;
    struct _wfinddata32i64_t W32I64;
    struct _wfinddata64i32_t W64I32;
    struct _wfinddata64_t W64;
    int SetupOk;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(FileSearchInvalidHandler);
    SetupOk = FileSearchSetup();
    ok(SetupOk, "variant fixture setup failed\n");
    if (!SetupOk)
    {
        FileSearchLeave();
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }

    CHECK_FIRST_NARROW(_findfirst32, F32, "time32");
    CHECK_FIRST_NARROW(_findfirst32i64, F32I64, "time32-size64");
    CHECK_FIRST_NARROW(_findfirst64i32, F64I32, "time64-size32");
    CHECK_FIRST_NARROW(_findfirst64, F64, "time64-size64");
    CHECK_FIRST_WIDE(_wfindfirst32, W32, "wide-time32");
    CHECK_FIRST_WIDE(_wfindfirst32i64, W32I64, "wide-time32-size64");
    CHECK_FIRST_WIDE(_wfindfirst64i32, W64I32, "wide-time64-size32");
    CHECK_FIRST_WIDE(_wfindfirst64, W64, "wide-time64-size64");

    CHECK_NULL_FIRST_NARROW(_findfirst32, F32, "time32");
    CHECK_NULL_FIRST_NARROW(_findfirst32i64, F32I64, "time32-size64");
    CHECK_NULL_FIRST_NARROW(_findfirst64i32, F64I32, "time64-size32");
    CHECK_NULL_FIRST_NARROW(_findfirst64, F64, "time64-size64");
    CHECK_NULL_FIRST_WIDE(_wfindfirst32, W32, "wide-time32");
    CHECK_NULL_FIRST_WIDE(_wfindfirst32i64, W32I64, "wide-time32-size64");
    CHECK_NULL_FIRST_WIDE(_wfindfirst64i32, W64I32, "wide-time64-size32");
    CHECK_NULL_FIRST_WIDE(_wfindfirst64, W64, "wide-time64-size64");

    CHECK_BAD_NEXT(_findnext32, F32, "time32");
    CHECK_BAD_NEXT(_findnext32i64, F32I64, "time32-size64");
    CHECK_BAD_NEXT(_findnext64i32, F64I32, "time64-size32");
    CHECK_BAD_NEXT(_findnext64, F64, "time64-size64");
    CHECK_BAD_NEXT(_wfindnext32, W32, "wide-time32");
    CHECK_BAD_NEXT(_wfindnext32i64, W32I64, "wide-time32-size64");
    CHECK_BAD_NEXT(_wfindnext64i32, W64I32, "wide-time64-size32");
    CHECK_BAD_NEXT(_wfindnext64, W64, "wide-time64-size64");

    CHECK_ENUMERATION(_findfirst32, _findnext32, F32, "time32",
                      "fsearch\\*", CopyNarrowName);
    CHECK_ENUMERATION(_findfirst32i64, _findnext32i64, F32I64, "time32-size64",
                      "fsearch\\*", CopyNarrowName);
    CHECK_ENUMERATION(_findfirst64i32, _findnext64i32, F64I32, "time64-size32",
                      "fsearch\\*", CopyNarrowName);
    CHECK_ENUMERATION(_findfirst64, _findnext64, F64, "time64-size64",
                      "fsearch\\*", CopyNarrowName);
    CHECK_ENUMERATION(_wfindfirst32, _wfindnext32, W32, "wide-time32",
                      L"fsearch\\*", CopyWideName);
    CHECK_ENUMERATION(_wfindfirst32i64, _wfindnext32i64, W32I64, "wide-time32-size64",
                      L"fsearch\\*", CopyWideName);
    CHECK_ENUMERATION(_wfindfirst64i32, _wfindnext64i32, W64I32, "wide-time64-size32",
                      L"fsearch\\*", CopyWideName);
    CHECK_ENUMERATION(_wfindfirst64, _wfindnext64, W64, "wide-time64-size64",
                      L"fsearch\\*", CopyWideName);

    FileSearchLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
