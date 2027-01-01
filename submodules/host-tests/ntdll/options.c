/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the options of an image and for security cookies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ntdll/start.h"

#define DEFAULT_COOKIE 0x2B992DDFA232ULL
#define GUARD 0xA5

static NTSTATUS Query(PCWSTR Name, ULONG Type, PVOID Buffer, ULONG Size, PULONG Length)
{
    NTSTATUS Status;

    *Length = 0x7777;
    Status = LdrQueryImageFileKeyOption(IMAGE_KEY, Name, Type, Buffer, Size, Length);
    HOST_CHECK_MSG(World.Blocks == 0, "%ld blocks are left", (long)World.Blocks);
    return Status;
}

static void TestOptionValues(void)
{
    static const ULONG Number = 0x12345678;
    static const ULONG64 Large = 0x1122334455667788;
    static const UCHAR Bytes[] = { 1, 2, 3, 4, 5, 6 };
    static const WCHAR Text[] = L"abc", List[] = L"a\0b\0";
    static const struct
    {
        PCWSTR Name;
        ULONG Type, Size;
        BOOLEAN NoBuffer;
        NTSTATUS Status;
        /* 0: not written */
        ULONG Length;
        const void *Data;
        ULONG DataSize;
    } Cases[] =
    {
        { L"Number", REG_DWORD, 4, FALSE, STATUS_SUCCESS, 4, &Number, 4 },
        { L"Number", REG_DWORD, 4, TRUE, STATUS_BUFFER_OVERFLOW, 4 },
        { L"Number", REG_DWORD, 2, FALSE, STATUS_INFO_LENGTH_MISMATCH },
        { L"Number", REG_DWORD, 8, FALSE, STATUS_INFO_LENGTH_MISMATCH },
        { L"Number", REG_BINARY, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH },
        { L"Number", REG_SZ, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH },
        { L"Number", REG_NONE, 8, FALSE, STATUS_SUCCESS, 4, &Number, 4 },
        { L"Number", REG_NONE, 3, FALSE, STATUS_BUFFER_OVERFLOW, 4 },
        { L"Short", REG_DWORD, 4, FALSE, STATUS_INFO_LENGTH_MISMATCH },
        { L"Large", REG_QWORD, 8, FALSE, STATUS_SUCCESS, 8, &Large, 8 },
        { L"Large", REG_QWORD, 8, TRUE, STATUS_BUFFER_OVERFLOW, 8 },
        { L"Large", REG_QWORD, 4, FALSE, STATUS_INFO_LENGTH_MISMATCH },
        { L"Large", REG_DWORD, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH },
        { L"Bytes", REG_BINARY, 6, FALSE, STATUS_SUCCESS, 6, Bytes, 6 },
        { L"Bytes", REG_BINARY, 16, FALSE, STATUS_SUCCESS, 6, Bytes, 6 },
        { L"Bytes", REG_BINARY, 5, FALSE, STATUS_BUFFER_OVERFLOW, 6 },
        { L"Bytes", REG_BINARY, 0, TRUE, STATUS_BUFFER_OVERFLOW, 6 },
        { L"Bytes", REG_DWORD, 4, FALSE, STATUS_OBJECT_TYPE_MISMATCH },
        { L"List", REG_MULTI_SZ, 32, FALSE, STATUS_SUCCESS, sizeof(List), List, sizeof(List) },
        { L"List", REG_BINARY, 32, FALSE, STATUS_OBJECT_TYPE_MISMATCH },
        { L"Text", REG_SZ, 8, FALSE, STATUS_SUCCESS, 8, Text, 8 },
        { L"Text", REG_SZ, 7, FALSE, STATUS_BUFFER_OVERFLOW, 8 },
        { L"Text", REG_SZ, 0, TRUE, STATUS_BUFFER_OVERFLOW, 8 },
        { L"Missing", REG_DWORD, 4, FALSE, STATUS_OBJECT_NAME_NOT_FOUND },
    };
    UCHAR Buffer[64];
    ULONG Length, Value, i, j, Wrong;
    NTSTATUS Status;

    ResetStart();
    AddValue(IMAGE_KEY, L"Number", REG_DWORD, &Number, 4);
    AddValue(IMAGE_KEY, L"Short", REG_DWORD, &Number, 2);
    AddValue(IMAGE_KEY, L"Large", REG_QWORD, &Large, 8);
    AddValue(IMAGE_KEY, L"Bytes", REG_BINARY, Bytes, 6);
    AddValue(IMAGE_KEY, L"List", REG_MULTI_SZ, List, sizeof(List));
    AddValue(IMAGE_KEY, L"Text", REG_SZ, Text, sizeof(Text));

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        memset(Buffer, GUARD, sizeof(Buffer));
        Status = Query(Cases[i].Name, Cases[i].Type, Cases[i].NoBuffer ? NULL : Buffer, Cases[i].Size, &Length);
        HOST_CHECK_MSG(Status == Cases[i].Status, "case %lu: %#lx", (unsigned long)i, (unsigned long)(ULONG)Status);
        HOST_CHECK_MSG(Length == (Cases[i].Length ? Cases[i].Length : 0x7777), "case %lu: length %#lx", (unsigned long)i, (unsigned long)Length);
        HOST_CHECK_MSG(!Cases[i].DataSize || !memcmp(Buffer, Cases[i].Data, Cases[i].DataSize), "case %lu", (unsigned long)i);
        for (Wrong = 0, j = Cases[i].DataSize; j < sizeof(Buffer); j++) Wrong += Buffer[j] != GUARD;
        HOST_CHECK_MSG(Wrong == 0, "case %lu: %lu bytes changed", (unsigned long)i, (unsigned long)Wrong);
    }

    HOST_CHECK(LdrQueryImageFileKeyOption(IMAGE_KEY, L"Number", REG_DWORD, &Value, 4, NULL) == STATUS_SUCCESS && Value == Number);
}

static const struct { PCWSTR Name, Data; ULONG DataLength; NTSTATUS Status; ULONG Value; } Texts[] =
{
    { L"Hex", L"0x1F", 10, STATUS_SUCCESS, 0x1F }, { L"Decimal", L"25", 6, STATUS_SUCCESS, 25 },
    { L"Letters", L"abc", 8, STATUS_SUCCESS, 0 }, { L"NoEnd", L"0x1F", 8, STATUS_SUCCESS, 0x1F },
    { L"Empty", L"", 0, STATUS_INVALID_PARAMETER, 0 }, { L"Odd", L"0x1F", 5, STATUS_INVALID_PARAMETER, 0 },
};
static ULONG TextCase;

static void TestNumberInText(void)
{
    PCWSTR Name = Texts[TextCase].Name;
    ULONG Values[2] = { 7, 7 }, Length;

    ResetStart();
    AddValue(IMAGE_KEY, Name, REG_SZ, Texts[TextCase].Data, Texts[TextCase].DataLength);
    HOST_CHECK(Query(Name, REG_DWORD, NULL, 4, &Length) == STATUS_BUFFER_OVERFLOW && Length == 4);
    HOST_CHECK(Query(Name, REG_DWORD, Values, 8, &Length) == STATUS_INFO_LENGTH_MISMATCH && Length == 0x7777);
    HOST_CHECK(Query(Name, REG_DWORD, (PUCHAR)Values + 1, 4, &Length) == STATUS_DATATYPE_MISALIGNMENT);
    HOST_CHECK(Values[0] == 7 && Values[1] == 7);
    HOST_CHECK(Query(Name, REG_DWORD, Values, 4, &Length) == Texts[TextCase].Status && Values[0] == Texts[TextCase].Value && Values[1] == 7);
    CHECK_VALUE(Length, Texts[TextCase].Status == STATUS_SUCCESS ? 4 : 0x7777);
}

static void TestLargeValue(void)
{
    static UCHAR Data[0x1000], Buffer[0x1000];
    ULONG Length, i;

    ResetStart();
    for (i = 0; i < sizeof(Data); i++) Data[i] = (UCHAR)(i * 7);
    AddValue(IMAGE_KEY, L"Data", REG_BINARY, Data, sizeof(Data));
    HOST_CHECK(Query(L"Data", REG_BINARY, Buffer, sizeof(Buffer), &Length) == STATUS_SUCCESS && Length == sizeof(Data));
    HOST_CHECK(!memcmp(Buffer, Data, sizeof(Data)));
    /* The value grows after the first query */
    memset(Buffer, 0, sizeof(Buffer));
    System.GrowAfter = 2;
    HOST_CHECK(Query(L"Data", REG_BINARY, Buffer, sizeof(Buffer), &Length) == STATUS_SUCCESS && Length == sizeof(Data));
    HOST_CHECK(!memcmp(Buffer, Data, sizeof(Data)));
    World.NoMemory = TRUE;
    HOST_CHECK(Query(L"Data", REG_BINARY, Buffer, sizeof(Buffer), &Length) == STATUS_NO_MEMORY && Length == 0x7777);
}

static void TestKeyNames(void)
{
    static const struct { PCWSTR Path, Name; } Cases[] =
    {
        { L"C:\\App\\app.exe", L"app.exe" }, { L"app.exe", L"app.exe" }, { L"\\??\\C:\\a.b\\c d.exe", L"c d.exe" },
        { L"C:\\App\\", L"" }, { L"", L"" }, { L"C:/App/app.exe", L"C:/App/app.exe" },
    };
    static const ULONG Number = 5;
    UNICODE_STRING Path;
    ULONG i, Value;
    HANDLE Key;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        ResetStart();
        RtlInitUnicodeString(&Path, Cases[i].Path);
        HOST_CHECK(LdrOpenImageFileOptionsKey(&Path, i & 1, &Key) == STATUS_SUCCESS && Key == IMAGE_KEY);
        HOST_CHECK_MSG(SameText(System.KeyName, Cases[i].Name, Characters(Cases[i].Name) + 1), "case %lu", (unsigned long)i);
        CHECK_VALUE(System.KeyAccess, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
    }

    AddValue(IMAGE_KEY, L"Option", REG_DWORD, &Number, 4);
    AddValue(ROOT_KEY, L"Global", REG_DWORD, &Number, 4);
    RtlInitUnicodeString(&Path, L"app.exe");
    System.OpenKeys = 0;
    HOST_CHECK(LdrQueryImageFileExecutionOptions(&Path, L"Option", REG_DWORD, &Value, 4, NULL) == STATUS_SUCCESS && Value == 5);
    HOST_CHECK(LdrQueryImageFileExecutionOptionsEx(NULL, L"Global", REG_DWORD, &Value, 4, NULL, FALSE) == STATUS_SUCCESS && Value == 5);
    HOST_CHECK_MSG(System.OpenKeys == 0, "%lu keys stay open", (unsigned long)System.OpenKeys);
    System.NoImageKey = TRUE;
    Key = BAD;
    HOST_CHECK(LdrOpenImageFileOptionsKey(&Path, FALSE, &Key) == STATUS_OBJECT_NAME_NOT_FOUND && Key == NULL);
}
static void TestNoRootKey(void)
{
    UNICODE_STRING Path;
    HANDLE Key = BAD;

    ResetStart();
    System.NoRootKey = TRUE;
    RtlInitUnicodeString(&Path, L"app.exe");
    HOST_CHECK(LdrOpenImageFileOptionsKey(&Path, FALSE, &Key) == STATUS_OBJECT_NAME_NOT_FOUND && Key == NULL);
    System.NoRootKey = FALSE;
    HOST_CHECK(LdrOpenImageFileOptionsKey(&Path, FALSE, &Key) == STATUS_SUCCESS);
    HOST_CHECK(LdrOpenImageFileOptionsKey(&Path, FALSE, &Key) == STATUS_SUCCESS);
    CHECK_VALUE(System.OpenKeys, 3);
}

/* COOKIES *******************************************************************/

/* The load configuration is in the section for data that is only read, the cookie at an offset of the image */
static PULONG64 SetConfig(PFAKE_MODULE Module, ULONG Size, LONGLONG CookieOffset)
{
    PIMAGE_LOAD_CONFIG_DIRECTORY64 Config = (PVOID)((PUCHAR)Module->Image + 0x3100);

    Module->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG] = (IMAGE_DATA_DIRECTORY){ 0x3100, Size };
    Config->Size = Size;
    Config->SecurityCookie = (ULONG_PTR)Module->Image + CookieOffset;
    return (PULONG64)(ULONG_PTR)Config->SecurityCookie;
}
static BOOLEAN IsGood(ULONG64 Cookie) { return Cookie && Cookie != DEFAULT_COOKIE && !(Cookie >> 48); }

static void TestCookie(void)
{
    PFAKE_MODULE Module;
    PIMAGE_LOAD_CONFIG_DIRECTORY64 Config;
    PULONG64 Cookie;
    ULONG64 First;

    ResetStart();
    Module = AddModule('A');
    Config = (PVOID)((PUCHAR)Module->Image + 0x3100);
    Cookie = SetConfig(Module, sizeof(*Config), 0x2010);
    *Cookie = DEFAULT_COOKIE;
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK_MSG(IsGood(*Cookie), "cookie %#llx", (unsigned long long)*Cookie);
    First = *Cookie;
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(*Cookie == First);
    *Cookie = 0x1234;
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(*Cookie == 0x1234);

    /* The time is not all there is to it */
    *Cookie = DEFAULT_COOKIE;
    System.Counter.QuadPart ^= 0x5555;
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(IsGood(*Cookie) && *Cookie != First);

    *Cookie = DEFAULT_COOKIE;
    SetConfig(Module, FIELD_OFFSET(IMAGE_LOAD_CONFIG_DIRECTORY64, SEHandlerCount), 0x2010);
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(*Cookie == DEFAULT_COOKIE);
    SetConfig(Module, FIELD_OFFSET(IMAGE_LOAD_CONFIG_DIRECTORY64, GuardCFCheckFunctionPointer), 0x2010);
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(IsGood(*Cookie));

    *Cookie = DEFAULT_COOKIE;
    SetConfig(Module, sizeof(*Config), 0x2010);
    Config->GuardFlags = IMAGE_GUARD_SECURITY_COOKIE_UNUSED;
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(*Cookie == DEFAULT_COOKIE);
    FreeModules();
}

/* The cookie of an image can be in a section that is only read, or in the headers */
static ULONG ReadOnlyOffset;
static void TestReadOnlyCookie(void)
{
    PFAKE_MODULE Module;
    PULONG64 Cookie;

    ResetStart();
    Module = AddModule('A');
    Cookie = SetConfig(Module, sizeof(IMAGE_LOAD_CONFIG_DIRECTORY64), ReadOnlyOffset);
    *Cookie = DEFAULT_COOKIE;
    System.ProtectReally = TRUE;
    HOST_CHECK(mprotect((PUCHAR)Module->Image + (ReadOnlyOffset & ~0xFFF), 0x1000, PROT_READ) == 0);
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK_MSG(IsGood(*Cookie), "cookie %#llx", (unsigned long long)*Cookie);
    CHECK_VALUE(System.Protects, 2);
    FreeModules();
}

static LONGLONG CookieOffset;
static void TestCookieOutside(void)
{
    static ULONG64 Data[0x1800 / 8];
    PFAKE_MODULE Module;
    ULONG i, Changed = 0;

    ResetStart();
    Module = AddModule('A');
    SetConfig(Module, sizeof(IMAGE_LOAD_CONFIG_DIRECTORY64), CookieOffset);
    for (i = 0; i < RTL_NUMBER_OF(Data); i++) Data[i] = DEFAULT_COOKIE;
    if (!CookieOffset)
        SetConfig(Module, sizeof(IMAGE_LOAD_CONFIG_DIRECTORY64), (ULONG_PTR)Data - (ULONG_PTR)Module->Image);
    LdrpInitSecurityCookie(Module->Entry);
    for (i = 0; i < RTL_NUMBER_OF(Data); i++) Changed += Data[i] != DEFAULT_COOKIE;
    HOST_CHECK(Changed == 0);
    FreeModules();
}

static void TestNoConfig(void)
{
    PFAKE_MODULE Module;

    ResetStart();
    Module = AddModule('A');
    LdrpInitSecurityCookie(Module->Entry);
    SetConfig(Module, 0x7FFFFFFF, 0x2010);
    *(PULONG64)((PUCHAR)Module->Image + 0x2010) = DEFAULT_COOKIE;
    LdrpInitSecurityCookie(Module->Entry);
    HOST_CHECK(*(PULONG64)((PUCHAR)Module->Image + 0x2010) == DEFAULT_COOKIE);
    FreeModules();
}

int main(void)
{
    static const LONGLONG Offsets[] = { 0, IMAGE_SIZE, IMAGE_SIZE - 4, -8, 0x7FFF000000000000 };
    ULONG i;

    RUN(TestOptionValues);
    for (TextCase = 0; TextCase < RTL_NUMBER_OF(Texts); TextCase++) RUN(TestNumberInText);
    RUN(TestLargeValue);
    RUN(TestKeyNames);
    RUN(TestNoRootKey);
    RUN(TestCookie);
    ReadOnlyOffset = 0x4010;
    RUN(TestReadOnlyCookie);
    ReadOnlyOffset = 0xF00;
    RUN(TestReadOnlyCookie);
    for (i = 0; i < RTL_NUMBER_OF(Offsets); i++)
    {
        CookieOffset = Offsets[i];
        RUN(TestCookieOutside);
    }
    RUN(TestNoConfig);
    return HOST_CHECK_DONE();
}
