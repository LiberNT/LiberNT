/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connections of every logon to shares: letters, open files, lists and an engine that starts again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>
#include <strings.h>
#define _stricmp strcasecmp
#include "base/services/smbc/mappings.c"
#include <hostcheck.h>

static const LUID Alice = { 0x1abcd, 0 }, Bob = { 0xfffffff0, 2 };
static WCHAR Links[26][SMBC_MAPPING_TARGET_CHARS], BobLinks[26][SMBC_MAPPING_TARGET_CHARS];
static DWORD DefineError;
static WCHAR Answer[SMBC_CTL_PAYLOAD_CHARS];
/* the files of Alice on \\nas\data: opened through a letter, or by the network name */
static ULONG OpenThrough[26], OpenByName, Flushed[26], DevicesOpen;
static BOOL NoDevice;

VOID SmbcLog(const char *Format, ...) { }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock->Ptr == NULL); Lock->Ptr = Lock; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock->Ptr == Lock); Lock->Ptr = NULL; }
DWORD WINAPI GetLastError(VOID) { return 0; }

static WCHAR *LinksOf(const LUID *LogonId) { return LogonId->LowPart == Alice.LowPart ? Links[0] : BobLinks[0]; }
static WCHAR *LinkOf(const LUID *LogonId, PCWSTR Local) { return LinksOf(LogonId) + (Local[0] - L'A') * SMBC_MAPPING_TARGET_CHARS; }

BOOL SmbcLetterIsUsed(const LUID *LogonId, PCWSTR Local) { return LinkOf(LogonId, Local)[0] != 0 || Local[0] == L'C'; }

DWORD SmbcLetterDefine(const LUID *LogonId, PCWSTR Local, PCWSTR Target)
{
    HOST_CHECK(LinkOf(LogonId, Local)[0] == 0);
    if (DefineError == 0)
        wcscpy(LinkOf(LogonId, Local), Target);
    return DefineError;
}

DWORD SmbcLetterRemove(const LUID *LogonId, PCWSTR Local, PCWSTR Target)
{
    HOST_CHECK(wcscmp(LinkOf(LogonId, Local), Target) == 0);
    LinkOf(LogonId, Local)[0] = 0;
    return ERROR_SUCCESS;
}

VOID SmbcLettersEnumerate(PSMBC_LETTER_FOUND Found)
{
    WCHAR Local[] = L"A:";

    for (; Local[0] <= L'Z'; Local[0]++)
    {
        if (LinkOf(&Alice, Local)[0] != 0)
            Found(&Alice, Local, LinkOf(&Alice, Local));
        if (LinkOf(&Bob, Local)[0] != 0)
            Found(&Bob, Local, LinkOf(&Bob, Local));
    }
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    if (NoDevice)
        return INVALID_HANDLE_VALUE;
    DevicesOpen++;
    return (HANDLE)(ULONG_PTR)DevicesOpen;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle != g_MappingsDevice && DevicesOpen != 0);
    DevicesOpen--;
    return TRUE;
}

BOOL WINAPI DeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize,
                            LPDWORD Returned, LPOVERLAPPED Overlapped)
{
    PSMB2_COMPLETION Completion = In;
    PSMB2_FLUSH_REQUEST Flush = In;

    if (Code == IOCTL_SMB2_FLUSH)
    {
        HOST_CHECK(InSize == sizeof(*Flush) && Flush->Size == sizeof(*Flush) && Flush->LogonId.LowPart == Alice.LowPart);
        HOST_CHECK_MSG(g_MappingsLock.Ptr == NULL, "the files are written with the connections locked");
        HOST_CHECK_MSG(Device != g_MappingsDevice, "nothing is answered while the files are written");
        HOST_CHECK(OpenThrough[Flush->Drive - L'A'] != 0);
        Flushed[Flush->Drive - L'A']++;
        return TRUE;
    }
    HOST_CHECK(Code == IOCTL_SMB2_WRITE && InSize == Completion->Size && Completion->Xid == 7);
    memcpy(Answer, Completion + 1, Completion->Data.Length);
    HOST_CHECK(Answer[Completion->Data.Length / sizeof(WCHAR) - 1] == 0);
    return TRUE;
}

NTSTATUS SmbcLogonCommand(const LUID *LogonId, PCWSTR Text) { return SMBC_STATUS_NOT_SUPPORTED; }
ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status) { return ERROR_GEN_FAILURE; }
ULONG SmbcSharesControl(const LUID *LogonId, PCWSTR Server, ULONG Start, PWSTR Reply, ULONG Chars) { return 0; }
VOID SmbcEngineRingAdd(PSMB2_UPCALL_HEADER Upcall, NTSTATUS Status, ULONG Information, const char *Text) { }

static BOOL Away;
static BOOL AliceLeft;
BOOL SmbcStoreLogonEnded(const LUID *LogonId) { HOST_CHECK(g_MappingsLock.Ptr == NULL); return AliceLeft && LogonId->LowPart == Alice.LowPart; }

BOOL SmbcSessionAccount(PCWSTR Server, const LUID *LogonId, PWSTR Account, ULONG Chars)
{
    if (_wcsicmp(Server, L"nas") || LogonId->LowPart != Alice.LowPart)
        return FALSE;
    HOST_CHECK(Chars > 13);
    wcscpy(Account, L"WORK\\nasuser");
    return TRUE;
}

BOOL SmbcSessionTraffic(PCWSTR Server, const LUID *LogonId, ULONGLONG *Received, ULONGLONG *Sent)
{
    HOST_CHECK(g_MappingsLock.Ptr == NULL);
    *Received = 0x123456789Aull;
    *Sent = 7;
    return _wcsicmp(Server, L"nas") == 0 && LogonId->LowPart == Alice.LowPart;
}

BOOL SmbcSessionIsConnected(PCWSTR Remote, const LUID *LogonId) { return !Away; }

ULONG SmbcOpensCount(const LUID *LogonId, WCHAR Drive)
{
    return LogonId->LowPart == Alice.LowPart ? OpenThrough[Drive - L'A'] : 0;
}

ULONG SmbcFilesCount(const LUID *LogonId, PCWSTR Remote)
{
    ULONG i, Count = OpenByName;

    if (LogonId->LowPart != Alice.LowPart || _wcsicmp(Remote, L"\\\\nas\\data") != 0)
        return 0;
    for (i = 0; i < 26; i++)
        Count += OpenThrough[i];
    return Count;
}

VOID SmbcOpensRevoke(const LUID *LogonId, WCHAR Drive)
{
    HOST_CHECK(g_MappingsLock.Ptr == NULL);
    HOST_CHECK(LogonId->LowPart == Alice.LowPart);
    HOST_CHECK_MSG(Flushed[Drive - L'A'] == 1 || NoDevice, "the files of %c: are given up and were not written", (char)Drive);
    Flushed[Drive - L'A'] = 0;
    OpenThrough[Drive - L'A'] = 0;
}

static PCWSTR Send(const LUID *LogonId, PCWSTR Command)
{
    static ULONGLONG Buffer[SMBC_CTL_MAX_PAYLOAD / sizeof(ULONGLONG)];
    SMB2_UPCALL_HEADER Upcall = { 0 };

    wcscpy((PWSTR)Buffer, Command);
    Upcall.Xid = 7;
    Upcall.LogonId = *LogonId;
    Upcall.Data.Length = (ULONG)(wcslen(Command) + 1) * sizeof(WCHAR);
    Upcall.DataCapacity = sizeof(Buffer);
    Answer[0] = 0;
    HOST_CHECK(SmbcMappingsControl(&Upcall, (PUCHAR)Buffer));
    HOST_CHECK(g_MappingsLock.Ptr == NULL);
    return Answer;
}

static VOID Check(int Line, const LUID *LogonId, PCWSTR Command, PCWSTR Expected)
{
    char Got[256], Want[256];
    ULONG i;

    Send(LogonId, Command);
    for (i = 0; i < 255 && Answer[i]; i++)
        Got[i] = (char)Answer[i];
    Got[i] = 0;
    for (i = 0; i < 255 && Expected[i]; i++)
        Want[i] = (char)Expected[i];
    Want[i] = 0;
    HOST_CHECK_MSG(wcscmp(Answer, Expected) == 0, "line %d: \"%s\", expected \"%s\"", Line, Got, Want);
}
#define CHECK(LogonId, Command, Expected) Check(__LINE__, &LogonId, Command, Expected L"\r\n")

static ULONG CountAll(const LUID *LogonId, ULONG Expected)
{
    static BOOL Seen[512];
    WCHAR Command[32] = L"LIST|0";
    ULONG Total = 0, Next = 0, Start, Number;
    PWSTR Line, End, Fields[2];

    memset(Seen, 0, sizeof(Seen));
    for (;;)
    {
        Start = Next;
        Send(LogonId, Command);
        for (Line = Answer; (End = wcsstr(Line, L"\r\n")) != NULL; Line = End + 2)
        {
            *End = 0;
            if (wcsncmp(Line, L"NEXT|", 5) == 0)
            {
                HOST_CHECK(SmbcCtlSplit(Line, Fields, 2) == 2 && SmbcMappingGetDecimal(Fields[1], &Next));
                break;
            }
            Line = wcsstr(Line, L"\\#");
            HOST_CHECK(Line != NULL);
            *wcschr(Line, L'|') = 0;
            HOST_CHECK(SmbcMappingGetDecimal(Line + 2, &Number) && Number < Expected && !Seen[Number]);
            Seen[Number] = TRUE;
            Total++;
        }
        if (Next == Start)
            return Total;
        _snwprintf(Command, ARRAYSIZE(Command), L"LIST|%u", Next);
    }
}

static ULONG Searches;

VOID SmbcDiscoverySearch(VOID) { Searches++; }

int main(void)
{
    WCHAR Command[600];
    ULONG i;

    /* a letter is a device of the redirector that says whose it is */
    CHECK(Alice, L"GET|X:", L"ERR|2250");
    CHECK(Alice, L"UNMAP|X:|0", L"ERR|2250");
    CHECK(Alice, L"MAP||\\\\nas\\data|joe|0", L"OK|0");
    CHECK(Alice, L"MAP|x|\\\\nas\\data\\|joe|1", L"OK|0");
    HOST_CHECK(wcscmp(Links['X' - 'A'], L"\\Device\\LanmanRedirector\\;X:000000000001abcd\\nas\\data") == 0);
    CHECK(Alice, L"MAP|Y:|\\\\nas\\data|joe|0", L"OK|0");
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\data|joe|1|0|0|3");
    CHECK(Alice, L"GET|\\\\NAS\\data", L"|\\\\nas\\data|joe|0|0|0|3");
    Away = TRUE;
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\data|joe|1|2|0|3");
    Away = FALSE;

    /* a letter in use is refused, also for the share it has; the letters of somebody else are not in the way */
    CHECK(Alice, L"MAP|X:|\\\\nas\\data|joe|0", L"ERR|85");
    CHECK(Alice, L"MAP|X:|\\\\nas\\other|joe|0", L"ERR|85");
    CHECK(Bob, L"MAP|X:|\\\\nas\\other|bob|0", L"OK|0");
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\data|joe|1|0|0|3");
    CHECK(Bob, L"UNMAP|X:|0", L"OK|0");
    CHECK(Alice, L"MAP|C:|\\\\nas\\data|joe|0", L"ERR|85");

    /* nobody sees or ends the connections of somebody else */
    CHECK(Bob, L"GET|X:", L"ERR|2250");
    CHECK(Bob, L"UNMAP|X:|1", L"ERR|2250");
    CHECK(Bob, L"LIST|0", L"NEXT|0");
    CHECK(Bob, L"MAP|W:|\\\\nas\\data|bob|0", L"OK|0");
    HOST_CHECK(wcscmp(BobLinks['W' - 'A'], L"\\Device\\LanmanRedirector\\;W:00000002fffffff0\\nas\\data") == 0);
    CHECK(Bob, L"GET|W:", L"W:|\\\\nas\\data|bob|0|0|0|1");
    HOST_CHECK(SmbcMappingsUseServer(L"NAS", &Bob) && !SmbcMappingsUseServer(L"na", &Bob));

    /* files are counted for the share; only those opened through a letter keep that letter */
    OpenThrough['X' - 'A'] = 2;
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\data|joe|1|0|2|3");
    CHECK(Alice, L"GET|Y:", L"Y:|\\\\nas\\data|joe|0|0|2|3");
    CHECK(Alice, L"UNMAP|Y:|0", L"OK|0");
    CHECK(Alice, L"UNMAP|\\\\nas\\data|0", L"OK|0");
    CHECK(Alice, L"UNMAP|\\\\nas\\data|1", L"ERR|2250");
    CHECK(Alice, L"MAP||\\\\nas\\data|joe|0", L"OK|0");
    CHECK(Alice, L"MAP||\\\\nas\\data||0", L"OK|0");
    CHECK(Alice, L"GET|\\\\nas\\data", L"|\\\\nas\\data|joe|0|0|2|2");
    CHECK(Alice, L"UNMAP|\\\\nas\\data|0", L"OK|0");
    CHECK(Alice, L"UNMAP|X:|0", L"ERR|2401");
    HOST_CHECK(Links['X' - 'A'][0] != 0 && OpenThrough['X' - 'A'] == 2);
    CHECK(Alice, L"UNMAP|X:|1", L"OK|0");
    HOST_CHECK(Links['X' - 'A'][0] == 0 && Links['Y' - 'A'][0] == 0 && OpenThrough['X' - 'A'] == 0);
    OpenByName = 1;
    CHECK(Alice, L"MAP|X:|\\\\nas\\data||0", L"OK|0");
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\data||0|0|1|1");
    CHECK(Alice, L"UNMAP|X:|0", L"OK|0");
    HOST_CHECK(OpenByName == 1);
    OpenByName = 0;

    /* a letter may stand for a folder of the share */
    CHECK(Alice, L"MAP||\\\\nas\\data||0", L"OK|0");
    CHECK(Alice, L"MAP|X:|\\\\nas\\data\\a b\\c||0", L"OK|0");
    HOST_CHECK(wcscmp(Links['X' - 'A'], L"\\Device\\LanmanRedirector\\;X:000000000001abcd\\nas\\data\\a b\\c") == 0);
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\data\\a b\\c||0|0|0|2");

    /* no link, no connection */
    DefineError = ERROR_ACCESS_DENIED;
    CHECK(Alice, L"MAP|T:|\\\\nas\\data||0", L"ERR|5");
    DefineError = 0;
    CHECK(Alice, L"GET|T:", L"ERR|2250");
    CHECK(Alice, L"MAP|T:|nonsense||0", L"ERR|87");
    CHECK(Alice, L"MAP|T:|\\\\nas||0", L"ERR|87");
    CHECK(Alice, L"UNMAP|T:", L"ERR|87");
    /* a drive goes away also when its files cannot be written */
    CHECK(Alice, L"MAP|T:|\\\\nas\\data||0", L"OK|0");
    OpenThrough['T' - 'A'] = 1;
    NoDevice = TRUE;
    CHECK(Alice, L"UNMAP|T:|1", L"OK|0");
    NoDevice = FALSE;
    HOST_CHECK(OpenThrough['T' - 'A'] == 0 && DevicesOpen == 1);
    /* the link of a letter was taken away: the letter is free again */
    Links['X' - 'A'][0] = 0;
    CHECK(Alice, L"MAP|X:|\\\\nas\\other|joe|0", L"OK|0");
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\other|joe|0|0|0|1");

    /* the engine ended and starts again: the letters are still there, and still belong to their logons */
    g_MappingCount = 0;
    wcscpy(Links['D' - 'A'], L"\\??\\C:\\folder");
    wcscpy(Links['E' - 'A'], L"\\Device\\LanmanRedirector\\;F:000000000001abcd\\nas\\data");
    wcscpy(Links['F' - 'A'], L"\\Device\\LanmanRedirector\\;F:00000000000zabcd\\nas\\data");
    /* a letter that Bob made up to use the connection of Alice */
    wcscpy(BobLinks['V' - 'A'], L"\\Device\\LanmanRedirector\\;V:000000000001abcd\\nas\\data");
    SmbcMappingsRestore();
    HOST_CHECK(g_MappingCount == 2);
    CHECK(Alice, L"GET|X:", L"X:|\\\\nas\\other||0|0|0|1");
    CHECK(Bob, L"GET|W:", L"W:|\\\\nas\\data||0|0|0|1");
    CHECK(Alice, L"UNMAP|X:|0", L"OK|0");
    CHECK(Bob, L"UNMAP|W:|0", L"OK|0");
    HOST_CHECK(g_MappingCount == 0);

    /* as many connections as anybody makes, each listed once */
    for (i = 0; i < 300; i++)
    {
        _snwprintf(Command, ARRAYSIZE(Command), L"MAP||\\\\server-with-a-long-name-%u\\#%u|a-user|0", i % 7, i);
        HOST_CHECK(wcscmp(Send(&Alice, Command), L"OK|0\r\n") == 0);
    }
    HOST_CHECK(CountAll(&Alice, 300) == 300);
    HOST_CHECK(CountAll(&Bob, 0) == 0);

    CHECK(Alice, L"SEARCH", L"OK|0");
    HOST_CHECK(Searches == 1);
    HOST_CHECK(SmbcMappingsIsSlow((const UCHAR *)L"SEARCH", 14));

    CHECK(Alice, L"TRAFFIC|NAS", L"TRAFFIC|78187493530|7");
    CHECK(Alice, L"TRAFFIC|other", L"ERR|2250");
    CHECK(Bob, L"TRAFFIC|nas", L"ERR|2250");
    CHECK(Alice, L"TRAFFIC", L"ERR|87");
    CHECK(Alice, L"ACCOUNT|NAS", L"ACCOUNT|WORK\\nasuser");
    CHECK(Alice, L"ACCOUNT|other", L"ERR|2250");
    CHECK(Bob, L"ACCOUNT|nas", L"ERR|2250");
    CHECK(Alice, L"ACCOUNT", L"ERR|87");

    {
        static const PCWSTR Slow[] = { L"shares|nas", L"Shares|nas|0", L"account|nas", L"aCCOUNT|nas", L"unmap|X:|1", L"UnMap|X:|0" };

        for (i = 0; i < ARRAYSIZE(Slow); i++)
            HOST_CHECK_MSG(SmbcMappingsIsSlow((const UCHAR *)Slow[i], (ULONG)(wcslen(Slow[i]) + 1) * sizeof(WCHAR)),
                           "%ls would hold up the reader", Slow[i]);
    }
    HOST_CHECK(!SmbcMappingsIsSlow((const UCHAR *)L"GET|X:", 14));
    HOST_CHECK(SmbcMappingsIsSlow((const UCHAR *)L"UNMAP|X:|1", 22));
    HOST_CHECK(SmbcMappingsIsSlow((const UCHAR *)L"ACCOUNT|nas", 24));
    HOST_CHECK(SmbcMappingsIsSlow((const UCHAR *)L"CHECK|nas|1|1|ab", 34));
    /* the shares of a user who signed out are nobody's, and the others keep theirs */
    {
        ULONG Of[2] = { 0, 0 }, k;

        MappingAdd(&Alice, L"", L"\\\\first\\data");
        MappingAdd(&Bob, L"", L"\\\\first\\data");
        MappingAdd(&Alice, L"", L"\\\\second\\data");
        MappingAdd(&Alice, L"", L"\\\\third\\data");
        MappingAdd(&Bob, L"", L"\\\\third\\data");
        for (k = 0; k < g_MappingCount; k++)
            Of[g_Mappings[k].LogonId.LowPart == Bob.LowPart]++;
        SmbcMappingsTend();
        HOST_CHECK(g_MappingCount == Of[0] + Of[1] && SmbcMappingsUseServer(L"second", &Alice));
        AliceLeft = TRUE;
        SmbcMappingsTend();
        HOST_CHECK_MSG(g_MappingCount == Of[1], "%u shares, not %u", g_MappingCount, Of[1]);
        HOST_CHECK(!SmbcMappingsUseServer(L"first", &Alice) && SmbcMappingsUseServer(L"first", &Bob) && SmbcMappingsUseServer(L"third", &Bob));
    }
    return HOST_CHECK_DONE();
}
