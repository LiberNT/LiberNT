/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keep per-user locale changes out of the default profile and other hives
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define TRUE 1
#define FALSE 0
#define VOID void
#define IN
#define _In_
#define _Inout_
#define _Out_
#define NT_SUCCESS(a) ((a) >= 0)
#define ASSERT assert
typedef unsigned int ULONG, DWORD, UINT, LCID, *PULONG;
typedef unsigned short USHORT;
typedef int NTSTATUS, BOOL, LONG, BOOLEAN;
typedef wchar_t WCHAR, *LPWSTR;
typedef const wchar_t *PCWSTR, *LPCWSTR;
typedef void *HANDLE, **PHANDLE, *HKEY;
typedef struct
{
    USHORT Length, MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;
#define ExAllocatePoolWithTag(tag, size, owner) malloc(size)
#define ExFreePoolWithTag(p, tag) free(p)

typedef LCID *PLCID;
typedef WCHAR *PWCHAR;
typedef struct
{
    PCWSTR Name;
    HANDLE Root;
} OBJECT_ATTRIBUTES;
typedef struct
{
    ULONG Type, DataLength;
    unsigned char Data[1];
} KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct
{
    WCHAR Locale[9];
} HIVE;
static HIVE Default = {L"00000409"}, A = {L"00004409"}, B = {L"00000409"}, Machine = {L"0409"};
static HIVE *Current;
static LCID PsDefaultThreadLocaleId = 0x409, PsDefaultSystemLocaleId = 0x409;
static int Handles, Paths;
#define NTAPI
#define REG_SZ 1
#define REG_DWORD 4
#define UNICODE_NULL 0
#define PAGED_CODE()
#define STATUS_PRIVILEGE_NOT_HELD -1
#define STATUS_INSUFFICIENT_RESOURCES -2
#define STATUS_SUCCESS 0
#define SeSinglePrivilegeCheck(...) 1
#define LANGIDFROMLCID(i) ((i) & 0xffff)
#define ExGetPreviousMode() KernelMode
#define KernelMode 0
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_GetExceptionCode() (-1)
#define _SEH2_END
#define ProbeForWriteUlong(p)
#define KEY_READ 1
#define KEY_WRITE 2
#define KeyValuePartialInformation 1
#define RtlUnicodeStringToInteger(u, b, r) (*(r) = wcstoul((u)->Buffer, NULL, b), 0)
#define RtlInitUnicodeString(s, v) ((s)->Buffer = (WCHAR *)(v))
#define InitializeObjectAttributes(o, k, a, r, s) (*(o) = (OBJECT_ATTRIBUTES){(k)->Buffer, (r)})
#define ExAllocatePoolZero(t, n, k) calloc(1, n)
#define ZwClose(k) (Handles--)
#define RtlFreeUnicodeString(s) (Paths--)
static NTSTATUS RtlFormatCurrentUserKeyPath(UNICODE_STRING *Name)
{
    if (!Current)
        return -1;
    Paths++;
    Name->Buffer = Current == &A ? L"\\REGISTRY\\USER\\A" : L"\\REGISTRY\\USER\\B";
    return 0;
}

static NTSTATUS ZwOpenKey(HANDLE *Key, ULONG Access, OBJECT_ATTRIBUTES *Attributes)
{
    PCWSTR Path = Attributes->Name;
    if (Attributes->Root)
    {
        assert(Attributes->Root == Current && !wcscmp(Path, L"Control Panel\\International"));
        *Key = Attributes->Root;
    }
    else if (!wcscmp(Path, L"\\REGISTRY\\USER\\A"))
        *Key = &A;
    else if (!wcscmp(Path, L"\\REGISTRY\\USER\\B"))
        *Key = &B;
    else if (!wcscmp(Path, L"\\Registry\\User\\.Default\\Control Panel\\International"))
        *Key = &Default;
    else if (!wcscmp(Path, L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Nls\\Language"))
        *Key = &Machine;
    else
        return -1;
    Handles++;
    return 0;
}

static NTSTATUS ZwSetValueKey(HANDLE Key, UNICODE_STRING *Name, int Zero, int Type, WCHAR *Text, ULONG Size)
{
    assert(!wcscmp(Name->Buffer, Key == &Machine ? L"Default" : L"Locale") && Type == REG_SZ);
    assert(Size <= sizeof(A.Locale));
    memcpy(((HIVE *)Key)->Locale, Text, Size);
    return 0;
}

static NTSTATUS ZwQueryValueKey(HANDLE Key, UNICODE_STRING *Name, int Class,
                                PKEY_VALUE_PARTIAL_INFORMATION Value, ULONG Size, ULONG *Returned)
{
    Value->Type = REG_SZ;
    Value->DataLength = sizeof(A.Locale);
    memcpy(Value->Data, ((HIVE *)Key)->Locale, sizeof(A.Locale));
    return 0;
}

#include "ex_user_locale_code.h"

int main(void)
{
    LCID Locale;
    Current = &A;
    /* Winlogon reapplies the signed-in user's existing value. */
    assert(NtSetDefaultLocale(TRUE, 0x4409) == 0);
    HIVE NewUser = Default;
    assert(!wcscmp(NewUser.Locale, L"00000409"));
    assert(NtQueryDefaultLocale(TRUE, &Locale) == 0 && Locale == 0x4409);
    Current = &B;
    assert(NtQueryDefaultLocale(TRUE, &Locale) == 0 && Locale == 0x409);
    assert(NtSetDefaultLocale(TRUE, 0x411) == 0 && !wcscmp(B.Locale, L"00000411"));
    assert(!wcscmp(A.Locale, L"00004409"));
    Current = NULL;
    assert(!NT_SUCCESS(NtSetDefaultLocale(TRUE, 0x410)));
    assert(NtQueryDefaultLocale(TRUE, &Locale) == 0 && Locale == 0x409);
    assert(!wcscmp(Default.Locale, L"00000409"));
    assert(NtSetDefaultLocale(FALSE, 0x407) == 0 && !wcscmp(Machine.Locale, L"0407"));
    assert(!Handles && !Paths);
    return 0;
}
