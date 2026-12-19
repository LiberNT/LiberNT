/*
 * sethc_cmdline_probe: records how Windows 11 starts sethc.exe for the
 * accessibility shortcuts (LiberNT/LiberNT#1015).
 *
 * LiberNT starts "sethc.exe confirm|save|secure <SPI_SET* action>", its own
 * command line, until this runs. For every sethc.exe that starts while the
 * probe runs, it logs the command line, the account and integrity level it
 * runs as, its session, and the process that started it. That tells whether
 * LiberNT should mirror Windows' arguments and what identity sethc gets on the
 * lock screen.
 *
 * Run it ELEVATED (sethc.exe on the lock screen runs as SYSTEM). It only
 * watches; it changes no setting. Leave it running while you lock the screen.
 *
 * Output: console and sethc_cmdline_probe_log.txt.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <sddl.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>

/*
 * ProcessCommandLineInformation, documented for NtQueryInformationProcess
 * (Windows 8.1 and later); the result is a UNICODE_STRING followed by its text.
 */
#define PROCESS_COMMAND_LINE_INFORMATION 60

typedef struct _PROBE_UNICODE_STRING
{
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
} PROBE_UNICODE_STRING;

typedef LONG (NTAPI *NT_QUERY_INFORMATION_PROCESS)(HANDLE, ULONG, PVOID, ULONG, PULONG);

#define MAX_SEEN 256

static FILE *g_Log;
static NT_QUERY_INFORMATION_PROCESS g_NtQueryInformationProcess;
static DWORD g_Seen[MAX_SEEN];
static UINT g_SeenCount;
static volatile LONG g_Stop;

static void
Log(const char *Format, ...)
{
    va_list Args;
    SYSTEMTIME Now;

    GetLocalTime(&Now);
    printf("%02u:%02u:%02u.%03u ", Now.wHour, Now.wMinute, Now.wSecond, Now.wMilliseconds);
    va_start(Args, Format);
    vprintf(Format, Args);
    va_end(Args);
    if (g_Log)
    {
        fprintf(g_Log, "%02u:%02u:%02u.%03u ", Now.wHour, Now.wMinute, Now.wSecond, Now.wMilliseconds);
        va_start(Args, Format);
        vfprintf(g_Log, Format, Args);
        va_end(Args);
        fflush(g_Log);
    }
    fflush(stdout);
}

static BOOL
AlreadySeen(DWORD Pid)
{
    UINT i;

    for (i = 0; i < g_SeenCount; i++)
    {
        if (g_Seen[i] == Pid)
            return TRUE;
    }
    if (g_SeenCount < MAX_SEEN)
        g_Seen[g_SeenCount++] = Pid;
    return FALSE;
}

static void
CommandLineOf(HANDLE hProcess, WCHAR *Out, DWORD OutChars)
{
    BYTE Buffer[4096];
    PROBE_UNICODE_STRING *Str = (PROBE_UNICODE_STRING *)Buffer;
    ULONG Returned = 0;

    lstrcpynW(Out, L"(not available)", OutChars);
    if (!g_NtQueryInformationProcess ||
        g_NtQueryInformationProcess(hProcess, PROCESS_COMMAND_LINE_INFORMATION, Buffer, sizeof(Buffer), &Returned) < 0)
    {
        return;
    }
    _snwprintf(Out, OutChars, L"%.*s", (int)(Str->Length / sizeof(WCHAR)), Str->Buffer);
    Out[OutChars - 1] = 0;
}

static void
IdentityOf(HANDLE hProcess, WCHAR *Account, DWORD AccountChars, WCHAR *Integrity, DWORD IntegrityChars)
{
    BYTE Buffer[512];
    HANDLE hToken;
    DWORD Size;
    WCHAR Name[128], Domain[128];
    DWORD NameChars = ARRAYSIZE(Name), DomainChars = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    LPWSTR Sid;

    lstrcpynW(Account, L"(unknown)", AccountChars);
    lstrcpynW(Integrity, L"(unknown)", IntegrityChars);
    if (!OpenProcessToken(hProcess, TOKEN_QUERY, &hToken))
        return;

    if (GetTokenInformation(hToken, TokenUser, Buffer, sizeof(Buffer), &Size))
    {
        PSID User = ((TOKEN_USER *)Buffer)->User.Sid;

        if (LookupAccountSidW(NULL, User, Name, &NameChars, Domain, &DomainChars, &Use))
            _snwprintf(Account, AccountChars, L"%s\\%s", Domain, Name);
        else if (ConvertSidToStringSidW(User, &Sid))
        {
            lstrcpynW(Account, Sid, AccountChars);
            LocalFree(Sid);
        }
    }
    if (GetTokenInformation(hToken, TokenIntegrityLevel, Buffer, sizeof(Buffer), &Size) &&
        ConvertSidToStringSidW(((TOKEN_MANDATORY_LABEL *)Buffer)->Label.Sid, &Sid))
    {
        /* S-1-16-4096 low, 8192 medium, 12288 high, 16384 system */
        lstrcpynW(Integrity, Sid, IntegrityChars);
        LocalFree(Sid);
    }
    CloseHandle(hToken);
}

static void
ParentName(HANDLE hSnapshot, DWORD ParentPid, WCHAR *Out, DWORD OutChars)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };

    lstrcpynW(Out, L"(exited)", OutChars);
    if (!Process32FirstW(hSnapshot, &Entry))
        return;
    do
    {
        if (Entry.th32ProcessID == ParentPid)
        {
            lstrcpynW(Out, Entry.szExeFile, OutChars);
            return;
        }
    } while (Process32NextW(hSnapshot, &Entry));
}

static void
Poll(void)
{
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W Entry = { sizeof(Entry) };

    if (hSnapshot == INVALID_HANDLE_VALUE)
        return;
    if (Process32FirstW(hSnapshot, &Entry))
    {
        do
        {
            WCHAR CommandLine[1024], Account[260], Integrity[64], Parent[MAX_PATH];
            DWORD Session = (DWORD)-1;
            HANDLE hProcess;

            if (_wcsicmp(Entry.szExeFile, L"sethc.exe") || AlreadySeen(Entry.th32ProcessID))
                continue;

            ProcessIdToSessionId(Entry.th32ProcessID, &Session);
            ParentName(hSnapshot, Entry.th32ParentProcessID, Parent, ARRAYSIZE(Parent));
            hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
            if (!hProcess)
            {
                Log("sethc.exe pid %lu started; cannot open it (error %lu): run the probe elevated\n",
                    Entry.th32ProcessID, GetLastError());
                continue;
            }
            CommandLineOf(hProcess, CommandLine, ARRAYSIZE(CommandLine));
            IdentityOf(hProcess, Account, ARRAYSIZE(Account), Integrity, ARRAYSIZE(Integrity));
            CloseHandle(hProcess);

            Log("sethc.exe pid %lu\n", Entry.th32ProcessID);
            Log("    command line: %ls\n", CommandLine);
            Log("    account:      %ls, integrity %ls, session %lu\n", Account, Integrity, Session);
            Log("    parent:       %ls (pid %lu)\n", Parent, Entry.th32ParentProcessID);
        } while (Process32NextW(hSnapshot, &Entry));
    }
    CloseHandle(hSnapshot);
}

static BOOL WINAPI
CtrlHandler(DWORD Type)
{
    (void)Type;
    InterlockedExchange(&g_Stop, 1);
    return TRUE;
}

int
main(void)
{
    g_Log = fopen("sethc_cmdline_probe_log.txt", "w");
    g_NtQueryInformationProcess =
        (NT_QUERY_INFORMATION_PROCESS)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    Log("sethc_cmdline_probe: watching for sethc.exe. Press Ctrl+C to stop.\n");
    Log("Do each of these once, writing down the order (the log has the times):\n");
    Log("  1. Shift x5 with Sticky Keys off (dialog: answer No), then with it on.\n");
    Log("  2. Left Alt + Left Shift + Num Lock with Mouse Keys off, then on.\n");
    Log("  3. Hold Right Shift 8 s with Filter Keys off, then on.\n");
    Log("  4. Hold Num Lock 5-8 s with Toggle Keys off, then on.\n");
    Log("  5. Lock the screen (Win+L) and repeat 1, then unlock.\n");
    Log("Make sure each keyboard shortcut is enabled in Settings > Accessibility > Keyboard / Mouse.\n\n");

    while (!InterlockedCompareExchange(&g_Stop, 0, 0))
    {
        Poll();
        Sleep(20);
    }

    Log("Stopped.\n");
    if (g_Log)
        fclose(g_Log);
    return 0;
}
