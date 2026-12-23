/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A remote display is used once its driver registers the display interface, not at its creation callback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/services/rdpserver/agent.c"

#include <stdio.h>

static int checks, failures;
static const char *scenario;

#define CHECK(condition) do { checks++; if (!(condition)) { failures++; \
    printf("%s:%d: %s: %s\n", __FILE__, __LINE__, scenario, #condition); } } while (0)

static const WCHAR DeviceInstance[] = L"SWD\\RemoteDisplayEnum\\RdpVdd_RemoteDisplay&SessionId_0001";
static const WCHAR DisplayInterface[] =
    L"\\\\?\\SWD#RemoteDisplayEnum#RdpVdd_RemoteDisplay&SessionId_0001#{1ca05180-a699-450a-9a0c-de4fbe3ddd89}";

static BOOL ReadySignaled, Started, StartsWhenWaited;
static int Created, Closed, ConsoleOpens, Escapes;
static LONG ModeWidth, ModeHeight;
static DWORD Ticks, LastError;

static void TestLog(const char *fmt, ...)
{
    (void)fmt;
}

static void Waited(void)
{
    if (StartsWhenWaited) Started = TRUE;
}

DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD error) { LastError = error; }
DWORD WINAPI GetCurrentProcessId(void) { return 4; }
BOOL WINAPI ProcessIdToSessionId(DWORD process, DWORD *session) { (void)process; *session = 1; return TRUE; }
DWORD WINAPI GetTickCount(void) { return Ticks += 1000; }
VOID WINAPI Sleep(DWORD milliseconds) { (void)milliseconds; Waited(); }
BOOL WINAPI SetEvent(HANDLE event) { CHECK(event == (HANDLE)&ReadySignaled); ReadySignaled = TRUE; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE event) { CHECK(event == (HANDLE)&ReadySignaled); ReadySignaled = FALSE; return TRUE; }

DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
    (void)milliseconds;
    if (handle == (HANDLE)&ReadySignaled) return ReadySignaled ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    Waited();
    return WAIT_TIMEOUT;
}

LPWSTR WINAPI lstrcpynW(LPWSTR target, LPCWSTR source, int length)
{
    int i;
    for (i = 0; i + 1 < length && source[i]; ++i) target[i] = source[i];
    target[i] = 0;
    return target;
}

int WINAPI lstrcmpiW(LPCWSTR left, LPCWSTR right)
{
    WCHAR l, r;
    do
    {
        l = *left++;
        r = *right++;
        if (l >= L'a' && l <= L'z') l -= L'a' - L'A';
        if (r >= L'a' && r <= L'z') r -= L'a' - L'A';
    } while (l && l == r);
    return (int)l - (int)r;
}

HRESULT WINAPI SwDeviceCreate(PCWSTR enumerator, PCWSTR parent, const SW_DEVICE_CREATE_INFO *info, ULONG count,
                              const DEVPROPERTY *properties, SW_DEVICE_CREATE_CALLBACK callback, PVOID context,
                              PHSWDEVICE device)
{
    (void)enumerator; (void)parent; (void)info; (void)count; (void)properties;
    ++Created;
    *device = (HSWDEVICE)&Created;
    callback(*device, S_OK, context, DeviceInstance);
    return S_OK;
}

VOID WINAPI SwDeviceClose(HSWDEVICE device)
{
    CHECK(device == (HSWDEVICE)&Created);
    ++Closed;
}

CONFIGRET WINAPI CM_Get_Device_Interface_ListW(LPGUID guid, DEVINSTID_W device, PWCHAR buffer, ULONG length,
                                               ULONG flags)
{
    CHECK(IsEqualGUID(guid, &GUID_DISPLAY_DEVICE_ARRIVAL));
    CHECK(!lstrcmpiW(device, DeviceInstance));
    CHECK(flags == CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    CHECK(length > ARRAYSIZE(DisplayInterface));
    memset(buffer, 0, length * sizeof(WCHAR));
    if (Started) memcpy(buffer, DisplayInterface, sizeof(DisplayInterface));
    return CR_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTOpenAdapterFromDeviceName(D3DKMT_OPENADAPTERFROMDEVICENAME *open)
{
    CHECK(Started);
    CHECK(!lstrcmpiW(open->pDeviceName, DisplayInterface));
    open->hAdapter = 7;
    return 0;
}

NTSTATUS APIENTRY D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *close)
{
    CHECK(close->hAdapter == 7);
    return 0;
}

NTSTATUS APIENTRY D3DKMTEscape(const D3DKMT_ESCAPE *escape)
{
    const RDPVDD_ESCAPE *request = escape->pPrivateDriverData;
    CHECK(escape->hAdapter == 7);
    CHECK(escape->PrivateDriverDataSize == sizeof(*request));
    CHECK(request->Code == RDPVDD_ESCAPE_SET_MODE);
    ++Escapes;
    ModeWidth = request->Width;
    ModeHeight = request->Height;
    return 0;
}

BOOL WINAPI EnumDisplayDevicesW(LPCWSTR adapter, DWORD index, PDISPLAY_DEVICEW device, DWORD flags)
{
    (void)flags;
    if (adapter || index || !Started) return FALSE;
    lstrcpynW(device->DeviceName, L"\\\\.\\DISPLAY2", ARRAYSIZE(device->DeviceName));
    lstrcpynW(device->DeviceID, L"RdpVdd_RemoteDisplay", ARRAYSIZE(device->DeviceID));
    return TRUE;
}

BOOL WINAPI EnumDisplaySettingsW(LPCWSTR name, DWORD index, DEVMODEW *mode)
{
    CHECK(!lstrcmpiW(name, L"\\\\.\\DISPLAY2"));
    if (index != 0 && index != ENUM_CURRENT_SETTINGS) return FALSE;
    mode->dmPelsWidth = ModeWidth;
    mode->dmPelsHeight = ModeHeight;
    return TRUE;
}

HANDLE WINAPI CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition,
                          DWORD flags, HANDLE templateFile)
{
    (void)name; (void)access; (void)share; (void)security; (void)disposition; (void)flags; (void)templateFile;
    ++ConsoleOpens;
    LastError = ERROR_FILE_NOT_FOUND;
    return INVALID_HANDLE_VALUE;
}

static UINT32 Show(const char *name, BOOL startedAtCreation, BOOL startsWhenWaited)
{
    static AGENT_ATTACH_REQUEST request;
    ULONG consoleStatus = 0;
    scenario = name;
    Log = TestLog;
    AdoptedDisplay = NULL;
    RemoteDisplay = NULL;
    RemoteDisplayReady = (HANDLE)&ReadySignaled;
    ReadySignaled = FALSE;
    Started = startedAtCreation;
    StartsWhenWaited = startsWhenWaited;
    Created = Closed = ConsoleOpens = Escapes = 0;
    ModeWidth = ModeHeight = 0;
    Ticks = 0;
    request.ClientWidth = 1440;
    request.ClientHeight = 900;
    return ShowRemoteDisplay(&request, &consoleStatus);
}

static void ExpectShown(const char *name, BOOL startedAtCreation)
{
    UINT32 error = Show(name, startedAtCreation, TRUE);
    CHECK(error == ERRINFO_SERVER_DENIED_CONNECTION);
    CHECK(Created == 1);
    CHECK(Escapes == 1);
    CHECK(ModeWidth == 1440 && ModeHeight == 900);
    CHECK(ConsoleOpens == 1);
    CHECK(Closed == 1);
    CHECK(!RemoteDisplay);
}

int main(void)
{
    UINT32 error;

    ExpectShown("display interface registered after the creation callback", FALSE);
    ExpectShown("display interface registered before the creation callback", TRUE);

    error = Show("display driver never starts", FALSE, FALSE);
    CHECK(error == ERRINFO_CLOSE_STACK_ON_DRIVER_NOT_READY);
    CHECK(Escapes == 0);
    CHECK(ConsoleOpens == 0);
    CHECK(Closed == 1);

    printf("rdpserver.display_interface: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
