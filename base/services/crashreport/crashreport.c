/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Submit a bounded, structured summary of the previous bugcheck
 */

#include <windows.h>
#include <winhttp.h>
#include <setupapi.h>
#include <strsafe.h>
#include <stdio.h>
#include <string.h>

#define SERVICE_NAME L"LiberNTCrashReport"
#define SETTINGS L"SYSTEM\\CurrentControlSet\\Services\\LiberNTCrashReport\\Parameters"

static SERVICE_STATUS_HANDLE StatusHandle;
static HANDLE StopEvent;

static VOID
ReportStatus(DWORD State)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, State };

    if (State == SERVICE_RUNNING)
        Status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    SetServiceStatus(StatusHandle, &Status);
}

static DWORD WINAPI
Control(DWORD Code, DWORD EventType, PVOID EventData, PVOID Context)
{
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);

    if (Code == SERVICE_CONTROL_STOP || Code == SERVICE_CONTROL_SHUTDOWN)
        SetEvent(StopEvent);
    return NO_ERROR;
}

/* Report a model only when every present device using the service agrees. */
static VOID
FindModel(PCSTR Module, PSTR Model, SIZE_T Size)
{
    CHAR Service[64], Ids[512], *Extension;
    HDEVINFO Devices;
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    DWORD Index;

    if (FAILED(StringCchCopyA(Service, ARRAYSIZE(Service), Module)))
        return;
    Extension = strrchr(Service, '.');
    if (!Extension || _stricmp(Extension, ".sys"))
        return;
    *Extension = 0;
    Devices = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Device); Index++)
    {
        CHAR Name[64];
        DWORD Type;
        SIZE_T Length;

        if (!SetupDiGetDeviceRegistryPropertyA(Devices, &Device, SPDRP_SERVICE, &Type,
                                               (PBYTE)Name, sizeof(Name), NULL) ||
            Type != REG_SZ || _stricmp(Name, Service))
            continue;
        if (!SetupDiGetDeviceRegistryPropertyA(Devices, &Device, SPDRP_HARDWAREID, &Type,
                                               (PBYTE)Ids, sizeof(Ids), NULL) ||
            Type != REG_MULTI_SZ ||
            !(Length = strcspn(Ids, "&")) ||
            Length >= sizeof(Ids))
        {
            *Model = 0;
            break;
        }

        /* Keep only the PCI vendor/device or USB vendor/product pair. */
        Length = strcspn(Ids + Length + 1, "&") + Length + 1;
        Ids[Length] = 0;
        if ((strncmp(Ids, "PCI\\VEN_", 8) && strncmp(Ids, "USB\\VID_", 8)) ||
            Length != 21 || strspn(Ids, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789\\_&") != Length ||
            (*Model && strcmp(Model, Ids)) ||
            FAILED(StringCchCopyA(Model, Size, Ids)))
        {
            *Model = 0;
            break;
        }
    }
    SetupDiDestroyDeviceInfoList(Devices);
}

static BOOL
ReadCrash(CHAR *Report, SIZE_T Size)
{
    WCHAR Path[MAX_PATH];
    CHAR Line[512], Module[64] = "", Revision[65] = "", Model[24] = "";
    unsigned long Code = 0, Major = 0, Minor = 0, Build = 0;
    unsigned long long Offset = 0;
    BOOL Found = FALSE;
    FIRMWARE_TYPE Firmware = FirmwareTypeUnknown;
    FILE *File;

    if (!GetWindowsDirectoryW(Path, ARRAYSIZE(Path)) ||
        Path[1] != L':' ||
        FAILED(StringCchCopyW(Path + 2, ARRAYSIZE(Path) - 2, L"\\prevboot.log")))
        return FALSE;
    File = _wfopen(Path, L"rt");
    if (!File)
        return FALSE;

    while (fgets(Line, sizeof(Line), File))
    {
        if (sscanf(Line, "Stop code: 0x%lx", &Code) == 1)
        {
            Found = TRUE;
            Module[0] = 0;
            Offset = 0;
            Build = 0;
            Revision[0] = 0;
        }
        else if (Found)
        {
            sscanf(Line, "Build revision: %64[0-9a-f]", Revision);
            sscanf(Line, "Faulting module: %63[A-Za-z0-9_.-] + 0x%llx", Module, &Offset);
            sscanf(Line, "LiberNT %lu.%lu build %lu,", &Major, &Minor, &Build);
        }
    }
    fclose(File);
    if (!Found || !Build)
        return FALSE;

    FindModel(Module, Model, sizeof(Model));
    GetFirmwareType(&Firmware);
    return SUCCEEDED(StringCchPrintfA(Report, Size, "%lu.%lu.%lu\n%s\n%08lx\n%s\n%llx\n%s\n%s\n",
                                      Major, Minor, Build,
                                      Firmware == FirmwareTypeUefi ? "UEFI" :
                                      Firmware == FirmwareTypeBios ? "BIOS" : "Unknown",
                                      Code, Module, Offset, Revision, Model));
}

static BOOL
Submit(PCWSTR Endpoint, PCSTR Report)
{
    URL_COMPONENTS Url = { sizeof(Url) };
    WCHAR Host[256], Path[1024];
    HINTERNET Session, Connection = NULL, Request = NULL;
    DWORD Status = 0, Length = sizeof(Status);
    DWORD Redirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    BOOL Accepted = FALSE;

    Url.lpszHostName = Host;
    Url.dwHostNameLength = ARRAYSIZE(Host);
    Url.lpszUrlPath = Path;
    Url.dwUrlPathLength = ARRAYSIZE(Path);
    if (!WinHttpCrackUrl(Endpoint, 0, 0, &Url) || Url.nScheme != INTERNET_SCHEME_HTTPS)
        return FALSE;

    Session = WinHttpOpen(L"LiberNT Crash Reporter", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!Session)
        return FALSE;
    WinHttpSetTimeouts(Session, 5000, 5000, 5000, 5000);
    Connection = WinHttpConnect(Session, Host, Url.nPort, 0);
    if (Connection)
        Request = WinHttpOpenRequest(Connection, L"POST", *Path ? Path : L"/", NULL,
                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     WINHTTP_FLAG_SECURE);
    if (Request && WinHttpSetOption(Request, WINHTTP_OPTION_REDIRECT_POLICY, &Redirect, sizeof(Redirect)) &&
        WinHttpSendRequest(Request, L"Content-Type: text/plain\r\n", -1L, (PVOID)Report,
                           strlen(Report), strlen(Report), 0) &&
        WinHttpReceiveResponse(Request, NULL) &&
        WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            NULL, &Status, &Length, NULL))
    {
        Accepted = Status == 200 || Status == 201;
    }
    if (Request)
        WinHttpCloseHandle(Request);
    if (Connection)
        WinHttpCloseHandle(Connection);
    WinHttpCloseHandle(Session);
    return Accepted;
}

static VOID WINAPI
ServiceMain(DWORD Argc, LPWSTR *Argv)
{
    WCHAR Endpoint[1024];
    CHAR Report[256];
    DWORD Size = sizeof(Endpoint);
    HKEY Key;

    UNREFERENCED_PARAMETER(Argc);
    UNREFERENCED_PARAMETER(Argv);

    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StopEvent)
        return;
    StatusHandle = RegisterServiceCtrlHandlerExW(SERVICE_NAME, Control, NULL);
    if (StatusHandle)
    {
        ReportStatus(SERVICE_RUNNING);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SETTINGS, 0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
        {
            if (RegGetValueW(Key, NULL, L"Endpoint", RRF_RT_REG_SZ, NULL, Endpoint, &Size) == ERROR_SUCCESS)
            {
                /* The kernel rotates the previous log when the current log opens. */
                if (WaitForSingleObject(StopEvent, 30000) == WAIT_TIMEOUT && ReadCrash(Report, sizeof(Report)))
                {
                    while (!Submit(Endpoint, Report) &&
                           WaitForSingleObject(StopEvent, 60000) == WAIT_TIMEOUT)
                    {
                    }
                }
            }
            RegCloseKey(Key);
        }
        ReportStatus(SERVICE_STOPPED);
    }
    CloseHandle(StopEvent);
}

int wmain(void)
{
    SERVICE_TABLE_ENTRYW Table[] = { { SERVICE_NAME, ServiceMain }, { NULL, NULL } };
    return StartServiceCtrlDispatcherW(Table) ? 0 : 1;
}
