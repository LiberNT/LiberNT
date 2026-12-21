/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the bounds-checked memory and string exports of ntdll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEST_EINVAL 22
#define TEST_ERANGE 34
#define TEST_STRUNCATE 80
#define TEST_TRUNCATE ((size_t)-1)

typedef int (__cdecl *PMEM_S)(void *, size_t, const void *, size_t);
typedef size_t (__cdecl *PSTRNLEN)(const char *, size_t);
typedef int (__cdecl *PSWPRINTF_S)(wchar_t *, size_t, const wchar_t *, ...);
typedef int (__cdecl *PWCS_S)(wchar_t *, size_t, const wchar_t *);
typedef int (__cdecl *PWCSN_S)(wchar_t *, size_t, const wchar_t *, size_t);
typedef wchar_t *(__cdecl *PWCSPBRK)(const wchar_t *, const wchar_t *);

static VOID
FillWide(
    _Out_writes_(Count) wchar_t *Buffer,
    _In_ size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
        Buffer[Index] = L'x';
}

static PVOID
GetNtdllExport(
    _In_ PCSTR Name)
{
    PVOID Routine = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), Name);

    ok(Routine != NULL, "ntdll does not export %s\n", Name);
    return Routine;
}

static int
CallMem(
    _In_ PMEM_S Routine,
    _Out_ PNTSTATUS Raised,
    _In_opt_ void *Destination,
    _In_ size_t DestinationSize,
    _In_opt_ const void *Source,
    _In_ size_t Count)
{
    int Result = -1;

    *Raised = STATUS_SUCCESS;
    _SEH2_TRY
    {
        Result = Routine(Destination, DestinationSize, Source, Count);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Result;
}

static int
CallWcs(
    _In_ PWCS_S Routine,
    _Out_ PNTSTATUS Raised,
    _In_opt_ wchar_t *Destination,
    _In_ size_t DestinationSize,
    _In_opt_ const wchar_t *Source)
{
    int Result = -1;

    *Raised = STATUS_SUCCESS;
    _SEH2_TRY
    {
        Result = Routine(Destination, DestinationSize, Source);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Result;
}

static int
CallWcsn(
    _In_ PWCSN_S Routine,
    _Out_ PNTSTATUS Raised,
    _In_opt_ wchar_t *Destination,
    _In_ size_t DestinationSize,
    _In_opt_ const wchar_t *Source,
    _In_ size_t Count)
{
    int Result = -1;

    *Raised = STATUS_SUCCESS;
    _SEH2_TRY
    {
        Result = Routine(Destination, DestinationSize, Source, Count);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Result;
}

static VOID
TestMemcpyS(VOID)
{
    PMEM_S Routine = (PMEM_S)GetNtdllExport("memcpy_s");
    char Buffer[8];
    NTSTATUS Raised;

    if (Routine == NULL)
        return;

    memset(Buffer, 'x', sizeof(Buffer));
    ok_int(CallMem(Routine, &Raised, Buffer, sizeof(Buffer), "abcd", 4), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(memcmp(Buffer, "abcdxxxx", 8) == 0, "Buffer is %.8s\n", Buffer);

    ok_int(CallMem(Routine, &Raised, NULL, 0, NULL, 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);

    ok_int(CallMem(Routine, &Raised, NULL, sizeof(Buffer), "abcd", 4), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);

    memset(Buffer, 'x', sizeof(Buffer));
    ok_int(CallMem(Routine, &Raised, Buffer, sizeof(Buffer), NULL, 4), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(memcmp(Buffer, "\0\0\0\0\0\0\0\0", 8) == 0, "Buffer is not zeroed\n");

    memset(Buffer, 'x', sizeof(Buffer));
    ok_int(CallMem(Routine, &Raised, Buffer, 3, "abcd", 4), TEST_ERANGE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(memcmp(Buffer, "\0\0\0xxxxx", 8) == 0, "Buffer is not zeroed over its size only\n");
}

static VOID
TestMemmoveS(VOID)
{
    PMEM_S Routine = (PMEM_S)GetNtdllExport("memmove_s");
    char Buffer[8];
    NTSTATUS Raised;

    if (Routine == NULL)
        return;

    memcpy(Buffer, "abcdefg", 8);
    ok_int(CallMem(Routine, &Raised, Buffer + 1, 7, Buffer, 4), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(memcmp(Buffer, "aabcdfg", 8) == 0, "Buffer is %.8s\n", Buffer);

    ok_int(CallMem(Routine, &Raised, NULL, 0, NULL, 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);

    ok_int(CallMem(Routine, &Raised, NULL, sizeof(Buffer), "abcd", 4), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);

    memset(Buffer, 'x', sizeof(Buffer));
    ok_int(CallMem(Routine, &Raised, Buffer, sizeof(Buffer), NULL, 4), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(memcmp(Buffer, "xxxxxxxx", 8) == 0, "Buffer was changed\n");

    ok_int(CallMem(Routine, &Raised, Buffer, 3, "abcd", 4), TEST_ERANGE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(memcmp(Buffer, "xxxxxxxx", 8) == 0, "Buffer was changed\n");
}

static VOID
TestStrnlen(VOID)
{
    PSTRNLEN Routine = (PSTRNLEN)GetNtdllExport("strnlen");

    if (Routine == NULL)
        return;

    ok_size_t(Routine("abc", 10), 3);
    ok_size_t(Routine("abcdef", 4), 4);
    ok_size_t(Routine("abc", 0), 0);
}

static VOID
TestSwprintfS(VOID)
{
    PSWPRINTF_S Routine = (PSWPRINTF_S)GetNtdllExport("swprintf_s");
    wchar_t Buffer[16];
    int Result = 0;
    NTSTATUS Raised = STATUS_SUCCESS;

    if (Routine == NULL)
        return;

    ok_int(Routine(Buffer, _countof(Buffer), L"%d-%s", 42, L"x"), 4);
    ok(wcscmp(Buffer, L"42-x") == 0, "Buffer is %ls\n", Buffer);

    FillWide(Buffer, _countof(Buffer));
    _SEH2_TRY
    {
        Result = Routine(Buffer, 3, L"%d", 12345);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Result, -1);
    ok_int(Buffer[0], 0);

    FillWide(Buffer, _countof(Buffer));
    ok_int(Routine(Buffer, 3, L"%d", 12), 2);
    ok(wcscmp(Buffer, L"12") == 0, "Buffer is %ls\n", Buffer);
    ok_int(Buffer[3], L'x');
}

static VOID
TestWcscpyS(VOID)
{
    PWCS_S Routine = (PWCS_S)GetNtdllExport("wcscpy_s");
    wchar_t Buffer[8];
    NTSTATUS Raised;

    if (Routine == NULL)
        return;

    ok_int(CallWcs(Routine, &Raised, Buffer, _countof(Buffer), L"abc"), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abc") == 0, "Buffer is %ls\n", Buffer);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcs(Routine, &Raised, Buffer, 3, L"abc"), TEST_ERANGE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcs(Routine, &Raised, Buffer, _countof(Buffer), NULL), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    ok_int(CallWcs(Routine, &Raised, NULL, _countof(Buffer), L"abc"), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcs(Routine, &Raised, Buffer, 0, L"abc"), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], L'x');

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcs(Routine, &Raised, Buffer, 4, L"abc"), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abc") == 0, "Buffer is %ls\n", Buffer);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcs(Routine, &Raised, Buffer, _countof(Buffer), L""), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);
    ok_int(Buffer[1], L'x');
}

static VOID
TestWcscatS(VOID)
{
    PWCS_S Routine = (PWCS_S)GetNtdllExport("wcscat_s");
    wchar_t Buffer[8];
    NTSTATUS Raised;

    if (Routine == NULL)
        return;

    wcscpy(Buffer, L"ab");
    ok_int(CallWcs(Routine, &Raised, Buffer, _countof(Buffer), L"cd"), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abcd") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcs(Routine, &Raised, Buffer, 4, L"cd"), TEST_ERANGE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcs(Routine, &Raised, Buffer, _countof(Buffer), NULL), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    ok_int(CallWcs(Routine, &Raised, NULL, _countof(Buffer), L"cd"), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcs(Routine, &Raised, Buffer, 5, L"cd"), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abcd") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcs(Routine, &Raised, Buffer, 0, L"cd"), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], L'a');

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcs(Routine, &Raised, Buffer, _countof(Buffer), L"cd"), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);
    ok_int(Buffer[1], L'x');
}

static VOID
TestWcsncpyS(VOID)
{
    PWCSN_S Routine = (PWCSN_S)GetNtdllExport("wcsncpy_s");
    wchar_t Buffer[8];
    NTSTATUS Raised;

    if (Routine == NULL)
        return;

    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), L"abcdef", 3), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abc") == 0, "Buffer is %ls\n", Buffer);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, 3, L"abcdef", 5), TEST_ERANGE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    ok_int(CallWcsn(Routine, &Raised, Buffer, 4, L"abcdef", TEST_TRUNCATE), TEST_STRUNCATE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abc") == 0, "Buffer is %ls\n", Buffer);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), NULL, 3), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, 4, L"abc", TEST_TRUNCATE), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abc") == 0, "Buffer is %ls\n", Buffer);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), L"ab", 5), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"ab") == 0, "Buffer is %ls\n", Buffer);
    ok_int(Buffer[3], L'x');

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), L"abc", 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);
    ok_int(Buffer[1], L'x');

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), NULL, 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    ok_int(CallWcsn(Routine, &Raised, NULL, 0, NULL, 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);

    ok_int(CallWcsn(Routine, &Raised, NULL, _countof(Buffer), L"abc", 3), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, 0, L"abc", 3), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], L'x');
}

static VOID
TestWcsncatS(VOID)
{
    PWCSN_S Routine = (PWCSN_S)GetNtdllExport("wcsncat_s");
    wchar_t Buffer[8];
    NTSTATUS Raised;

    if (Routine == NULL)
        return;

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), L"cdef", 2), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abcd") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, 5, L"cdef", TEST_TRUNCATE), TEST_STRUNCATE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abcd") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, 4, L"cdef", 3), TEST_ERANGE);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    ok_int(CallWcsn(Routine, &Raised, NULL, _countof(Buffer), L"cdef", 2), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, 5, L"cd", TEST_TRUNCATE), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"abcd") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), L"cd", 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"ab") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), NULL, 0), 0);
    ok_hex(Raised, STATUS_SUCCESS);
    ok(wcscmp(Buffer, L"ab") == 0, "Buffer is %ls\n", Buffer);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), NULL, 2), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);

    wcscpy(Buffer, L"ab");
    ok_int(CallWcsn(Routine, &Raised, Buffer, 0, L"cd", 2), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], L'a');

    FillWide(Buffer, _countof(Buffer));
    ok_int(CallWcsn(Routine, &Raised, Buffer, _countof(Buffer), L"cd", 2), TEST_EINVAL);
    ok_hex(Raised, STATUS_SUCCESS);
    ok_int(Buffer[0], 0);
    ok_int(Buffer[1], L'x');
}

static VOID
TestWcspbrk(VOID)
{
    PWCSPBRK Routine = (PWCSPBRK)GetNtdllExport("wcspbrk");
    static const wchar_t String[] = L"abcde";

    if (Routine == NULL)
        return;

    ok(Routine(String, L"xdc") == &String[2], "wcspbrk returned %p\n", Routine(String, L"xdc"));
    ok(Routine(String, L"xyz") == NULL, "wcspbrk returned %p\n", Routine(String, L"xyz"));
    ok(Routine(String, L"") == NULL, "wcspbrk returned %p\n", Routine(String, L""));
    ok(Routine(L"", L"abc") == NULL, "wcspbrk returned %p\n", Routine(L"", L"abc"));
}

START_TEST(SecureCrt)
{
    TestMemcpyS();
    TestMemmoveS();
    TestStrnlen();
    TestSwprintfS();
    TestWcscpyS();
    TestWcscatS();
    TestWcsncpyS();
    TestWcsncatS();
    TestWcspbrk();
}
