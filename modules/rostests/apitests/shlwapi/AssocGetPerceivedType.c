/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What kind of file an extension stands for: built in, registered, with a known word or an own one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlobj.h>
#include <shlwapi.h>

#define EXTENSION L".lntkind"
#define CLASS_KEY L"Software\\Classes\\" EXTENSION
#define SYSTEM_KEY L"Software\\Classes\\SystemFileAssociations\\" EXTENSION
#define NOT_FOUND HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
#define THIRTYNINE L"abcdefghijabcdefghijabcdefghijabcdefghi"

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

static VOID
Register(
    _In_ PCWSTR Key,
    _In_ PCWSTR Word)
{
    LSTATUS Error = SHSetValueW(HKEY_LOCAL_MACHINE, Key, L"PerceivedType", REG_SZ, Word, (wcslen(Word) + 1) * sizeof(WCHAR));

    ok(Error == ERROR_SUCCESS, "SHSetValueW failed %ld\n", Error);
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
    KIND(EXTENSION, NOT_FOUND, PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_UNDEFINED, NULL);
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
        Register(CLASS_KEY, Words[Index].Word);
        KIND(EXTENSION, S_OK, Words[Index].Type, Words[Index].Flags, Words[Index].Name);
    }
    ok_hr(AssocGetPerceivedType(EXTENSION, &Type, &Flags, NULL), S_OK);
    ok_int(Type, PERCEIVED_TYPE_CUSTOM);

    /* The key of the class counts first, also with an own word, and a word that is too long is none */
    Register(SYSTEM_KEY, L"audio");
    KIND(EXTENSION, S_OK, PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, THIRTYNINE);
    Register(CLASS_KEY, THIRTYNINE L"j");
    KIND(EXTENSION, S_OK, PERCEIVED_TYPE_AUDIO, PERCEIVEDFLAG_SOFTCODED, L"audio");
    Register(SYSTEM_KEY, THIRTYNINE L"j");
    KIND(EXTENSION, HRESULT_FROM_WIN32(ERROR_MORE_DATA), PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_UNDEFINED, NULL);
    SHDeleteKeyW(HKEY_LOCAL_MACHINE, SYSTEM_KEY);
    KIND(EXTENSION, NOT_FOUND, PERCEIVED_TYPE_UNSPECIFIED, PERCEIVEDFLAG_UNDEFINED, NULL);
    SHDeleteKeyW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    Register(SYSTEM_KEY, L"Own Word");
    KIND(EXTENSION, S_OK, PERCEIVED_TYPE_CUSTOM, PERCEIVEDFLAG_SOFTCODED, L"Own Word");
    SHDeleteKeyW(HKEY_LOCAL_MACHINE, SYSTEM_KEY);
}

START_TEST(AssocGetPerceivedType)
{
    SHDeleteKeyW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    SHDeleteKeyW(HKEY_LOCAL_MACHINE, SYSTEM_KEY);
    BuiltIn();
    Registered();
}
