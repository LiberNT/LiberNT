/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS net command
 * FILE:            base/applications/network/net/cmdUse.c
 * PURPOSE:         net use: drive letters and device-less connections through the network
 *                  provider (mpr), which hands them to the SMB client's provider.
 *
 *                  net use
 *                  net use X: | *
 *                  net use [X: | *] \\server\share [password | *] [/user:[domain\]name]
 *                       [/persistent:YES|NO] [/savecred] [/smartcard]
 *                  net use {X: | \\server\share | *} /delete [/y]
 *
 *                  Without a letter the connection is device-less (WNetUseConnection with a
 *                  NULL local name): \\server\share resolves through the redirector and the
 *                  listing shows the connection. `* /delete` cancels every connection.
 */

#include "net.h"

#ifdef SMB_INTEGRATE_LANE_C
/* INTEGRATION HOOK (lane C): the account of /user: goes to the engine's credential store
 * (base/services/smbc/creds.h, compiled with SMBC_CREDS_STORE_ONLY); without the hook the
 * password is parsed and dropped and the engine's configured account connects */
#include "creds.h"
#endif

#define USE_PASSWORD_PROMPT  L"*"

static
DWORD
EnumerateConnections(LPCWSTR Local)
{
    DWORD dRet;
    HANDLE hEnum;
    LPNETRESOURCE lpRes;
    DWORD dSize = 0x10000;
    DWORD dCount = -1;
    LPNETRESOURCE lpCur;

    ConPrintf(StdOut, L"%s\t\t\t%s\t\t\t\t%s\n", L"Local", L"Remote", L"Provider");

    dRet = WNetOpenEnum(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &hEnum);
    if (dRet != WN_SUCCESS)
    {
        return dRet;
    }

    lpRes = HeapAlloc(GetProcessHeap(), 0, dSize);
    if (!lpRes)
    {
        WNetCloseEnum(hEnum);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    do
    {
        dSize = 0x10000;
        dCount = -1;

        ZeroMemory(lpRes, dSize);
        dRet = WNetEnumResource(hEnum, &dCount, lpRes, &dSize);
        if (dRet == WN_SUCCESS || dRet == WN_MORE_DATA)
        {
            lpCur = lpRes;
            for (; dCount; dCount--)
            {
                if (!Local || (lpCur->lpLocalName && _wcsicmp(lpCur->lpLocalName, Local) == 0))
                {
                    ConPrintf(StdOut, L"%s\t\t\t%s\t\t%s\n",
                              lpCur->lpLocalName ? lpCur->lpLocalName : L"",
                              lpCur->lpRemoteName ? lpCur->lpRemoteName : L"",
                              lpCur->lpProvider ? lpCur->lpProvider : L"");
                }

                lpCur++;
            }
        }
    } while (dRet != WN_NO_MORE_ENTRIES);

    HeapFree(GetProcessHeap(), 0, lpRes);
    WNetCloseEnum(hEnum);

    if (dRet == WN_NO_MORE_ENTRIES)
        return NO_ERROR;
    return dRet;
}

/* every connection cancelled: the listing of mpr, then WNetCancelConnection2 on each */
static
DWORD
DeleteAllConnections(VOID)
{
    DWORD dRet;
    HANDLE hEnum;
    LPNETRESOURCE lpRes;
    DWORD dSize = 0x10000;
    DWORD dCount;
    DWORD Index;
    INT Pass;

    dRet = WNetOpenEnum(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &hEnum);
    if (dRet != WN_SUCCESS)
    {
        return dRet;
    }

    lpRes = HeapAlloc(GetProcessHeap(), 0, dSize);
    if (!lpRes)
    {
        WNetCloseEnum(hEnum);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    /* a connection that will not cancel stays in the listing: stop after a few passes */
    for (Pass = 0; Pass < 8; Pass++)
    {
        dSize = 0x10000;
        dCount = -1;
        ZeroMemory(lpRes, dSize);
        dRet = WNetEnumResource(hEnum, &dCount, lpRes, &dSize);
        if (dRet != WN_SUCCESS && dRet != WN_MORE_DATA)
            break;
        for (Index = 0; Index < dCount; Index++)
        {
            LPCWSTR Name = lpRes[Index].lpLocalName;

            if (Name == NULL || Name[0] == 0)
                Name = lpRes[Index].lpRemoteName;
            if (Name != NULL)
                WNetCancelConnection2(Name, CONNECT_UPDATE_PROFILE, FALSE);
        }
    }

    HeapFree(GetProcessHeap(), 0, lpRes);
    WNetCloseEnum(hEnum);
    return NO_ERROR;
}

/* "X:", "X" or "X:\" */
static
BOOL
ValidateDeviceName(PWSTR DevName)
{
    return (DevName[0] && iswalpha(DevName[0]) &&
            (DevName[1] == 0 || (DevName[1] == L':' && (DevName[2] == 0 || (DevName[2] == L'\\' && DevName[3] == 0)))));
}

static
BOOL
IsRemoteName(PWSTR Name)
{
    size_t Len = wcslen(Name);

    /* \\server\share: at least two separators after the leading pair */
    return Len >= 4 && Name[0] == L'\\' && Name[1] == L'\\' &&
           Name[2] != L'\\' && wcschr(Name + 2, L'\\') != NULL && Name[Len - 1] != L'\\';
}

/* the password on the command line, or from the console when it is *: net use prompts for it */

INT
cmdUse(
    INT argc,
    WCHAR **argv)
{
    DWORD Status;
    BOOL Delete = FALSE, DeleteAll = FALSE, Redirect = FALSE, Persist = FALSE;
    PWSTR Local = NULL, Remote = NULL, Password = NULL, UserName = NULL;
    WCHAR Prompted[PWLEN + 1];
    PWSTR Positional[3];
    INT PositionalCount = 0;
    INT i;

    /* net use: the listing */
    if (argc == 2)
    {
        Status = EnumerateConnections(NULL);
        if (Status == NO_ERROR)
            PrintErrorMessage(ERROR_SUCCESS);
        else
            PrintErrorMessage(Status);

        return 0;
    }

    for (i = 2; i < argc; i++)
    {
        PWSTR Arg = argv[i];

        if (Arg[0] == L'/')
        {
            if (_wcsicmp(Arg, L"/DELETE") == 0 || _wcsicmp(Arg, L"/D") == 0)
                Delete = TRUE;
            else if (_wcsicmp(Arg, L"/YES") == 0 || _wcsicmp(Arg, L"/Y") == 0)
                ;
            else if (_wcsnicmp(Arg, L"/USER:", 6) == 0)
                UserName = Arg + 6;
            else if (_wcsnicmp(Arg, L"/PERSISTENT:", 12) == 0)
            {
                PWSTR Value = Arg + 12;

                if (_wcsicmp(Value, L"YES") == 0)
                    Persist = TRUE;
                else if (_wcsicmp(Value, L"NO") == 0)
                    Persist = FALSE;
                else
                {
                    PrintMessageStringV(3952, L"Persistent");
                    return 1;
                }
            }
            else if (_wcsicmp(Arg, L"/SAVECRED") == 0 || _wcsicmp(Arg, L"/SMARTCARD") == 0)
                ;
            else
            {
                PrintMessageStringV(3952, Arg);
                return 1;
            }
        }
        else
        {
            if (PositionalCount >= 3)
            {
                PrintMessageStringV(3952, Arg);
                return 1;
            }
            Positional[PositionalCount++] = Arg;
        }
    }

    /* the positionals: [local] remote [password], or remote [password], or local alone */
    if (PositionalCount == 0)
    {
        if (Delete)
        {
            PrintMessageStringV(3952, L"DeviceName");
            return 1;
        }
        Status = EnumerateConnections(NULL);
        if (Status == NO_ERROR)
            PrintErrorMessage(ERROR_SUCCESS);
        else
            PrintErrorMessage(Status);
        return 0;
    }

    if (wcscmp(Positional[0], L"*") == 0)
    {
        if (Delete)
            DeleteAll = TRUE;
        else
            Redirect = TRUE;
    }
    else if (ValidateDeviceName(Positional[0]))
        Local = Positional[0];
    else if (IsRemoteName(Positional[0]))
        Remote = Positional[0];
    else
    {
        PrintMessageStringV(3952, L"DeviceName");
        return 1;
    }

    if (Delete)
    {
        if (DeleteAll)
        {
            Status = DeleteAllConnections();
        }
        else
        {
            PWSTR Name = Local ? Local : Remote;

            if (Name == NULL || PositionalCount != 1)
            {
                PrintMessageStringV(3952, L"DeviceName");
                return 1;
            }
            Status = WNetCancelConnection2(Name, CONNECT_UPDATE_PROFILE, FALSE);
        }
        if (Status != NO_ERROR)
            PrintErrorMessage(Status);
        return Status;
    }

    /* the remote name */
    if (Remote == NULL)
    {
        /* net use X: lists that letter's connection */
        if (PositionalCount == 1 && Local != NULL)
        {
            Status = EnumerateConnections(Local);
            if (Status == NO_ERROR)
                PrintErrorMessage(ERROR_SUCCESS);
            else
                PrintErrorMessage(Status);
            return 0;
        }
        if (PositionalCount >= 2 && IsRemoteName(Positional[1]))
            Remote = Positional[1];
        else
        {
            PrintMessageStringV(3952, L"Name");
            return 1;
        }
    }

    /* the password: the positional after the remote name */
    if ((Remote == Positional[0] && PositionalCount >= 2) || (Remote == Positional[1] && PositionalCount >= 3))
        Password = Positional[Remote == Positional[0] ? 1 : 2];
    if (Password != NULL && wcscmp(Password, USE_PASSWORD_PROMPT) == 0)
    {
        ReadFromConsole(Prompted, PWLEN + 1, FALSE);
        ConPuts(StdOut, L"\n");
        Password = Prompted;
    }

    /* a password without a remote name is a syntax error */
    if (Password != NULL && Remote == NULL)
    {
        PrintMessageStringV(3952, L"Name");
        return 1;
    }

#ifdef SMB_INTEGRATE_LANE_C
    /* INTEGRATION HOOK (lane C): the account of /user: into the engine's credential store;
     * the provider records the user name, the engine connects with the stored account */
    if (UserName != NULL && wcslen(UserName) > 0)
    {
        CHAR Server[256], User[256], Domain[256], Secret[128];
        WCHAR ServerW[256], *Backslash;
        LPCWSTR UserW = UserName, DomainW = L"";
        int Result;

        wcsncpy(ServerW, Remote + 2, ARRAYSIZE(ServerW) - 1);
        ServerW[ARRAYSIZE(ServerW) - 1] = 0;
        Backslash = wcschr(ServerW, L'\\');
        if (Backslash != NULL)
            *Backslash = 0;
        Backslash = wcschr(UserName, L'\\');
        if (Backslash != NULL)
        {
            *Backslash = 0;
            DomainW = UserName;
            UserW = Backslash + 1;
        }
        WideCharToMultiByte(CP_UTF8, 0, ServerW, -1, Server, sizeof(Server), NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, UserW, -1, User, sizeof(User), NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, DomainW, -1, Domain, sizeof(Domain), NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, Password ? Password : L"", -1, Secret, sizeof(Secret), NULL, NULL);
        Result = SmbcCredsPut(Server, User, Domain, Secret, Persist ? 1 : 0);
        if (Result != 0)
            ConPrintf(StdErr, L"The account could not be stored (error %d); the engine's configured account connects\n", Result);
    }
#endif

    {
        NETRESOURCE NetResource = { 0 };
        WCHAR Access[256];
        DWORD OutFlags = 0, Size = ARRAYSIZE(Access);

        NetResource.dwType = RESOURCETYPE_DISK;
        NetResource.lpLocalName = Local;
        NetResource.lpRemoteName = Remote;
        NetResource.lpComment = L"";
        NetResource.lpProvider = NULL;

        /* CONNECT_UPDATE_PROFILE makes mpr remember the connection under HKCU\Network\<letter>:
         * it indexes the letter, so a device-less connection never carries it */
        Status = WNetUseConnection(NULL, &NetResource, Password, UserName,
                                   (Redirect ? CONNECT_REDIRECT : 0) |
                                   ((Persist && Local != NULL) ? CONNECT_UPDATE_PROFILE : 0),
                                   Access, &Size, &OutFlags);
        if (Redirect && Status == NO_ERROR && (OutFlags & CONNECT_LOCALDRIVE))
            PrintMessageStringV(3919, Remote, Access);
        else if (Status != NO_ERROR)
            PrintErrorMessage(Status);
        else if (Remote && !Local)
            ConPuts(StdOut, L"The command completed successfully.\n");

        return Status;
    }
}
