/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file name of any length finds the registry key of its type, or none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

#define HANDLER_TEXT L"{11111111-2222-3333-4444-555555555555}"
#define DROP_KEY L"shellex\\DropHandler"

typedef struct
{
    WCHAR Text[TEXT_ROOM];
} NAME;

/* A file without a drop handler has no drop target, and says so with an error */
static HRESULT AskForDrop(const WCHAR *Name)
{
    CComPtr<CFSFolder> Folder;
    CComPtr<IDropTarget> Target;
    LPITEMIDLIST Item = MakeItem(Name, FILE_ATTRIBUTE_NORMAL);
    PCUITEMID_CHILD Child = Item;
    HRESULT Result;

    CLSIDFromString(HANDLER_TEXT, &KnownClass);
    HOST_CHECK(NewFolder(L"C:\\", Folder) == S_OK);
    Result = Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IDropTarget, &Target));
    ILFree(Item);
    HOST_CHECK(SUCCEEDED(Result) == (Target != NULL));
    return Result;
}

/* The type of a file is looked up under its extension, its class, the system's own keys and its perceived type */
static void LookupOrder(void)
{
    static const WCHAR *const Places[] =
    {
        L"HKCR\\.abc\\" DROP_KEY, L"HKCR\\abcfile\\" DROP_KEY, L"HKCR\\SystemFileAssociations\\.abc\\" DROP_KEY,
        L"HKCR\\SystemFileAssociations\\text\\" DROP_KEY
    };

    for (unsigned Index = 0; Index < _countof(Places); Index++)
    {
        RegistryValue(L"HKCR\\.abc", NULL, L"abcfile");
        RegistryValue(L"HKCR\\.abc", L"PerceivedType", L"text");
        RegistryValue(Places[Index], NULL, HANDLER_TEXT);
        for (unsigned Later = Index + 1; Later < _countof(Places); Later++)
            RegistryValue(Places[Later], NULL, L"{99999999-2222-3333-4444-555555555555}");
        HOST_CHECK(AskForDrop(L"a.abc") == S_OK);
        HOST_CHECK_MSG(Asked.Handlers == 1, "place %u", Index);
        HOST_CHECK(!wcscmp(Asked.LoadPath, L"C:\\a.abc"));
        Forget();
    }
    HOST_CHECK(FAILED(AskForDrop(L"a.abc")));
    HOST_CHECK(Asked.Handlers == 0 && Asked.Drops == 0);
    Forget();
}

static void BadClasses(void)
{
    RegistryValue(L"HKCR\\.abc\\" DROP_KEY, NULL, L"no class");
    HOST_CHECK(FAILED(AskForDrop(L"a.abc")));
    HOST_CHECK(Asked.Handlers == 0 && Asked.Drops == 0);
    Forget();

    RegistryValue(L"HKCR\\.abc\\" DROP_KEY, NULL, HANDLER_TEXT);
    RegistryValue(L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Blocked", HANDLER_TEXT, L"");
    HOST_CHECK(AskForDrop(L"a.abc") == E_ACCESSDENIED);
    HOST_CHECK(Asked.Handlers == 0);
    Forget();
}

static void LongExtension(size_t Length)
{
    NAME Extension, Name, Key;

    Repeat(Extension.Text, L".x", 'x', Length);
    wcscpy(Name.Text, L"a");
    wcscat(Name.Text, Extension.Text);

    HOST_CHECK(FAILED(AskForDrop(Name.Text)));
    HOST_CHECK_MSG(Asked.Handlers == 0 && Asked.Drops == 0, "%zu characters", Length);
    Forget();

    if (Length > 254)
        return;
    wcscpy(Key.Text, L"HKCR\\");
    wcscat(Key.Text, Extension.Text);
    wcscat(Key.Text, L"\\" DROP_KEY);
    RegistryValue(Key.Text, NULL, HANDLER_TEXT);
    HOST_CHECK(AskForDrop(Name.Text) == S_OK);
    HOST_CHECK_MSG(Asked.Handlers == 1, "%zu characters", Length);
    Forget();
}

static void LongClass(const WCHAR *Value, size_t Length)
{
    NAME Class, Key;

    Repeat(Class.Text, L"c", 'c', Length);
    RegistryValue(L"HKCR\\.abc", Value, Class.Text);
    HOST_CHECK(FAILED(AskForDrop(L"a.abc")));
    HOST_CHECK(Asked.Handlers == 0 && Asked.Drops == 0);
    Forget();

    if (Length > 255)
        return;
    RegistryValue(L"HKCR\\.abc", Value, Class.Text);
    wcscpy(Key.Text, Value ? L"HKCR\\SystemFileAssociations\\" : L"HKCR\\");
    wcscat(Key.Text, Class.Text);
    wcscat(Key.Text, L"\\" DROP_KEY);
    RegistryValue(Key.Text, NULL, HANDLER_TEXT);
    HOST_CHECK(AskForDrop(L"a.abc") == S_OK);
    HOST_CHECK_MSG(Asked.Handlers == 1, "class of %zu characters", Length);
    Forget();
}

static void HiddenExtension(void)
{
    NAME Name;

    RegistryValue(L"HKCR\\.lnk", NULL, L"lnkfile");
    RegistryValue(L"HKCR\\lnkfile", L"NeverShowExt", L"");
    RegistryValue(L"HKCR\\.txt", NULL, L"txtfile");
    RegistryValue(L"HKCR\\txtfile", NULL, L"Text");
    HOST_CHECK(SHELL_FS_HideExtension(L"C:\\a.lnk"));
    HOST_CHECK(!SHELL_FS_HideExtension(L"C:\\a.txt"));
    HOST_CHECK(!SHELL_FS_HideExtension(L"C:\\a"));
    HOST_CHECK(!SHELL_FS_HideExtension(L"C:\\a.unknown"));
    HOST_CHECK(!SHELL_FS_HideExtension(Repeat(Name.Text, L"C:\\a.x", 'x', 259)));
    HideAllExtensions = TRUE;
    HOST_CHECK(SHELL_FS_HideExtension(L"C:\\a.txt"));
    Forget();
}

int main(void)
{
    static const size_t Lengths[] = { 5, 200, 230, 240, 250, 254, 255, 258 };

    LookupOrder();
    BadClasses();
    HiddenExtension();
    for (unsigned Index = 0; Index < _countof(Lengths); Index++)
    {
        LongExtension(Lengths[Index]);
        LongClass(NULL, Lengths[Index]);
        LongClass(L"PerceivedType", Lengths[Index]);
    }
    return HOST_CHECK_DONE();
}
