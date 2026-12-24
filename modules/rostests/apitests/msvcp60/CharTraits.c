/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that msvcp60 implements its character traits instead of taking them from another runtime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

static HMODULE s_Module;

static void *GetOwnExport(const char *Name32, const char *Name64)
{
    const char *Name = sizeof(void *) == 8 ? Name64 : Name32;
    MEMORY_BASIC_INFORMATION Info;
    void *Address = (void *)GetProcAddress(s_Module, Name);

    ok(Address != NULL, "%s is not exported\n", Name);
    if (!Address)
        return NULL;
    ok(VirtualQuery(Address, &Info, sizeof(Info)) == sizeof(Info), "%s has no memory\n", Name);
    ok(Info.AllocationBase == (void *)s_Module, "%s lies in %p, expected msvcp60 at %p\n",
       Name, Info.AllocationBase, s_Module);
    return Address;
}

static void TestNarrow(void)
{
    void (__cdecl *Assign)(char *, const char *);
    int (__cdecl *Compare)(const char *, const char *, size_t);
    char *(__cdecl *Copy)(char *, const char *, size_t);
    int (__cdecl *Eof)(void);
    BYTE (__cdecl *Eq)(const char *, const char *);
    BYTE (__cdecl *EqInt)(const int *, const int *);
    const char *(__cdecl *Find)(const char *, size_t, const char *);
    size_t (__cdecl *Length)(const char *);
    BYTE (__cdecl *Lt)(const char *, const char *);
    char *(__cdecl *Move)(char *, const char *, size_t);
    int (__cdecl *NotEof)(const int *);
    char (__cdecl *ToChar)(const int *);
    int (__cdecl *ToInt)(const char *);
    char Buffer[8] = "abcdef", a = 'a', b = 'b', High = (char)0x80;
    int IntA = 'a', IntB = 'b', IntEof = -1;

    Assign = GetOwnExport("?assign@?$char_traits@D@std@@SAXAADABD@Z", "?assign@?$char_traits@D@std@@SAXAEADAEBD@Z");
    Compare = GetOwnExport("?compare@?$char_traits@D@std@@SAHPBD0I@Z", "?compare@?$char_traits@D@std@@SAHPEBD0_K@Z");
    Copy = GetOwnExport("?copy@?$char_traits@D@std@@SAPADPADPBDI@Z", "?copy@?$char_traits@D@std@@SAPEADPEADPEBD_K@Z");
    Eof = GetOwnExport("?eof@?$char_traits@D@std@@SAHXZ", "?eof@?$char_traits@D@std@@SAHXZ");
    Eq = GetOwnExport("?eq@?$char_traits@D@std@@SA_NABD0@Z", "?eq@?$char_traits@D@std@@SA_NAEBD0@Z");
    EqInt = GetOwnExport("?eq_int_type@?$char_traits@D@std@@SA_NABH0@Z", "?eq_int_type@?$char_traits@D@std@@SA_NAEBH0@Z");
    Find = GetOwnExport("?find@?$char_traits@D@std@@SAPBDPBDIABD@Z", "?find@?$char_traits@D@std@@SAPEBDPEBD_KAEBD@Z");
    Length = GetOwnExport("?length@?$char_traits@D@std@@SAIPBD@Z", "?length@?$char_traits@D@std@@SA_KPEBD@Z");
    Lt = GetOwnExport("?lt@?$char_traits@D@std@@SA_NABD0@Z", "?lt@?$char_traits@D@std@@SA_NAEBD0@Z");
    Move = GetOwnExport("?move@?$char_traits@D@std@@SAPADPADPBDI@Z", "?move@?$char_traits@D@std@@SAPEADPEADPEBD_K@Z");
    NotEof = GetOwnExport("?not_eof@?$char_traits@D@std@@SAHABH@Z", "?not_eof@?$char_traits@D@std@@SAHAEBH@Z");
    ToChar = GetOwnExport("?to_char_type@?$char_traits@D@std@@SADABH@Z", "?to_char_type@?$char_traits@D@std@@SADAEBH@Z");
    ToInt = GetOwnExport("?to_int_type@?$char_traits@D@std@@SAHABD@Z", "?to_int_type@?$char_traits@D@std@@SAHAEBD@Z");

    if (Compare)
    {
        ok(Compare("abc", "abd", 3) < 0, "abc is not below abd\n");
        ok_int(Compare("abc", "abd", 2), 0);
    }
    if (Copy)
    {
        ok(Copy(Buffer, "xyz", 3) == Buffer, "copy did not return its destination\n");
        ok_str(Buffer, "xyzdef");
    }
    if (Move)
    {
        ok(Move(Buffer + 1, Buffer, 5) == Buffer + 1, "move did not return its destination\n");
        ok_str(Buffer, "xxyzde");
    }
    if (Assign)
    {
        Assign(&Buffer[0], &b);
        ok_int(Buffer[0], 'b');
    }
    if (Eof) ok_int(Eof(), -1);
    if (Eq)
    {
        ok_int(Eq(&a, &a), 1);
        ok_int(Eq(&a, &b), 0);
    }
    if (EqInt)
    {
        ok_int(EqInt(&IntA, &IntA), 1);
        ok_int(EqInt(&IntA, &IntB), 0);
    }
    if (Find)
    {
        const char *Text = "aab";
        ok(Find(Text, 3, &b) == Text + 2, "find missed the character\n");
        ok(Find(Text, 2, &b) == NULL, "find went past its range\n");
    }
    if (Length) ok_int((int)Length("four"), 4);
    if (Lt)
    {
        ok_int(Lt(&a, &b), 1);
        ok_int(Lt(&b, &a), 0);
    }
    if (NotEof)
    {
        ok_int(NotEof(&IntA), 'a');
        ok(NotEof(&IntEof) != -1, "not_eof returned the end of file\n");
    }
    if (ToChar) ok_int(ToChar(&IntB), 'b');
    if (ToInt) ok_int(ToInt(&High), 0x80);
}

static void TestWide(void)
{
    static const char *Names[][2] =
    {
        { "?assign@?$char_traits@G@std@@SAXAAGABG@Z", "?assign@?$char_traits@G@std@@SAXAEAGAEBG@Z" },
        { "?eof@?$char_traits@G@std@@SAGXZ", "?eof@?$char_traits@G@std@@SAGXZ" },
        { "?eq@?$char_traits@G@std@@SA_NABG0@Z", "?eq@?$char_traits@G@std@@SA_NAEBG0@Z" },
        { "?eq_int_type@?$char_traits@G@std@@SA_NABG0@Z", "?eq_int_type@?$char_traits@G@std@@SA_NAEBG0@Z" },
        { "?find@?$char_traits@G@std@@SAPBGPBGIABG@Z", "?find@?$char_traits@G@std@@SAPEBGPEBG_KAEBG@Z" },
        { "?lt@?$char_traits@G@std@@SA_NABG0@Z", "?lt@?$char_traits@G@std@@SA_NAEBG0@Z" },
        { "?not_eof@?$char_traits@G@std@@SAGABG@Z", "?not_eof@?$char_traits@G@std@@SAGAEBG@Z" },
        { "?to_char_type@?$char_traits@G@std@@SAGABG@Z", "?to_char_type@?$char_traits@G@std@@SAGAEBG@Z" },
        { "?to_int_type@?$char_traits@G@std@@SAGABG@Z", "?to_int_type@?$char_traits@G@std@@SAGAEBG@Z" },
    };
    int (__cdecl *Compare)(const WCHAR *, const WCHAR *, size_t);
    WCHAR *(__cdecl *Copy)(WCHAR *, const WCHAR *, size_t);
    WCHAR *(__cdecl *Move)(WCHAR *, const WCHAR *, size_t);
    size_t (__cdecl *Length)(const WCHAR *);
    WCHAR Buffer[8] = L"abcdef";
    UINT i;

    for (i = 0; i < _countof(Names); i++)
        GetOwnExport(Names[i][0], Names[i][1]);
    Compare = GetOwnExport("?compare@?$char_traits@G@std@@SAHPBG0I@Z", "?compare@?$char_traits@G@std@@SAHPEBG0_K@Z");
    Copy = GetOwnExport("?copy@?$char_traits@G@std@@SAPAGPAGPBGI@Z", "?copy@?$char_traits@G@std@@SAPEAGPEAGPEBG_K@Z");
    Move = GetOwnExport("?move@?$char_traits@G@std@@SAPAGPAGPBGI@Z", "?move@?$char_traits@G@std@@SAPEAGPEAGPEBG_K@Z");
    Length = GetOwnExport("?length@?$char_traits@G@std@@SAIPBG@Z", "?length@?$char_traits@G@std@@SA_KPEBG@Z");

    if (Compare) ok(Compare(L"abc", L"abd", 3) < 0, "abc is not below abd\n");
    if (Copy)
    {
        ok(Copy(Buffer, L"xyz", 3) == Buffer, "copy did not return its destination\n");
        ok_wstr(Buffer, L"xyzdef");
    }
    if (Move)
    {
        ok(Move(Buffer + 1, Buffer, 5) == Buffer + 1, "move did not return its destination\n");
        ok_wstr(Buffer, L"xxyzde");
    }
    if (Length) ok_int((int)Length(L"four"), 4);
}

START_TEST(CharTraits)
{
    s_Module = LoadLibraryW(L"msvcp60.dll");
    ok(s_Module != NULL, "msvcp60.dll does not load, error %lu\n", GetLastError());
    if (!s_Module)
        return;
    TestNarrow();
    TestWide();
    FreeLibrary(s_Module);
}
