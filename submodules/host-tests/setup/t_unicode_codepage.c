/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup keeps a loadable system code page for a Unicode-only language
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/setup/lib/mui.c"

#undef printf
int printf(const char *, ...);

#define CODEPAGE_KEY ((HANDLE)(ULONG_PTR)0xC0DE)
#define MAX_VALUES 16

static unsigned Checks, Failures;
static WCHAR Names[MAX_VALUES][16];
static WCHAR Data[MAX_VALUES][16];
static ULONG ValueCount, OpenHandles;

#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("check failed: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *Narrow(PCWSTR Text)
{
    static char Buffer[4][32];
    static ULONG Next;
    char *Out = Buffer[Next++ % 4];
    ULONG n = 0;

    if (!Text)
        return "(none)";
    while (Text[n] && n + 1 < sizeof(Buffer[0]))
    {
        Out[n] = (char)Text[n];
        n++;
    }
    Out[n] = 0;
    return Out;
}

static BOOLEAN Same(PCWSTR a, PCWSTR b)
{
    if (!a || !b)
        return a == b;
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static VOID Copy(PWSTR Target, PCWSTR Source, ULONG Chars)
{
    ULONG n = 0;

    while (Source[n] && n + 1 < Chars)
    {
        Target[n] = Source[n];
        n++;
    }
    Target[n] = 0;
}

static PCWSTR Lookup(PCWSTR Name)
{
    ULONG i;

    for (i = 0; i < ValueCount; i++)
    {
        if (Same(Names[i], Name))
            return Data[i];
    }
    return NULL;
}

static VOID Store(PCWSTR Name, PCWSTR Value)
{
    ULONG i;

    for (i = 0; i < ValueCount; i++)
    {
        if (Same(Names[i], Name))
            break;
    }
    if (i == ValueCount)
    {
        if (ValueCount == MAX_VALUES)
            return;
        Copy(Names[ValueCount++], Name, 16);
    }
    Copy(Data[i], Value, 16);
}

static VOID ResetHive(VOID)
{
    ValueCount = 0;
    OpenHandles = 0;
    Store(L"437", L"c_437.nls");
    Store(L"1252", L"c_1252.nls");
    Store(L"866", L"c_866.nls");
    Store(L"1251", L"c_1251.nls");
    Store(L"10007", L"c_10007.cpx");
    Store(L"10000", L"c_10000.nls");
    Store(L"ACP", L"1252");
    Store(L"OEMCP", L"437");
    Store(L"MACCP", L"10000");
}

HANDLE GetRootKeyByPredefKey(HANDLE KeyHandle, PCWSTR *RootKeyMountPoint)
{
    if (RootKeyMountPoint)
        *RootKeyMountPoint = NULL;
    return KeyHandle;
}

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source)
{
    SIZE_T n = 0;

    while (Source && Source[n])
        n++;
    String->Buffer = (PWSTR)Source;
    String->Length = (USHORT)(n * sizeof(WCHAR));
    String->MaximumLength = (USHORT)((n + 1) * sizeof(WCHAR));
}

NTSTATUS NTAPI RtlAppendUnicodeToString(PUNICODE_STRING Destination, PCWSTR Source)
{
    UNREFERENCED_PARAMETER(Destination);
    UNREFERENCED_PARAMETER(Source);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI NtOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    WCHAR Path[128];
    ULONG Chars = ObjectAttributes->ObjectName->Length / sizeof(WCHAR);

    UNREFERENCED_PARAMETER(DesiredAccess);
    if (Chars >= RTL_NUMBER_OF(Path))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    RtlCopyMemory(Path, ObjectAttributes->ObjectName->Buffer, Chars * sizeof(WCHAR));
    Path[Chars] = 0;
    if (_wcsicmp(Path, L"SYSTEM\\CurrentControlSet\\Control\\NLS\\CodePage") != 0)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    OpenHandles++;
    *KeyHandle = CODEPAGE_KEY;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                           ULONG TitleIndex, PUNICODE_STRING Class, ULONG CreateOptions, PULONG Disposition)
{
    UNREFERENCED_PARAMETER(KeyHandle);
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(ObjectAttributes);
    UNREFERENCED_PARAMETER(TitleIndex);
    UNREFERENCED_PARAMETER(Class);
    UNREFERENCED_PARAMETER(CreateOptions);
    UNREFERENCED_PARAMETER(Disposition);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI NtSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type,
                             PVOID Value, ULONG ValueLength)
{
    WCHAR Name[16];
    ULONG Chars = ValueName->Length / sizeof(WCHAR);

    UNREFERENCED_PARAMETER(TitleIndex);
    if (KeyHandle != CODEPAGE_KEY || Type != REG_SZ || Chars >= RTL_NUMBER_OF(Name) || ValueLength > 16 * sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(Name, ValueName->Buffer, Chars * sizeof(WCHAR));
    Name[Chars] = 0;
    Store(Name, (PCWSTR)Value);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == CODEPAGE_KEY && OpenHandles)
        OpenHandles--;
    return STATUS_SUCCESS;
}

static BOOLEAN Loadable(PCWSTR Selector)
{
    PCWSTR CodePage = Lookup(Selector);

    return CodePage && Lookup(CodePage);
}

static VOID CheckLanguage(PCWSTR LanguageId, PCWSTR Acp, PCWSTR Oemcp, PCWSTR Maccp)
{
    BOOLEAN Added;

    ResetHive();
    Added = AddCodePage(LanguageId);
    CHECK(Added, "%s: AddCodePage failed", Narrow(LanguageId));
    CHECK(OpenHandles == 0, "%s: %u CodePage handles left open", Narrow(LanguageId), (unsigned)OpenHandles);
    CHECK(Loadable(L"ACP"), "%s: ACP names no code page file", Narrow(LanguageId));
    CHECK(Loadable(L"OEMCP"), "%s: OEMCP names no code page file", Narrow(LanguageId));
    CHECK(Same(Lookup(L"ACP"), Acp), "%s: ACP is %s, expected %s", Narrow(LanguageId), Narrow(Lookup(L"ACP")), Narrow(Acp));
    CHECK(Same(Lookup(L"OEMCP"), Oemcp), "%s: OEMCP is %s, expected %s", Narrow(LanguageId), Narrow(Lookup(L"OEMCP")), Narrow(Oemcp));
    CHECK(Same(Lookup(L"MACCP"), Maccp), "%s: MACCP is %s, expected %s", Narrow(LanguageId), Narrow(Lookup(L"MACCP")), Narrow(Maccp));
}

int main(void)
{
    ULONG i;

    CheckLanguage(L"0000042B", L"1252", L"437", L"10000");
    CheckLanguage(L"00000437", L"1252", L"437", L"10000");
    CheckLanguage(L"00000457", L"1252", L"437", L"10000");
    CheckLanguage(L"00000419", L"1251", L"866", L"10007");
    CheckLanguage(L"00000409", L"1252", L"437", L"10000");

    /* Konkani has no ANSI code page but a real OEM one: it replaces another installed OEM code page */
    ResetHive();
    Store(L"OEMCP", L"866");
    CHECK(AddCodePage(L"00000457"), "Konkani: AddCodePage failed");
    CHECK(Same(Lookup(L"ACP"), L"1252"), "Konkani: ACP is %s, expected 1252", Narrow(Lookup(L"ACP")));
    CHECK(Same(Lookup(L"OEMCP"), L"437"), "Konkani: OEMCP is %s, expected 437", Narrow(Lookup(L"OEMCP")));

    for (i = 0; MUILanguageList[i].LanguageID; i++)
    {
        if (MUILanguageList[i].ACPage != 0)
            continue;
        ResetHive();
        CHECK(AddCodePage(MUILanguageList[i].LanguageID), "%s: AddCodePage failed", Narrow(MUILanguageList[i].LanguageID));
        CHECK(Loadable(L"ACP") && Loadable(L"OEMCP"), "%s: system code pages name no file", Narrow(MUILanguageList[i].LanguageID));
    }

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
