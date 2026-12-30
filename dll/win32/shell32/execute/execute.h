/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request to start a program, a document, a folder or an item, and the parts that carry it out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "precomp.h"

/* What a 16-bit host gives to start its programs itself. The result is an instance or an error below 33 */
typedef DWORD (WINAPI *PROCESS_STARTER)(LPCSTR CommandLine, WORD Show, LPCSTR Directory);

/* What the placeholders of a command stand for */
struct COMMAND_VALUES
{
    PCWSTR File;
    PCWSTR Parameters;
    PCWSTR Directory;
    PCIDLIST_ABSOLUTE Items;
    INT Show;
    DWORD Hotkey;
    /* The item list that went into the command. The program frees it */
    HANDLE SharedItems;
};

/* A verb of a class, with what its key says about it */
struct CLASS_VERB
{
    CRegKey Key;
    CStringW Name;
    CStringW Command;
    CLSID Delegate;
    BOOL HasDelegate;
    CStringW Message, StartedMessage, Application, Topic;
    BOOL HasStartedMessage;

    DWORD Open(HKEY Class, PCWSTR Verb);
};

EXTERN_C BOOL PathIsExeW(LPCWSTR Path);

CStringW GetFullPath(PCWSTR Path);
CStringW ExpandVariables(PCWSTR Text);
CStringW ExpandCommand(PCWSTR Template, COMMAND_VALUES &Values);

DWORD ReadRegistryText(HKEY Key, PCWSTR SubKey, PCWSTR Value, CStringW &Text);
DWORD ReadAppPath(PCWSTR Name, PCWSTR Value, CStringW &Text);
BOOL FindAppPath(PCWSTR Name, CStringW &Program);
CStringW GetAppFolders(PCWSTR Program);
DWORD LocateFile(PCWSTR Name, PCWSTR Directory, CStringW &Path, DWORD &Attributes);
DWORD FindFileVerb(PCWSTR File, PCWSTR Verb, CLASS_VERB &Found);
DWORD FindFolderVerb(PCWSTR Folder, BOOL FileSystem, PCWSTR Verb, CLASS_VERB &Found);
DWORD FindAddressVerb(PCWSTR Address, PCWSTR Verb, CLASS_VERB &Found);

DWORD ErrorOfResult(HRESULT hr);
DWORD ErrorOfInstance(HINSTANCE Instance);
HINSTANCE InstanceOfError(DWORD Error);

BOOL IsElevated(void);
BOOL IsRunDll(void);
BOOL RunHooks(SHELLEXECUTEINFOW *Info, DWORD &Error);
DWORD ExecuteRequest(SHELLEXECUTEINFOW *Info, PROCESS_STARTER Starter);

/* While it exists, a process that this thread starts for a menu goes to the request that ran the menu */
class CProcessReceiver
{
public:
    CProcessReceiver(HANDLE *Process);
    ~CProcessReceiver();
    static BOOL Accept(HANDLE Process);

private:
    HANDLE *m_Previous;
};

class CExecution
{
public:
    CExecution(SHELLEXECUTEINFOW *Info, PROCESS_STARTER Starter);

    DWORD Run();
    DWORD Report(DWORD Error);

private:
    SHELLEXECUTEINFOW *m_Info;
    PROCESS_STARTER m_Starter;
    CStringW m_Verb, m_Name, m_Parameters;
    /* The working directory of the program, and what the caller gave for it */
    CStringW m_Directory, m_CallerDirectory;
    PCIDLIST_ABSOLUTE m_Items;
    /* Somebody else has told the user about the failure */
    BOOL m_Reported;
    /* A file that no program is registered for */
    CStringW m_Unassociated;

    BOOL Has(ULONG Mask) const { return (m_Info->fMask & Mask) == Mask; }
    BOOL IsDefaultVerb() const { return m_Verb.IsEmpty(); }
    BOOL IsClassRequest() const;

    /* execute.cpp */
    DWORD OpenRequestedClass(CRegKey &Own, HKEY &Class) const;
    DWORD RunClass();
    DWORD RunItems();
    DWORD RunName();
    DWORD RunPath(PCWSTR Path, DWORD Attributes);
    DWORD RunFile(PCWSTR File);
    DWORD RunFolder(PCWSTR Folder, BOOL FileSystem);
    DWORD RunAddress(PCWSTR Address);
    DWORD RunOpenWith();
    COMMAND_VALUES GetValues(PCWSTR File) const;

    /* menuverbs.cpp */
    BOOL RunHandlers(HKEY Class, PCWSTR File, DWORD &Error);
    HRESULT RunHandler(REFCLSID ClassId, HKEY Class, IDataObject *Object);
    DWORD RunMenuVerb();
    DWORD RunMenuVerb(PCIDLIST_ABSOLUTE Item);
    DWORD RunDelegate(CLASS_VERB &Verb, PCWSTR File);

    /* link.cpp */
    BOOL RunLink(PCWSTR File, DWORD &Error);

    /* dde.cpp */
    BOOL Converse(const CLASS_VERB &Verb, PCWSTR Program, PCWSTR File, BOOL Started);

    /* process.cpp */
    DWORD RunVerb(CLASS_VERB &Verb, PCWSTR File);
    DWORD RunProgram(PCWSTR Program, PCWSTR Parameters);
    DWORD StartProcess(PCWSTR Program, CStringW &CommandLine, DWORD InputWait);
};
