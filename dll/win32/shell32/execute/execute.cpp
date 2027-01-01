/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The way of a request from the name or item to its start, and what the caller gets back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

/* An error and the instance below 33 that stands for it. The first line of an instance is its own error */
static const struct
{
    DWORD Error;
    BYTE Instance;
} InstanceErrors[] =
{
    { ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
    { ERROR_PATH_NOT_FOUND, SE_ERR_PNF },
    { ERROR_BAD_PATHNAME, SE_ERR_PNF },
    { ERROR_BAD_NETPATH, SE_ERR_PNF },
    { ERROR_PATH_BUSY, SE_ERR_PNF },
    { ERROR_NO_NET_OR_BAD_PATH, SE_ERR_PNF },
    { ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED },
    { ERROR_NOT_ENOUGH_MEMORY, SE_ERR_OOM },
    { ERROR_OUTOFMEMORY, SE_ERR_OOM },
    { ERROR_OLD_WIN_VERSION, 10 },
    { ERROR_APP_WRONG_OS, 12 },
    { ERROR_RMODE_APP, 15 },
    { ERROR_SINGLE_INSTANCE_APP, 16 },
    { ERROR_INVALID_DLL, 20 },
    { ERROR_SHARING_VIOLATION, SE_ERR_SHARE },
    { ERROR_DDE_FAIL, SE_ERR_DDEFAIL },
    { ERROR_DDE_FAIL, SE_ERR_DDETIMEOUT },
    { ERROR_DDE_FAIL, SE_ERR_DDEBUSY },
    { ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC },
    { ERROR_DLL_NOT_FOUND, SE_ERR_DLLNOTFOUND },
};

HRESULT SH32_InvokeOpenWith(_In_ PCWSTR Path, _In_ LPCMINVOKECOMMANDINFO Info, _Out_ HANDLE *Process);

DWORD ErrorOfInstance(HINSTANCE Instance)
{
    for (UINT i = 0; i < _countof(InstanceErrors); i++)
    {
        if ((UINT_PTR)Instance == InstanceErrors[i].Instance)
            return InstanceErrors[i].Error;
    }
    return ERROR_SUCCESS;
}

HINSTANCE InstanceOfError(DWORD Error)
{
    if (Error == ERROR_SUCCESS)
        return (HINSTANCE)42;
    for (UINT i = 0; i < _countof(InstanceErrors); i++)
    {
        if (Error == InstanceErrors[i].Error)
            return (HINSTANCE)(UINT_PTR)InstanceErrors[i].Instance;
    }
    return (HINSTANCE)SE_ERR_ACCESSDENIED;
}

/* Objects that only say that they failed often leave the reason behind as the last error */
DWORD ErrorOfResult(HRESULT hr)
{
    const DWORD Last = GetLastError();

    if (SUCCEEDED(hr))
        return ERROR_SUCCESS;
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32 && HRESULT_CODE(hr))
        return HRESULT_CODE(hr);
    if (hr == E_FAIL)
        return Last ? Last : ERROR_ACCESS_DENIED;
    return hr;
}

CStringW GetFullPath(PCWSTR Path)
{
    CStringW Full;
    DWORD Size, Length;

    for (Size = MAX_PATH;; Size = Length + 1)
    {
        Length = GetFullPathNameW(Path, Size, Full.GetBuffer(Size), NULL);
        Full.ReleaseBufferSetLength(Length < Size ? Length : 0);
        if (Length < Size)
            return Full;
    }
}

/* A folder that is not there does not stop the program. It gets the closest one that exists */
static CStringW ChooseDirectory(PCWSTR Directory)
{
    WCHAR Windows[MAX_PATH];
    CStringW Full;

    if (!*Directory)
        return GetFullPath(L".");
    Full = GetFullPath(Directory);
    if (PathIsDirectoryW(Full))
        return Full;
    if (PathIsRelativeW(Directory))
        return GetFullPath(L".");
    if (PathGetDriveNumberW(Full) < 0)
        return Full;
    Full = Full.Left(3);
    if (PathIsDirectoryW(Full) || !GetWindowsDirectoryW(Windows, _countof(Windows)))
        return Full;
    return Windows;
}

static BOOL IsObjectName(PCWSTR Name)
{
    return !StrCmpNIW(Name, L"shell:", 6) || !StrCmpNW(Name, L"::{", 3);
}

/* The class of an object outside of the file system, which is the last part of its name */
static CStringW GetObjectClass(PCWSTR Name)
{
    PCWSTR Slash = wcsrchr(Name, L'\\'), Last = Slash ? Slash + 1 : Name;
    CStringW Class;

    if (!StrCmpNW(Last, L"::{", 3) && wcslen(Last) == CHARS_IN_GUID + 1)
        Class = L"CLSID\\" + CStringW(Last + 2);
    return Class;
}

CExecution::CExecution(SHELLEXECUTEINFOW *Info, PROCESS_STARTER Starter) :
    m_Info(Info),
    m_Starter(Starter),
    m_Verb(Info->lpVerb),
    m_Name(Info->lpFile),
    m_Parameters(Info->lpParameters),
    m_CallerDirectory(Info->lpDirectory),
    m_Items(NULL),
    m_Reason(ERROR_SUCCESS)
{
    if (Has(SEE_MASK_DOENVSUBST))
    {
        m_Name = ExpandVariables(m_Name);
        m_CallerDirectory = ExpandVariables(m_CallerDirectory);
    }
    m_Directory = ChooseDirectory(m_CallerDirectory);
    if (Has(SEE_MASK_IDLIST))
        m_Items = (PCIDLIST_ABSOLUTE)Info->lpIDList;

    if (!Info->lpFile && !m_Items && m_CallerDirectory.IsEmpty())
    {
        WCHAR Documents[MAX_PATH];

        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT, Documents)))
            m_Name = Documents;
    }
    if (m_Name.GetLength() > 1 && m_Name[0] == L'"' && m_Name[m_Name.GetLength() - 1] == L'"')
        m_Name = m_Name.Mid(1, m_Name.GetLength() - 2);
    if (m_Name.IsEmpty())
        m_Name = m_Directory;
    if (m_Name.GetLength() == 2 && PathGetDriveNumberW(m_Name) >= 0)
        m_Name += L'\\';
}

/* The name of a link takes the place of the name of a class, but not that of a key */
BOOL CExecution::IsClassRequest() const
{
    if (Has(SEE_MASK_CLASSKEY))
        return TRUE;
    return Has(SEE_MASK_CLASSNAME) && !Has(SEE_MASK_HASLINKNAME);
}

COMMAND_VALUES CExecution::GetValues(PCWSTR File) const
{
    COMMAND_VALUES Values = { File, m_Parameters, m_Directory, m_Items, m_Info->nShow };

    if (Has(SEE_MASK_HOTKEY))
        Values.Hotkey = m_Info->dwHotKey;
    return Values;
}

DWORD CExecution::Run()
{
    if (Has(SEE_MASK_INVOKEIDLIST))
        return RunMenuVerb();
    if (IsClassRequest())
        return RunClass();
    if (m_Items)
        return RunItems();
    return RunName();
}

/* The key of the caller stays open, a key that is opened here belongs to Own */
DWORD CExecution::OpenRequestedClass(CRegKey &Own, HKEY &Class) const
{
    PCWSTR Name = m_Info->lpClass;

    if (Has(SEE_MASK_CLASSKEY))
    {
        Class = m_Info->hkeyClass;
        return Class ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    }
    if (StrIsNullOrEmpty(Name))
        return ERROR_INVALID_PARAMETER;
    if (*Name == L'.' ? FAILED(HCR_GetProgIdKeyOfExtension(Name, &Class, TRUE))
                      : RegOpenKeyExW(HKEY_CLASSES_ROOT, Name, 0, KEY_READ, &Class) != ERROR_SUCCESS)
    {
        return ERROR_NO_ASSOCIATION;
    }
    Own.Attach(Class);
    return ERROR_SUCCESS;
}

/* The path of a file URL. Any other text stays as it is */
static DWORD ConvertFileAddress(CStringW &Name)
{
    WCHAR Path[MAX_PATH];
    DWORD Size = _countof(Path);

    if (!UrlIsFileUrlW(Name))
        return ERROR_SUCCESS;
    if (FAILED(PathCreateFromUrlW(Name, Path, &Size, 0)))
        return ERROR_FILE_NOT_FOUND;
    Name = Path;
    return ERROR_SUCCESS;
}

/* The caller knows the class, so the file must be named in full. Only the commands of the class count, also for a link */
DWORD CExecution::RunClass()
{
    CComHeapPtr<WCHAR> ItemName;
    CStringW File(m_Name);
    CRegKey Own;
    HKEY Class;
    CLASS_VERB Verb;
    DWORD Error;

    Error = OpenRequestedClass(Own, Class);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (m_Items)
    {
        if (SUCCEEDED(SHGetNameFromIDList(m_Items, SIGDN_DESKTOPABSOLUTEPARSING, &ItemName)))
            File = ItemName;
    }
    else
    {
        Error = ConvertFileAddress(File);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!IsObjectName(File) && !PathIsURLW(File) && (PathIsRelativeW(File) || !PathFileExistsW(File)))
            return ERROR_FILE_NOT_FOUND;
    }

    Error = Verb.Open(Class, m_Verb);
    return Error == ERROR_SUCCESS ? RunVerb(Verb, File) : Error;
}

DWORD CExecution::RunItems()
{
    CComHeapPtr<WCHAR> Name;
    CStringW ClassName;
    CLASS_VERB Verb;
    DWORD Attributes;
    HRESULT hr;
    BOOL FileSystem;

    hr = SHGetNameFromIDList(m_Items, SIGDN_DESKTOPABSOLUTEPARSING, &Name);
    if (FAILED(hr))
        return ErrorOfResult(hr);
    Attributes = SHGetAttributes(NULL, m_Items, SFGAO_FOLDER | SFGAO_STREAM | SFGAO_FILESYSTEM);

    /* An object can have verbs of its own. One that is a folder is opened like all folders */
    ClassName = GetObjectClass(Name);
    if (!ClassName.IsEmpty() && (!IsDefaultVerb() || !(Attributes & SFGAO_FOLDER)))
    {
        CRegKey Class;

        if (Class.Open(HKEY_CLASSES_ROOT, ClassName, KEY_READ) == ERROR_SUCCESS && Verb.Open(Class, m_Verb) == ERROR_SUCCESS)
            return RunVerb(Verb, Name);
    }

    /* A file that can be browsed, such as an archive, is a folder if the class of the folders has the verb */
    FileSystem = (Attributes & (SFGAO_FILESYSTEM | SFGAO_STREAM)) == SFGAO_FILESYSTEM;
    if ((Attributes & (SFGAO_FOLDER | SFGAO_STREAM)) == (SFGAO_FOLDER | SFGAO_STREAM) &&
        FindFolderVerb(Name, FALSE, m_Verb, Verb) == ERROR_SUCCESS)
    {
        return RunVerb(Verb, Name);
    }
    if ((Attributes & (SFGAO_FOLDER | SFGAO_STREAM)) == SFGAO_FOLDER || IsObjectName(Name))
        return RunFolder(Name, FileSystem);

    if (PathIsURLW(Name) && !UrlIsFileUrlW(Name))
        return RunAddress(Name);
    /* Not every command needs the file of an item */
    Attributes = GetFileAttributesW(Name);
    return RunPath(Name, Attributes == INVALID_FILE_ATTRIBUTES ? 0 : Attributes);
}

DWORD CExecution::RunName()
{
    CStringW Path;
    DWORD Attributes, Error;

    if (IsObjectName(m_Name))
    {
        CComHeapPtr<ITEMIDLIST> Item;

        Error = ErrorOfResult(SHParseDisplayName(m_Name, NULL, &Item, 0, NULL));
        if (Error == ERROR_FILE_NOT_FOUND)
            return ERROR_PATH_NOT_FOUND;
        return Error == ERROR_SUCCESS ? RunMenuVerb(Item) : Error;
    }
    Error = ConvertFileAddress(m_Name);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (PathIsURLW(m_Name))
        return RunAddress(m_Name);

    Error = LocateFile(m_Name, m_Directory, Path, Attributes);
    if (Error == ERROR_SUCCESS)
        return RunPath(Path, Attributes);
    if (!StrCmpNIW(m_Name, L"www.", 4))
        return RunAddress(L"http://" + m_Name);
    return Error;
}

DWORD CExecution::RunPath(PCWSTR Path, DWORD Attributes)
{
    return Attributes & FILE_ATTRIBUTE_DIRECTORY ? RunFolder(Path, TRUE) : RunFile(Path);
}

DWORD CExecution::RunFile(PCWSTR File)
{
    const BOOL Open = IsDefaultVerb() || !m_Verb.CompareNoCase(L"open");
    PCWSTR Extension = PathFindExtensionW(File);
    CLASS_VERB Verb;
    DWORD Error;
    HKEY Key;

    if (RunLink(File, Error))
        return Error;
    if (*Extension && SUCCEEDED(HCR_GetProgIdKeyOfExtension(Extension, &Key, FALSE)))
    {
        CRegKey Class(Key);

        if (RunHandlers(Class, File, Error))
            return Error;
    }

    if (FindFileVerb(File, m_Verb, Verb) == ERROR_SUCCESS)
        return RunVerb(Verb, File);
    /* Programs start even where their class says nothing */
    if (Open && PathIsExeW(File))
        return RunProgram(File, m_Parameters);
    if (Open)
        m_Unassociated = File;
    return ERROR_NO_ASSOCIATION;
}

DWORD CExecution::RunFolder(PCWSTR Folder, BOOL FileSystem)
{
    WCHAR Explorer[MAX_PATH];
    CLASS_VERB Verb;

    if (FindFolderVerb(Folder, FileSystem, m_Verb, Verb) == ERROR_SUCCESS)
        return RunVerb(Verb, Folder);
    if (!IsDefaultVerb() && m_Verb.CompareNoCase(L"open") && m_Verb.CompareNoCase(L"explore"))
        return ERROR_NO_ASSOCIATION;
    if (!GetWindowsDirectoryW(Explorer, _countof(Explorer)) || !PathAppendW(Explorer, L"explorer.exe"))
        return ERROR_NO_ASSOCIATION;
    return RunProgram(Explorer, L"\"" + CStringW(Folder) + L"\"");
}

DWORD CExecution::RunAddress(PCWSTR Address)
{
    CLASS_VERB Verb;
    const DWORD Error = FindAddressVerb(Address, m_Verb, Verb);

    return Error == ERROR_SUCCESS ? RunVerb(Verb, Address) : Error;
}

/* Lets the user choose a program for a file that has none */
DWORD CExecution::RunOpenWith()
{
    CMINVOKECOMMANDINFO Info = { sizeof(Info) };

    Info.fMask = (m_Info->fMask & SEE_CMIC_COMMON_BASICFLAGS & ~CMIC_MASK_UNICODE) | CMIC_MASK_FLAG_NO_UI;
    Info.hwnd = m_Info->hwnd;
    Info.nShow = SW_SHOW;
    if (FAILED(SH32_InvokeOpenWith(m_Unassociated, &Info, Has(SEE_MASK_NOCLOSEPROCESS) ? &m_Info->hProcess : NULL)))
        return ERROR_NO_ASSOCIATION;
    return ERROR_SUCCESS;
}

static void ShowError(HWND Window, PCWSTR Name, DWORD Error)
{
    DWORD_PTR Arguments[] = { (DWORD_PTR)Name, 0, 0 };
    WCHAR Text[2048];

    if (Error == ERROR_NO_ASSOCIATION)
    {
        LoadStringW(shell32_hInstance, IDS_SHLEXEC_NOASSOC, Text, _countof(Text));
    }
    else if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ARGUMENT_ARRAY, NULL, Error, LANG_USER_DEFAULT, Text,
                             _countof(Text), (va_list *)Arguments))
    {
        StringCchPrintfW(Text, _countof(Text), L"%s\n0x%08X", Name, Error);
    }
    MessageBoxW(Window, Text, NULL, MB_ICONERROR);
}

/* A failure that the user knows of is ERROR_CANCELLED for the caller. Only the instance still has the reason */
DWORD CExecution::Report(DWORD Error)
{
    if (Error == ERROR_NO_ASSOCIATION && !m_Unassociated.IsEmpty() && !Has(SEE_MASK_FLAG_NO_UI))
        Error = RunOpenWith();
    m_Info->hInstApp = InstanceOfError(Error == ERROR_CANCELLED && m_Reason != ERROR_SUCCESS ? m_Reason : Error);
    if (Error == ERROR_SUCCESS || Error == ERROR_CANCELLED || Has(SEE_MASK_FLAG_NO_UI))
        return Error;
    ShowError(m_Info->hwnd, m_Name, Error);
    return ERROR_CANCELLED;
}

DWORD ExecuteRequest(SHELLEXECUTEINFOW *Info, PROCESS_STARTER Starter)
{
    DWORD Error;

    Info->hProcess = NULL;
    if (!RunHooks(Info, Error))
    {
        CExecution Execution(Info, Starter);

        Error = Execution.Report(Execution.Run());
    }
    else if (Error != ERROR_SUCCESS || (UINT_PTR)Info->hInstApp <= 32)
    {
        Info->hInstApp = InstanceOfError(Error);
    }
    SetLastError(Error);
    return Error;
}
