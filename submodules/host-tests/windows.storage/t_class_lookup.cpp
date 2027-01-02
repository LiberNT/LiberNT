/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Classes, verbs and icons are found in the registry whatever their names and values look like
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shell_windows.h"

#define CLASS_TEXT L"{11111111-2222-3333-4444-555555555555}"
#define SHELL_ICONS L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Icons"
#define USER_CLASSES L"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CLSID\\"
#define USER_CHOICE L"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\"

typedef struct
{
    WCHAR Text[TEXT_ROOM];
} NAME;

static const CLSID ItemClass = { 0x11111111, 0x2222, 0x3333, { 0x44, 0x44, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55 } };
static LPITEMIDLIST (*const CreateGuidItem)(PIDLTYPE, REFIID) = _ILCreateGuid;

static WCHAR *Wide(WCHAR *Target, const char *Source)
{
    size_t Index = 0;

    do
        Target[Index] = (UCHAR)Source[Index];
    while (Source[Index++]);
    return Target;
}

static BOOL Narrow(char *Target, size_t Room, const WCHAR *Source)
{
    if (wcslen(Source) >= Room)
        return FALSE;
    for (size_t Index = 0; Index <= wcslen(Source); Index++)
        Target[Index] = (char)Source[Index];
    return TRUE;
}

extern "C" {

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source) { return HostCopy(Target, Source); }
LPWSTR WINAPI lstrcatW(LPWSTR Target, LPCWSTR Source) { return HostAppend(Target, Source); }
LPSTR WINAPI lstrcpynA(LPSTR Target, LPCSTR Source, int Count)
{
    LPSTR Start = Target;

    while (Count > 1 && *Source)
        *Target++ = *Source++, Count--;
    if (Count > 0)
        *Target = 0;
    return Start;
}

BOOL WINAPI PathUnquoteSpacesA(LPSTR Path)
{
    size_t Length = strlen(Path);

    if (Length < 2 || Path[0] != '"' || Path[Length - 1] != '"')
        return FALSE;
    memmove(Path, Path + 1, Length - 2);
    Path[Length - 2] = 0;
    return TRUE;
}

int WINAPI PathParseIconLocationA(LPSTR Path)
{
    char *Comma = strchr(Path, ',');
    int Index = 0;

    if (Comma)
    {
        Index = atoi(Comma + 1);
        *Comma = 0;
    }
    PathUnquoteSpacesA(Path);
    return Index;
}

LONG WINAPI RegOpenKeyExA(HKEY Key, LPCSTR Path, DWORD Options, REGSAM Access, PHKEY Result)
{
    NAME Name;

    return RegOpenKeyExW(Key, Path ? Wide(Name.Text, Path) : NULL, Options, Access, Result);
}

/* The bytes of a string are stored as WCHARs; the narrow functions give one byte for each */
LONG WINAPI RegQueryValueExA(HKEY Key, LPCSTR Name, LPDWORD, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    NAME ValueName;
    LONG Error;
    HOST_VALUE *Value = FindValue(Key, NULL, Name ? Wide(ValueName.Text, Name) : NULL, &Error);
    DWORD Room = Size ? *Size : 0, Needed;

    if (!Value)
        return Error;
    if (Value->Type != REG_SZ && Value->Type != REG_EXPAND_SZ)
        return CopyStored(Value, Type, Data, Size);
    Needed = Value->Size / sizeof(WCHAR);
    if (Type)
        *Type = Value->Type;
    if (Size)
        *Size = Needed;
    if (Data && Room < Needed)
        return ERROR_MORE_DATA;
    for (DWORD Index = 0; Data && Index < Needed; Index++)
        Data[Index] = (BYTE)Value->Text[Index];
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueA(HKEY Key, LPCSTR Path, LPSTR Data, PLONG Size)
{
    LONG Error;

    HOST_CHECK(!Path);
    Error = RegQueryValueExA(Key, NULL, NULL, NULL, (LPBYTE)Data, (LPDWORD)Size);
    if (Error != ERROR_FILE_NOT_FOUND)
        return Error;
    *Data = 0;
    *Size = 1;
    return ERROR_SUCCESS;
}

LONG WINAPI RegGetValueA(HKEY Key, LPCSTR Path, LPCSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    NAME PathName, ValueName, Text;
    DWORD Room = Size ? *Size : 0, Bytes = sizeof(Text);
    LONG Error = RegGetValueW(Key, Path ? Wide(PathName.Text, Path) : NULL, Name ? Wide(ValueName.Text, Name) : NULL, Flags,
                              Type, Text.Text, &Bytes);

    HOST_CHECK((Flags & RRF_RT_ANY) == RRF_RT_REG_SZ);
    if (Error)
        return Error;
    *Size = Bytes / sizeof(WCHAR);
    return Narrow((char *)Data, Room, Text.Text) ? ERROR_SUCCESS : ERROR_MORE_DATA;
}

DWORD WINAPI ExpandEnvironmentStringsA(LPCSTR Source, LPSTR Target, DWORD Count)
{
    NAME Text;
    WCHAR Expanded[2 * TEXT_ROOM];
    DWORD Length = ExpandEnvironmentStringsW(Wide(Text.Text, Source), Expanded, _countof(Expanded));

    if (!Narrow(Target, Count, Expanded) && Count)
        *Target = 0;
    return Length;
}

LONG WINAPI RegEnumKeyW(HKEY Key, DWORD Wanted, LPWSTR Name, DWORD Count)
{
    HOST_KEY *Known = (HOST_KEY *)Key;
    size_t Length = wcslen(Known->Path);

    HOST_CHECK(!Wanted && Known->Open);
    for (unsigned Index = 0; Index < ValueCount; Index++)
    {
        const WCHAR *Rest = Values[Index].Key + Length;

        if (_wcsnicmp(Values[Index].Key, Known->Path, Length) || *Rest != '\\')
            continue;
        const WCHAR *End = wcschr(++Rest, '\\');
        size_t Size = End ? End - Rest : wcslen(Rest);
        if (Size >= Count)
            return ERROR_MORE_DATA;
        lstrcpynW(Name, Rest, (int)Size + 1);
        return ERROR_SUCCESS;
    }
    return ERROR_NO_MORE_ITEMS;
}

DWORD WINAPI SHGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, DWORD *Type, LPVOID Data, DWORD *Size)
{
    return RegGetValueW(Key, Path, Name, RRF_RT_ANY, Type, Data, Size);
}

/* The localized name is a value whose text starts with an at sign */
LSTATUS WINAPI RegLoadMUIStringW(HKEY Key, LPCWSTR Name, LPWSTR Text, DWORD Size, LPDWORD Needed, DWORD Flags, LPCWSTR)
{
    HOST_CHECK(Needed || Flags == REG_MUI_STRING_TRUNCATE);
    return RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, Text, &Size);
}
LSTATUS WINAPI RegLoadMUIStringA(HKEY, LPCSTR, LPSTR, DWORD, LPDWORD, DWORD, LPCSTR) { return ERROR_CALL_NOT_IMPLEMENTED; }

int WINAPI LoadStringA(HINSTANCE Module, UINT Id, LPSTR Buffer, int Count) { return snprintf(Buffer, Count, "string %u", Id); }

HRESULT WINAPI StringFromCLSID(REFCLSID Class, LPOLESTR *Text)
{
    *Text = (LPOLESTR)CoTaskMemAlloc(39 * sizeof(WCHAR));
    return StringFromGUID2(Class, *Text, 39) ? S_OK : E_FAIL;
}

HRESULT WINAPI SHGetDesktopFolder(IShellFolder **Folder)
{
    *Folder = NULL;
    return E_FAIL;
}

/* The list of default verbs is separated by blanks and commas */
HRESULT SHELL32_EnumDefaultVerbList(LPCWSTR List, UINT Index, LPWSTR Verb, SIZE_T Count)
{
    for (;; Index--)
    {
        while (*List == ' ' || *List == ',')
            List++;
        const WCHAR *Start = List;
        while (*List && *List != ' ' && *List != ',')
            List++;
        if (List == Start)
            return HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS);
        if (!Index)
            return StringCchCopyNW(Verb, Count, Start, List - Start);
    }
}

}

static void Forget(void)
{
    HOST_CHECK_MSG(!KeysOpen, "%u keys left open", KeysOpen);
    memset(Values, 0, sizeof(Values));
    memset(Keys, 0, sizeof(Keys));
    ValueCount = KeysOpen = 0;
}

static WCHAR *Join(NAME *Target, const WCHAR *First, const WCHAR *Second, const WCHAR *Third = L"")
{
    wcscpy(Target->Text, First);
    wcscat(Target->Text, Second);
    return wcscat(Target->Text, Third);
}

/* An exact copy on the heap, so that a read behind the end is seen */
static WCHAR *Exact(const WCHAR *Text)
{
    WCHAR *Copy = (WCHAR *)malloc((wcslen(Text) + 1) * sizeof(WCHAR));

    return HostCopy(Copy, Text);
}

/* A class can be named by anything a key can be named by, and a longer name is no class */
static void IconOfLongClass(void)
{
    static const size_t Lengths[] = { 5, 200, 235, 246, 247, 248, 249, 254, 255, 400 };

    for (unsigned Index = 0; Index < _countof(Lengths); Index++)
    {
        const BOOL Expected = Lengths[Index] <= 255;
        WCHAR File[MAX_PATH] = L"";
        char FileA[MAX_PATH] = "", ClassA[TEXT_ROOM];
        NAME Class, Key;
        int Icon = 0;

        Repeat(Class.Text, L"c", 'c', Lengths[Index]);
        if (Expected)
        {
            RegistryValue(Join(&Key, L"HKCR\\", Class.Text, L"\\DefaultIcon"), NULL, L"C:\\x.dll,-7");
            RegistryValue(Join(&Key, L"HKCU\\", Class.Text, L"\\DefaultIcon"), L"Full", L"C:\\y.dll,8");
        }
        WCHAR *Copy = Exact(Class.Text);
        HOST_CHECK_MSG(HCR_GetIconW(Copy, File, NULL, _countof(File), &Icon) == Expected, "class of %zu", Lengths[Index]);
        HOST_CHECK_MSG(!Expected || (!wcscmp(File, L"C:\\x.dll") && Icon == -7), "index %d, file of %zu", Icon, wcslen(File));
        HOST_CHECK_MSG(HCU_GetIconW(Copy, File, L"Full", _countof(File), &Icon) == Expected, "class of %zu", Lengths[Index]);
        HOST_CHECK(!Expected || (!wcscmp(File, L"C:\\y.dll") && Icon == 8));
        Narrow(ClassA, sizeof(ClassA), Class.Text);
        HOST_CHECK_MSG(HCR_GetIconA(ClassA, FileA, NULL, sizeof(FileA), &Icon) == Expected, "class of %zu", Lengths[Index]);
        HOST_CHECK(!Expected || (!strcmp(FileA, "C:\\x.dll") && Icon == -7));

        /* The callers use one buffer for the class and the file */
        wcscpy(Key.Text, Class.Text);
        if (Lengths[Index] < MAX_PATH)
            HOST_CHECK(HCR_GetIconW(Key.Text, Key.Text, NULL, MAX_PATH, &Icon) == Expected && !wcscmp(Key.Text, L"C:\\x.dll"));
        free(Copy);
        Forget();
    }
}

static void OneIcon(DWORD Type, const WCHAR *Stored, DWORD Size, const WCHAR *File, int Index)
{
    struct { WCHAR Text[MAX_PATH]; } *Wanted = (decltype(Wanted))malloc(sizeof(*Wanted));
    struct { char Text[MAX_PATH]; } *WantedA = (decltype(WantedA))malloc(sizeof(*WantedA));
    char FileA[MAX_PATH];
    int Icon = 99;

    memset(Wanted, 0x2e, sizeof(*Wanted));
    memset(WantedA, 0x2e, sizeof(*WantedA));
    RegistryData(L"HKCR\\type\\DefaultIcon", NULL, Type, Stored, Size);
    HOST_CHECK_MSG(HCR_GetIconW(L"type", Wanted->Text, NULL, MAX_PATH, &Icon) == !!File, "icon %d", Index);
    HOST_CHECK_MSG(!File || (!wcscmp(Wanted->Text, File) && Icon == Index), "index %d and not %d", Icon, Index);
    HOST_CHECK_MSG(HCR_GetIconA("type", WantedA->Text, NULL, MAX_PATH, &Icon) == !!File, "icon %d", Index);
    if (File && Narrow(FileA, sizeof(FileA), File))
        HOST_CHECK_MSG(!strcmp(WantedA->Text, FileA) && Icon == Index, "index %d and not %d", Icon, Index);
    free(Wanted);
    free(WantedA);
    Forget();
}

static void IconText(DWORD Type, const WCHAR *Stored, const WCHAR *File, int Index)
{
    OneIcon(Type, Stored, (DWORD)((wcslen(Stored) + 1) * sizeof(WCHAR)), File, Index);
}

static void IconTexts(void)
{
    static const DWORD Number = 0x00410042;
    NAME Long, Path;

    IconText(REG_SZ, L"C:\\x.dll,3", L"C:\\x.dll", 3);
    IconText(REG_SZ, L"C:\\x.dll", L"C:\\x.dll", 0);
    IconText(REG_SZ, L"C:\\x.dll,-101", L"C:\\x.dll", -101);
    IconText(REG_SZ, L"C:\\x.dll,-1234", L"C:\\x.dll", -1234);
    IconText(REG_SZ, L"C:\\x.dll,-31234", L"C:\\x.dll", -31234);
    IconText(REG_SZ, L"\"C:\\a b\\x.dll\",2", L"C:\\a b\\x.dll", 2);
    IconText(REG_SZ, L"%1", L"%1", 0);
    IconText(REG_EXPAND_SZ, L"%short%\\x.dll,5", L"C:\\much longer than its name\\x.dll", 5);
    IconText(REG_EXPAND_SZ, L"%long%\\x.dll,5", NULL, 0);
    OneIcon(REG_SZ, L"C:\\x.dll,3", 10 * sizeof(WCHAR), L"C:\\x.dll", 3);
    OneIcon(REG_DWORD, (const WCHAR *)&Number, sizeof(Number), NULL, 0);

    /* A text that fills the buffer to the last character, with and without its end */
    Repeat(Long.Text, L"C:\\", 'x', MAX_PATH - 1);
    IconText(REG_SZ, Long.Text, Long.Text, 0);
    Repeat(Long.Text, L"C:\\", 'x', MAX_PATH);
    OneIcon(REG_SZ, Long.Text, MAX_PATH * sizeof(WCHAR), NULL, 0);
    Repeat(Path.Text, L"C:\\", 'x', MAX_PATH - 1);
    OneIcon(REG_SZ, Path.Text, (MAX_PATH - 1) * sizeof(WCHAR), Path.Text, 0);
}

static void ShellIcons(void)
{
    WCHAR File[MAX_PATH];
    int Icon = 0;

    RegistryValue(SHELL_ICONS, L"29", L"C:\\link.ico,1");
    RegistryValue(SHELL_ICONS, L"1234", L"C:\\other.ico,2");
    RegistryValue(SHELL_ICONS, L"-167", L"C:\\other.ico,3");
    HOST_CHECK(HLM_GetIconW(29, File, _countof(File), &Icon) && !wcscmp(File, L"C:\\link.ico") && Icon == 1);
    HOST_CHECK(!HLM_GetIconW(30, File, _countof(File), &Icon));
    HOST_CHECK(!HLM_GetIconW(12345, File, _countof(File), &Icon));
    HOST_CHECK(!HLM_GetIconW(-1673, File, _countof(File), &Icon));
    Forget();
}

static void TypeOfExtension(size_t ExtensionLength, size_t ClassLength)
{
    NAME Extension, Class, Key;
    WCHAR Type[MAX_PATH] = L"";
    char ExtensionA[TEXT_ROOM], TypeA[MAX_PATH], Expected[TEXT_ROOM];

    /* The start of a name is another name, with another class */
    for (size_t Length = 15; Length < 24 && Length < ExtensionLength; Length++)
        RegistryValue(Join(&Key, L"HKCR\\", Repeat(Extension.Text, L".e", 'e', Length)), NULL, L"wrong");
    Repeat(Extension.Text, L".e", 'e', ExtensionLength);
    RegistryValue(Join(&Key, L"HKCR\\", Extension.Text), NULL, Repeat(Class.Text, L"c", 'c', ClassLength));
    HOST_CHECK_MSG(HCR_MapTypeToValueW(Extension.Text, Type, MAX_PATH, FALSE) && !wcscmp(Type, Class.Text),
                   "extension of %zu, class of %zu", ExtensionLength, ClassLength);
    HOST_CHECK_MSG(HCR_MapTypeToValueW(Extension.Text + 1, Type, MAX_PATH, TRUE) && !wcscmp(Type, Class.Text),
                   "extension of %zu, class of %zu", ExtensionLength, ClassLength);
    Narrow(ExtensionA, sizeof(ExtensionA), Extension.Text);
    Narrow(Expected, sizeof(Expected), Class.Text);
    HOST_CHECK_MSG(HCR_MapTypeToValueA(ExtensionA, TypeA, MAX_PATH, TRUE) && !strcmp(TypeA, Expected),
                   "extension of %zu, class of %zu", ExtensionLength, ClassLength);
    Forget();
}

static void Types(void)
{
    WCHAR Type[MAX_PATH];
    char TypeA[MAX_PATH];
    NAME Long;
    HKEY Key;

    TypeOfExtension(4, 7);
    TypeOfExtension(18, 7);
    TypeOfExtension(19, 7);
    TypeOfExtension(20, 7);
    TypeOfExtension(40, 7);
    TypeOfExtension(255, 7);
    TypeOfExtension(4, 129);
    TypeOfExtension(4, 130);
    TypeOfExtension(4, 255);
    HOST_CHECK(!HCR_MapTypeToValueW(L".abc", Type, MAX_PATH, FALSE));
    HOST_CHECK(!HCR_MapTypeToValueW(Repeat(Long.Text, L".l", 'l', 400), Type, MAX_PATH, FALSE));

    /* A key without a class, one whose class was stored without its end, and the choice of the user */
    RegistryValue(L"HKCR\\.none", L"Other", L"x");
    HOST_CHECK(HCR_MapTypeToValueW(L"none", Type, MAX_PATH, TRUE) && !Type[0]);
    memset(Type, 0x2e, sizeof(Type));
    memset(TypeA, 0x2e, sizeof(TypeA));
    RegistryData(L"HKCR\\.raw", NULL, REG_SZ, L"rawfile", 7 * sizeof(WCHAR));
    HOST_CHECK(HCR_MapTypeToValueW(L".raw", Type, MAX_PATH, FALSE) && !_wcsnicmp(Type, L"rawfile", 8));
    HOST_CHECK(HCR_MapTypeToValueA(".raw", TypeA, MAX_PATH, FALSE) && !strncmp(TypeA, "rawfile", 8));
    RegistryValue(USER_CHOICE L".raw\\UserChoice", L"ProgId", L"chosen");
    RegistryValue(L"HKCR\\chosen", NULL, L"");
    HOST_CHECK(HCR_MapTypeToValueW(L"raw", Type, MAX_PATH, TRUE) && !wcscmp(Type, L"chosen"));
    HOST_CHECK(HCR_GetProgIdKeyOfExtension(L"raw", &Key, FALSE) == S_OK && !wcscmp(((HOST_KEY *)Key)->Path, L"HKCR\\chosen"));
    RegCloseKey(Key);
    Forget();
}

static HKEY OpenClass(void)
{
    HKEY Key;

    HOST_CHECK(!RegOpenKeyExW(HKEY_CLASSES_ROOT, L"type", 0, KEY_READ, &Key));
    return Key;
}

/* The command of a verb, asked for by the open key and by the class name */
static void Command(const WCHAR *Verb, const WCHAR *Expected)
{
    WCHAR Text[300], ByName[300];
    WCHAR *Copy = Verb ? Exact(Verb) : NULL;
    HKEY Key = OpenClass();

    memset(Text, 0x2e, sizeof(Text));
    memset(ByName, 0x2e, sizeof(ByName));
    HOST_CHECK_MSG(HCR_GetExecuteCommandW(Key, NULL, Copy, Text, sizeof(Text)) == !!Expected, "verb of %zu", Verb ? wcslen(Verb) : 0);
    HOST_CHECK_MSG(!wcscmp(Text, Expected ? Expected : L""), "verb of %zu", Verb ? wcslen(Verb) : 0);
    HOST_CHECK(HCR_GetExecuteCommandW(NULL, L"type", Copy, ByName, sizeof(ByName)) == !!Expected);
    HOST_CHECK(!wcscmp(ByName, Expected ? Expected : L""));
    RegCloseKey(Key);
    free(Copy);
}

static void Commands(void)
{
    static const size_t Lengths[] = { 4, 200, 244, 245, 246, 250, 255 };
    WCHAR Text[300];
    NAME Verb, Key;

    for (unsigned Index = 0; Index < _countof(Lengths); Index++)
    {
        Repeat(Verb.Text, L"v", 'v', Lengths[Index]);
        RegistryValue(Join(&Key, L"HKCR\\type\\shell\\", Verb.Text, L"\\command"), NULL, L"C:\\run.exe \"%1\"");
        Command(Verb.Text, L"C:\\run.exe \"%1\"");
        Command(L"other", NULL);
        /* The only verb is the default one */
        Command(NULL, L"C:\\run.exe \"%1\"");
        Command(L"", L"C:\\run.exe \"%1\"");
        Forget();
    }
    RegistryValue(L"HKCR\\type", NULL, L"");
    Command(NULL, NULL);
    Command(Repeat(Verb.Text, L"v", 'v', 300), NULL);
    Command(Repeat(Verb.Text, L"v", 'v', 1000), NULL);
    HOST_CHECK(!HCR_GetExecuteCommandW(NULL, L"no class", L"open", Text, sizeof(Text)) && !Text[0]);
    HOST_CHECK(!HCR_GetExecuteCommandW(NULL, NULL, L"open", Text, sizeof(Text)) && !Text[0]);
    Forget();
}

static void DefaultVerb(const WCHAR *Expected)
{
    WCHAR Verb[64];
    HKEY Key = OpenClass();

    HOST_CHECK(HCR_GetDefaultVerbW(Key, NULL, Verb, _countof(Verb)) == !!Expected);
    HOST_CHECK(!wcscmp(Verb, Expected ? Expected : L""));
    RegCloseKey(Key);
}

static void DefaultVerbs(void)
{
    WCHAR Verb[64];
    NAME Long;
    HKEY Key;

    RegistryValue(L"HKCR\\type\\shell\\edit\\command", NULL, L"x");
    DefaultVerb(L"edit");
    RegistryValue(L"HKCR\\type\\shell\\open\\command", NULL, L"x");
    DefaultVerb(L"open");
    RegistryValue(L"HKCR\\type\\shell", NULL, L"none, edit");
    DefaultVerb(L"edit");
    Forget();

    /* A list that is longer than the names in it */
    RegistryValue(L"HKCR\\type\\shell\\open\\command", NULL, L"x");
    RegistryValue(L"HKCR\\type\\shell\\play\\command", NULL, L"x");
    wcscpy(Long.Text, L"none1");
    while (wcslen(Long.Text) < 180)
        wcscat(Long.Text, L",none1");
    RegistryValue(L"HKCR\\type\\shell", NULL, wcscat(Long.Text, L",play"));
    DefaultVerb(L"play");

    /* A verb that does not fit is not the verb its start names */
    Key = OpenClass();
    HOST_CHECK(HCR_GetDefaultVerbW(Key, L"print", Verb, _countof(Verb)) && !wcscmp(Verb, L"print"));
    HOST_CHECK(!HCR_GetDefaultVerbW(Key, Repeat(Long.Text, L"v", 'v', 64), Verb, _countof(Verb)));
    RegCloseKey(Key);
    Forget();
}

static void NameOf(const WCHAR *Expected, REFIID Class = ItemClass)
{
    struct { WCHAR Text[40]; } *Name = (decltype(Name))malloc(sizeof(*Name));
    struct { char Text[40]; } *NameA = (decltype(NameA))malloc(sizeof(*NameA));
    char Wanted[64];

    memset(Name, 0x2e, sizeof(*Name));
    memset(NameA, 0x2e, sizeof(*NameA));
    HOST_CHECK(HCR_GetClassNameW(Class, Name->Text, _countof(Name->Text)) == !!Expected);
    HOST_CHECK(HCR_GetClassNameA(Class, NameA->Text, sizeof(NameA->Text)) == !!Expected);
    if (Expected)
    {
        Narrow(Wanted, sizeof(Wanted), Expected);
        HOST_CHECK_MSG(!wcsncmp(Name->Text, Expected, wcslen(Expected) + 1), "%s", Wanted);
        HOST_CHECK_MSG(!strncmp(NameA->Text, Wanted, strlen(Wanted) + 1), "%s", Wanted);
    }
    free(Name);
    free(NameA);
}

static void Names(void)
{
    NAME Long;

    NameOf(NULL);
    NameOf(L"string 9216", CLSID_MyComputer);
    RegistryValue(L"HKCR\\CLSID\\" CLASS_TEXT, NULL, L"Registered");
    NameOf(L"Registered");
    RegistryValue(USER_CLASSES CLASS_TEXT, NULL, L"Renamed");
    NameOf(L"Renamed");
    Forget();

    RegistryData(L"HKCR\\CLSID\\" CLASS_TEXT, NULL, REG_SZ, L"No end", 6 * sizeof(WCHAR));
    NameOf(L"No end");
    Forget();
    RegistryData(L"HKCR\\CLSID\\" CLASS_TEXT, NULL, REG_SZ, Repeat(Long.Text, L"N", 'n', 40), 40 * sizeof(WCHAR));
    NameOf(NULL);
    Forget();
}

static BOOL FolderAttributes(DWORD *Attributes)
{
    LPITEMIDLIST Item = CreateGuidItem(PT_GUID, ItemClass);
    BOOL Found = HCR_GetFolderAttributes(Item, Attributes);

    ILFree(Item);
    return Found;
}

static void Attributes(void)
{
    static const WCHAR Key[] = L"HKCR\\CLSID\\" CLASS_TEXT L"\\ShellFolder";
    static const BYTE Binary[] = { 0x00, 0x00, 0x00, 0x20 }, Block[32] = { 1, 2, 3 };
    DWORD Value = 0xffffffff;

    HOST_CHECK(!FolderAttributes(&Value));
    RegistryNumber(Key, L"Attributes", SFGAO_FOLDER | SFGAO_CANLINK);
    HOST_CHECK(FolderAttributes(&Value) && Value == (SFGAO_FOLDER | SFGAO_CANLINK));
    Forget();
    RegistryData(Key, L"Attributes", REG_BINARY, Binary, sizeof(Binary));
    Value = 0xffffffff;
    HOST_CHECK(FolderAttributes(&Value) && Value == SFGAO_FOLDER);
    Forget();

    /* Neither value has to be a number */
    RegistryData(Key, L"CallForAttributes", REG_BINARY, Block, sizeof(Block));
    RegistryNumber(Key, L"Attributes", SFGAO_FOLDER);
    Value = 0xffffffff;
    HOST_CHECK(FolderAttributes(&Value) && Value == SFGAO_FOLDER);
    Forget();
    RegistryData(Key, L"CallForAttributes", REG_BINARY, Block, sizeof(Block));
    RegistryData(Key, L"Attributes", REG_BINARY, Block, sizeof(Block));
    HOST_CHECK(!FolderAttributes(&Value));
    Forget();
}

/* The size of the buffer includes the end of the text */
static void Fields(void)
{
    struct { WCHAR Text[4]; } *Small = (decltype(Small))malloc(sizeof(*Small));
    struct { char Text[4]; } *SmallA = (decltype(SmallA))malloc(sizeof(*SmallA));

    HOST_CHECK(ParseFieldW(L"ab,cd", 1, Small->Text, 4) && !wcscmp(Small->Text, L"ab"));
    HOST_CHECK(ParseFieldW(L"ab,cd", 2, Small->Text, 4) && !wcscmp(Small->Text, L"cd"));
    HOST_CHECK(!ParseFieldW(L"ab,cd", 3, Small->Text, 4));
    HOST_CHECK(ParseFieldW(L"ab,cde", 2, Small->Text, 4) && !wcscmp(Small->Text, L"cde"));
    HOST_CHECK(ParseFieldW(L"ab,cdef", 2, Small->Text, 4) && !wcscmp(Small->Text, L"cde"));
    HOST_CHECK(ParseFieldW(L"abcdefgh", 1, Small->Text, 1) && !Small->Text[0]);
    HOST_CHECK(ParseFieldA("ab,cde", 2, SmallA->Text, 4) && !strcmp(SmallA->Text, "cde"));
    HOST_CHECK(ParseFieldA("ab,cdef", 2, SmallA->Text, 4) && !strcmp(SmallA->Text, "cde"));
    free(Small);
    free(SmallA);
}

int main(int Count, char **Arguments)
{
    static const struct { const char *Name; void (*Run)(void); } Parts[] =
    {
        { "types", Types }, { "verbs", DefaultVerbs }, { "names", Names }, { "shellicons", ShellIcons }, { "attributes", Attributes },
        { "commands", Commands }, { "icons", IconTexts }, { "longclass", IconOfLongClass }, { "fields", Fields }
    };

    for (unsigned Index = 0; Index < _countof(Parts); Index++)
    {
        if (Count < 2 || !strcmp(Arguments[1], Parts[Index].Name))
            Parts[Index].Run();
    }
    return HOST_CHECK_DONE();
}
