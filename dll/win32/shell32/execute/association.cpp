/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file, the class and the verb that a request is about
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

#define APP_PATHS L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\"

/* The longest name that still has room for an extension */
#define LONGEST_NAME (MAX_PATH - 5)

/* A text of any length. Variables are replaced where the value says that it has some */
DWORD ReadRegistryText(HKEY Key, PCWSTR SubKey, PCWSTR Value, CStringW &Text)
{
    DWORD Room = 512, Size, Error;

    for (;;)
    {
        Size = Room;
        Error = RegGetValueW(Key, SubKey, Value, RRF_RT_REG_SZ, NULL, Text.GetBuffer(Room / sizeof(WCHAR)), &Size);
        if (Error == ERROR_SUCCESS)
            Text.ReleaseBuffer();
        else
            Text.ReleaseBufferSetLength(0);
        if (Error != ERROR_MORE_DATA)
            return Error;
        Room = max(Size, 2 * Room);
    }
}

/* What the user registered comes first, but no elevated program trusts it */
static BOOL ReadAppPath(PCWSTR Name, PCWSTR Value, CStringW &Text)
{
    CStringW Key(APP_PATHS);
    DWORD Error = ERROR_FILE_NOT_FOUND;

    Key += Name;
    if (!IsElevated())
        Error = ReadRegistryText(HKEY_CURRENT_USER, Key, Value, Text);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ReadRegistryText(HKEY_LOCAL_MACHINE, Key, Value, Text);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Text.Trim(L"\"");
    return !Text.IsEmpty();
}

/* A program that is registered under its name, wherever it is. The extension of a program can be left out */
BOOL FindAppPath(PCWSTR Name, CStringW &Program)
{
    CStringW Key(Name);

    if (Key.IsEmpty())
        return FALSE;
    if (!*PathFindExtensionW(Name))
        Key += L".exe";
    return ReadAppPath(Key, NULL, Program);
}

/* The folders that a program wants in its search path */
CStringW GetAppFolders(PCWSTR Program)
{
    CStringW Folders;

    ReadAppPath(PathFindFileNameW(Program), L"Path", Folders);
    return Folders;
}

DWORD CLASS_VERB::Open(HKEY Class, PCWSTR Verb)
{
    WCHAR Default[MAX_PATH];
    CStringW Text;

    HasDelegate = HasStartedMessage = FALSE;
    if (StrIsNullOrEmpty(Verb))
    {
        /* FIXME: a class that names a verb it does not have gets another one instead of no verb */
        if (!HCR_GetDefaultVerbW(Class, NULL, Default, _countof(Default)))
            return ERROR_NO_ASSOCIATION;
        Verb = Default;
    }
    Name = Verb;
    if (Key.Open(Class, L"shell\\" + Name, KEY_READ) != ERROR_SUCCESS)
        return ERROR_NO_ASSOCIATION;

    ReadRegistryText(Key, L"command", NULL, Command);
    if (ReadRegistryText(Key, L"command", L"DelegateExecute", Text) == ERROR_SUCCESS)
        HasDelegate = SUCCEEDED(CLSIDFromString(Text, &Delegate));
    ReadRegistryText(Key, L"ddeexec", NULL, Message);
    if (!Message.IsEmpty())
    {
        ReadRegistryText(Key, L"ddeexec\\application", NULL, Application);
        ReadRegistryText(Key, L"ddeexec\\topic", NULL, Topic);
        HasStartedMessage = ReadRegistryText(Key, L"ddeexec\\ifexec", NULL, StartedMessage) == ERROR_SUCCESS;
    }
    return HasDelegate || !Command.IsEmpty() || !Message.IsEmpty() ? ERROR_SUCCESS : ERROR_NO_ASSOCIATION;
}

static DWORD OpenVerbOf(PCWSTR ClassName, PCWSTR Verb, CLASS_VERB &Found)
{
    CRegKey Class;

    if (Class.Open(HKEY_CLASSES_ROOT, ClassName, KEY_READ) != ERROR_SUCCESS)
        return ERROR_NO_ASSOCIATION;
    return Found.Open(Class, Verb);
}

/* The class of the file has the first word, then the classes that it shares with other files */
DWORD FindFileVerb(PCWSTR File, PCWSTR Verb, CLASS_VERB &Found)
{
    const CStringW Shared(L"SystemFileAssociations\\");
    const BOOL Default = StrIsNullOrEmpty(Verb);
    PCWSTR Extension = PathFindExtensionW(File);
    PERCEIVEDFLAG Flags = PERCEIVEDFLAG_UNDEFINED;
    CComHeapPtr<WCHAR> Kind;
    PERCEIVED Type;
    CRegKey Class;
    HKEY Key;

    const BOOL HasKind = *Extension && SUCCEEDED(AssocGetPerceivedType(Extension, &Type, &Flags, &Kind));

    if (*Extension && SUCCEEDED(HCR_GetProgIdKeyOfExtension(Extension, &Key, TRUE)))
        Class.Attach(Key);
    else if (Default || (!HasKind && !StrCmpIW(Verb, L"open")))
        return ERROR_NO_ASSOCIATION; /* The user has to choose a program */
    else
        Class.Open(HKEY_CLASSES_ROOT, L"Unknown", KEY_READ);
    if (Class.m_hKey && Found.Open(Class, Verb) == ERROR_SUCCESS)
        return ERROR_SUCCESS;

    /* No shared class may make another verb than this one the default */
    if (Default)
        Verb = L"open";
    if (*Extension && OpenVerbOf(Shared + Extension, Verb, Found) == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    /* A kind that the system cannot show itself has a name, but no verbs */
    if (HasKind && (Flags & PERCEIVEDFLAG_NATIVESUPPORT) && OpenVerbOf(Shared + (PCWSTR)Kind, Verb, Found) == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    if (Default)
        return ERROR_NO_ASSOCIATION;
    if (OpenVerbOf(L"*", Verb, Found) == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    return OpenVerbOf(L"AllFilesystemObjects", Verb, Found);
}

DWORD FindFolderVerb(PCWSTR Folder, BOOL FileSystem, PCWSTR Verb, CLASS_VERB &Found)
{
    const BOOL Drive = FileSystem && PathIsRootW(Folder) && !PathIsUNCW(Folder);

    if (!StrIsNullOrEmpty(Verb) && FileSystem &&
        OpenVerbOf(Drive ? L"Drive" : L"Directory", Verb, Found) == ERROR_SUCCESS)
    {
        return ERROR_SUCCESS;
    }
    if (OpenVerbOf(L"Folder", Verb, Found) == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    if (StrIsNullOrEmpty(Verb) || !FileSystem || Drive)
        return ERROR_NO_ASSOCIATION;
    return OpenVerbOf(L"AllFilesystemObjects", Verb, Found);
}

/* Only a scheme that says so may start a program for an address, the one that the user chose if there is one */
DWORD FindAddressVerb(PCWSTR Address, PCWSTR Verb, CLASS_VERB &Found)
{
    PCWSTR End = wcschr(Address, L':');
    WCHAR Choice[MAX_PATH];
    CStringW Scheme;
    CRegKey Class;

    if (!End)
        return ERROR_NO_ASSOCIATION;
    Scheme.SetString(Address, (INT)(End - Address));
    if (Class.Open(HKEY_CLASSES_ROOT, Scheme, KEY_READ) != ERROR_SUCCESS ||
        Class.QueryValue(L"URL Protocol", NULL, NULL, NULL) != ERROR_SUCCESS)
    {
        return ERROR_NO_ASSOCIATION;
    }
    if (HCR_GetUrlUserChoiceProgIdW(Scheme, Choice, _countof(Choice)))
        return OpenVerbOf(Choice, Verb, Found);
    return Found.Open(Class, Verb);
}

/* A name without an extension can stand for a program or a link */
static DWORD ProbeFile(CStringW &Path, DWORD &Attributes)
{
    WCHAR Program[MAX_PATH], Root[] = L"A:\\";
    INT Drive;
    DWORD Error;

    Attributes = GetFileAttributesW(Path);
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        return ERROR_SUCCESS;
    Error = GetLastError();

    if (Path.GetLength() <= LONGEST_NAME && !*PathFindExtensionW(Path))
    {
        StringCchCopyW(Program, _countof(Program), Path);
        if (PathFileExistsDefExtW(Program, WHICH_DEFAULT))
        {
            Path = Program;
            Attributes = GetFileAttributesW(Path);
            return ERROR_SUCCESS;
        }
    }

    Drive = PathGetDriveNumberW(Path);
    if (Drive >= 0)
    {
        Root[0] += Drive;
        if (GetDriveTypeW(Root) == DRIVE_NO_ROOT_DIR)
            return ERROR_INVALID_DRIVE;
    }
    return Error == ERROR_ACCESS_DENIED || Error == ERROR_NOT_READY || (PathIsUNCW(Path) && Error) ? Error : ERROR_FILE_NOT_FOUND;
}

/* A registered program, a file in the folder of the caller, or one of the search path, in this order */
DWORD LocateFile(PCWSTR Name, PCWSTR Directory, CStringW &Path, DWORD &Attributes)
{
    PCWSTR Folders[] = { Directory, NULL };
    WCHAR Found[MAX_PATH];
    const BOOL Plain = PathIsFileSpecW(Name);
    DWORD Error;

    if (Plain && FindAppPath(Name, Path))
        return ProbeFile(Path, Attributes);

    if (PathIsRelativeW(Name))
    {
        Path = Directory;
        if (Path.IsEmpty() || Path[Path.GetLength() - 1] != L'\\')
            Path += L'\\';
        Path += Name;
        Path = GetFullPath(Path);
    }
    else
    {
        Path = GetFullPath(Name);
    }
    if (Path.IsEmpty())
        return ERROR_FILE_NOT_FOUND;
    Error = ProbeFile(Path, Attributes);
    if (Error == ERROR_SUCCESS || !Plain || wcslen(Name) > LONGEST_NAME)
        return Error;

    StringCchCopyW(Found, _countof(Found), Name);
    if (!PathFindOnPathExW(Found, Folders, *PathFindExtensionW(Name) ? 0 : WHICH_DEFAULT))
        return ERROR_FILE_NOT_FOUND;
    Path = Found;
    Attributes = GetFileAttributesW(Path);
    return ERROR_SUCCESS;
}

/*
 * FindExecutable tells which program opens a file. It takes the short name of the file where it has one,
 * so that only the first characters of a long extension count.
 */
static UINT_PTR FindProgramOf(PCWSTR File, PCWSTR Directory, PWSTR Result)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH], Full[MAX_PATH], Short[MAX_PATH];
    PCWSTR Folders[] = { Folder, NULL };
    DWORD Size;
    BOOL Quoted;

    if (StrIsNullOrEmpty(Directory))
        Directory = L".";
    Size = GetFullPathNameW(Directory, _countof(Folder), Folder, NULL);
    if (!Size || Size >= _countof(Folder) || !File || FAILED(StringCchCopyW(Path, _countof(Path), File)))
        return SE_ERR_FNF;
    if (!*Path)
        return SE_ERR_NOASSOC;

    Quoted = *Path == L'"';
    PathUnquoteSpacesW(Path);
    if (!PathCombineW(Full, Folder, Path))
        return SE_ERR_FNF;
    Size = Quoted ? 0 : GetShortPathNameW(Full, Short, _countof(Short));
    if (Size && Size < _countof(Short))
        StringCchCopyW(Path, _countof(Path), Short);
    if (!PathResolveW(Path, Folders, PRF_TRYPROGRAMEXTENSIONS | PRF_FIRSTDIRDEF))
        return SE_ERR_FNF;

    if (!PathIsExeW(Path))
    {
        Size = _countof(Short);
        if (FAILED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, Path, NULL, Short, &Size)))
            return SE_ERR_NOASSOC;
        StringCchCopyW(Path, _countof(Path), Short);
    }
    StringCchCopyW(Result, MAX_PATH, Path);
    return 42;
}

HINSTANCE WINAPI FindExecutableW(LPCWSTR File, LPCWSTR Directory, LPWSTR Result)
{
    *Result = UNICODE_NULL;
    return (HINSTANCE)FindProgramOf(File, Directory, Result);
}

HINSTANCE WINAPI FindExecutableA(LPCSTR File, LPCSTR Directory, LPSTR Result)
{
    WCHAR Program[MAX_PATH];
    HINSTANCE Instance;

    Instance = FindExecutableW(File ? (PCWSTR)CStringW(File) : NULL, Directory ? (PCWSTR)CStringW(Directory) : NULL, Program);
    if (!WideCharToMultiByte(CP_ACP, 0, Program, -1, Result, MAX_PATH, NULL, NULL))
        *Result = ANSI_NULL;
    return Instance;
}
