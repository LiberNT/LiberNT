/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What kind of file an extension stands for: built in, registered, with a known word or an own one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>

#define NOT_FOUND HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
#define THIRTYNINE L"abcdefghijabcdefghijabcdefghijabcdefghi"

typedef struct _TEST_KEY
{
    WCHAR Path[80];
    BOOL Owned;
} TEST_KEY;

static WCHAR OwnExtension[16];
static TEST_KEY ClassKey, SystemKey;

static VOID
CheckKind(
    _In_ int Line,
    _In_ PCWSTR Extension,
    _In_ HRESULT Result,
    _In_ INT Type,
    _In_ INT Flags,
    _In_opt_ PCWSTR Name)
{
    PWSTR SeenName = (PWSTR)(ULONG_PTR)0x10;
    PERCEIVED SeenType = PERCEIVED_TYPE_CONTACTS;
    INT SeenFlags = 77;
    HRESULT Seen = AssocGetPerceivedType(Extension, &SeenType, &SeenFlags, &SeenName);

    ok_(__FILE__, Line)(Seen == Result, "%ls: result %#lx, expected %#lx\n", Extension, Seen, Result);
    ok_(__FILE__, Line)((INT)SeenType == Type, "%ls: type %d, expected %d\n", Extension, SeenType, Type);
    ok_(__FILE__, Line)(SeenFlags == Flags, "%ls: flags %#x, expected %#x\n", Extension, SeenFlags, Flags);
    if (!Name)
    {
        ok_(__FILE__, Line)(SeenName == NULL, "%ls: name %p\n", Extension, SeenName);
        return;
    }
    ok_(__FILE__, Line)(SeenName && SeenName != (PWSTR)(ULONG_PTR)0x10 && !wcscmp(SeenName, Name), "%ls: name %ls, expected %ls\n",
                        Extension, SeenName && SeenName != (PWSTR)(ULONG_PTR)0x10 ? SeenName : L"(none)", Name);
    if (SeenName != (PWSTR)(ULONG_PTR)0x10)
        CoTaskMemFree(SeenName);
}

#define KIND(Extension, Result, Type, Flags, Name) CheckKind(__LINE__, Extension, Result, Type, Flags, Name)

static BOOL
IsFree(
    _In_ PCWSTR Path)
{
    HKEY Key;
    LSTATUS Error = RegOpenKeyExW(HKEY_CLASSES_ROOT, Path, 0, READ_CONTROL, &Key);

    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    return Error == ERROR_FILE_NOT_FOUND;
}

/* An extension that neither the system nor a user knows */
static BOOL
ChooseExtension(VOID)
{
    const DWORD First = GetTickCount();
    WCHAR Path[80];
    ULONG Try;

    for (Try = 0; Try < 100; Try++)
    {
        StringCchPrintfW(OwnExtension, ARRAYSIZE(OwnExtension), L".lnt%08lx", First + Try);
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"SystemFileAssociations\\%ls", OwnExtension);
        if (!IsFree(OwnExtension) || !IsFree(Path))
            continue;
        StringCchPrintfW(ClassKey.Path, ARRAYSIZE(ClassKey.Path), L"Software\\Classes\\%ls", OwnExtension);
        StringCchPrintfW(SystemKey.Path, ARRAYSIZE(SystemKey.Path), L"Software\\Classes\\%ls", Path);
        return TRUE;
    }
    return FALSE;
}

/* Only a key that this test has made is written to and deleted */
static VOID
Register(
    _Inout_ TEST_KEY *Key,
    _In_ PCWSTR Word)
{
    DWORD Disposition = 0;
    LSTATUS Error;
    HKEY Handle;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Key->Path, 0, NULL, 0, KEY_SET_VALUE, NULL, &Handle, &Disposition);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    if (Disposition == REG_CREATED_NEW_KEY)
        Key->Owned = TRUE;
    ok(Key->Owned, "%ls is of someone else\n", Key->Path);
    if (Key->Owned)
    {
        Error = RegSetValueExW(Handle, L"PerceivedType", 0, REG_SZ, (const BYTE *)Word, (DWORD)((wcslen(Word) + 1) * sizeof(WCHAR)));
        ok(Error == ERROR_SUCCESS, "RegSetValueExW failed %ld\n", Error);
    }
    RegCloseKey(Handle);
}

static VOID
Remove(
    _Inout_ TEST_KEY *Key)
{
    LSTATUS Error;

    if (!Key->Owned)
        return;
    Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Key->Path);
    ok(Error == ERROR_SUCCESS, "RegDeleteKeyW failed %ld\n", Error);
    Key->Owned = FALSE;
}

static VOID
BuiltIn(VOID)
{
    KIND(L".lnk", E_FAIL, PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_HARDCODED, NULL);
    KIND(L".search-ms", E_FAIL, PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_HARDCODED, NULL);
    KIND(L".JPG", S_OK, PERCEIVED_TYPE_IMAGE, 0x16, L"image");
    KIND(L".tiff", S_OK, PERCEIVED_TYPE_IMAGE, 0x16, L"image");
    KIND(L".aif", S_OK, PERCEIVED_TYPE_AUDIO, 0x26, L"audio");
    KIND(L".wma", S_OK, PERCEIVED_TYPE_AUDIO, 0x26, L"audio");
    KIND(L".ivf", S_OK, PERCEIVED_TYPE_VIDEO, 0x26, L"video");
    KIND(L".wvx", S_OK, PERCEIVED_TYPE_VIDEO, 0x26, L"video");
    KIND(L".zip", S_OK, PERCEIVED_TYPE_COMPRESSED, 0x46, L"compressed");
    KIND(L".mht", S_OK, PERCEIVED_TYPE_DOCUMENT, PERCEIVEDFLAG_HARDCODED, L"document");
    KIND(L".cpl", S_OK, PERCEIVED_TYPE_SYSTEM, PERCEIVEDFLAG_HARDCODED, L"system");
    KIND(L".bas", S_OK, PERCEIVED_TYPE_APPLICATION, PERCEIVEDFLAG_HARDCODED, L"application");
    KIND(L".vb", S_OK, PERCEIVED_TYPE_APPLICATION, PERCEIVEDFLAG_HARDCODED, L"application");
    KIND(OwnExtension, NOT_FOUND, PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_UNDEFINED, NULL);
}

static VOID
Registered(VOID)
{
    static const struct
    {
        PCWSTR Word;
        INT Type, Flags;
        PCWSTR Name;
    } Words[] =
    {
        { L"text", PERCEIVED_TYPE_TEXT, PERCEIVEDFLAG_SOFTCODED | PERCEIVEDFLAG_NATIVESUPPORT, L"text" },
        { L"IMAGE", PERCEIVED_TYPE_IMAGE, PERCEIVEDFLAG_SOFTCODED, L"image" },
        { L"audio", PERCEIVED_TYPE_AUDIO, PERCEIVEDFLAG_SOFTCODED, L"audio" },
        { L"video", PERCEIVED_TYPE_VIDEO, PERCEIVEDFLAG_SOFTCODED, L"video" },
        { L"compressed", PERCEIVED_TYPE_COMPRESSED, PERCEIVEDFLAG_SOFTCODED, L"compressed" },
        { L"document", PERCEIVED_TYPE_DOCUMENT, PERCEIVEDFLAG_SOFTCODED, L"document" },
        { L"system", PERCEIVED_TYPE_SYSTEM, PERCEIVEDFLAG_SOFTCODED, L"system" },
        { L"application", PERCEIVED_TYPE_APPLICATION, PERCEIVEDFLAG_SOFTCODED, L"application" },
        { L"GameMedia", PERCEIVED_TYPE_GAMEMEDIA, PERCEIVEDFLAG_SOFTCODED | PERCEIVEDFLAG_NATIVESUPPORT, L"gamemedia" },
        { L"contacts", PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, L"contacts" },
        { L"Own Word", PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, L"Own Word" },
        { L"", PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_SOFTCODED, L"" },
        { THIRTYNINE, PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, THIRTYNINE },
    };
    PERCEIVED Type = PERCEIVED_TYPE_CONTACTS;
    INT Index, Flags = 77;

    for (Index = 0; Index < RTL_NUMBER_OF(Words); Index++)
    {
        Register(&ClassKey, Words[Index].Word);
        KIND(OwnExtension, S_OK, Words[Index].Type, Words[Index].Flags, Words[Index].Name);
    }
    ok_hr(AssocGetPerceivedType(OwnExtension, &Type, &Flags, NULL), S_OK);
    ok_int(Type, PERCEIVED_TYPE_CUSTOM);

    /* The key of the class counts first, also with an own word, and a word that is too long is none */
    Register(&SystemKey, L"audio");
    KIND(OwnExtension, S_OK, PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, THIRTYNINE);
    Register(&ClassKey, THIRTYNINE L"j");
    KIND(OwnExtension, S_OK, PERCEIVED_TYPE_AUDIO, PERCEIVEDFLAG_SOFTCODED, L"audio");
    Register(&SystemKey, THIRTYNINE L"j");
    KIND(OwnExtension, HRESULT_FROM_WIN32(ERROR_MORE_DATA), PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_UNDEFINED, NULL);
    Remove(&SystemKey);
    KIND(OwnExtension, NOT_FOUND, PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_UNDEFINED, NULL);
    Remove(&ClassKey);
    Register(&SystemKey, L"Own Word");
    KIND(OwnExtension, S_OK, PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, L"Own Word");
    Remove(&SystemKey);
}

START_TEST(AssocGetPerceivedType)
{
    if (!ChooseExtension())
    {
        skip("no free extension\n");
        return;
    }
    BuiltIn();
    Registered();
}
