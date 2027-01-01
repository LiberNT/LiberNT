/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A joystick that cannot be opened leaves the devices of the other joysticks alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/winmm/joystick.c"
#include <hostcheck.h>
#include <sys/wait.h>
#include <unistd.h>

#define DEVICES 3
#define EVENT(i) ((HANDLE)(ULONG_PTR)(0x100 + (i)))

enum { NOTHING_FAILS, EVENT_FAILS, CREATE_FAILS, NOTIFY_FAILS, ACQUIRE_FAILS, FAILURES };

typedef struct _TEST_DEVICE
{
    IDirectInputDevice8W Device;
    LONG References;
} TEST_DEVICE;

HINSTANCE hWinMM32Instance;
static TEST_DEVICE Devices[DEVICES];
static int Kind, FailedDevice, Created, Events;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...) { return 0; }
const char *wine_dbg_sprintf(const char *Format, ...) { return ""; }
DWORD WINAPI GetLastError(void) { return 0; }

/* Devices are opened from the last to the first */
static BOOL Fails(int Which) { return Kind == Which && Created == FailedDevice; }

HANDLE WINAPI
CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name)
{
    Created++;
    if (Fails(EVENT_FAILS))
        return NULL;
    Events++;
    return EVENT(Created);
}

BOOL WINAPI
CloseHandle(HANDLE Handle)
{
    Events -= Handle != NULL;
    return Handle != NULL;
}

static ULONG WINAPI
Release(IDirectInputDevice8W *This)
{
    TEST_DEVICE *Device = CONTAINING_RECORD(This, TEST_DEVICE, Device);

    HOST_CHECK_MSG(Device->References == 1, "a device that is gone is released");
    return --Device->References;
}

static HRESULT WINAPI Objects(IDirectInputDevice8W *d, LPDIENUMDEVICEOBJECTSCALLBACKW c, void *x, DWORD f) { return DI_OK; }
static HRESULT WINAPI Format(IDirectInputDevice8W *d, const DIDATAFORMAT *f) { return DI_OK; }
static HRESULT WINAPI Level(IDirectInputDevice8W *d, HWND w, DWORD f) { return DI_OK; }
static HRESULT WINAPI Notify(IDirectInputDevice8W *d, HANDLE e) { return Fails(NOTIFY_FAILS) ? DIERR_GENERIC : DI_OK; }
static HRESULT WINAPI Acquire(IDirectInputDevice8W *d) { return Fails(ACQUIRE_FAILS) ? DIERR_GENERIC : DI_OK; }

static IDirectInputDevice8WVtbl DeviceVtbl =
{
    .Release = Release, .EnumObjects = Objects, .SetDataFormat = Format, .SetCooperativeLevel = Level,
    .SetEventNotification = Notify, .Acquire = Acquire,
};

static HRESULT WINAPI
Enumerate(IDirectInput8W *This, DWORD Class, LPDIENUMDEVICESCALLBACKW Callback, void *Context, DWORD Flags)
{
    DIDEVICEINSTANCEW Instance = { .dwSize = sizeof(Instance), .dwDevType = DI8DEVTYPE_JOYSTICK };
    int i;

    for (i = 0; i < DEVICES; i++)
    {
        Instance.guidInstance.Data1 = i;
        Callback(&Instance, Context);
    }
    return DI_OK;
}

static HRESULT WINAPI
CreateDevice(IDirectInput8W *This, REFGUID Guid, IDirectInputDevice8W **Device, IUnknown *Outer)
{
    *Device = NULL;
    if (Fails(CREATE_FAILS))
        return DIERR_DEVICENOTREG;
    HOST_CHECK(Guid->Data1 < DEVICES && Devices[Guid->Data1].References == 0);
    Devices[Guid->Data1].Device.lpVtbl = &DeviceVtbl;
    Devices[Guid->Data1].References++;
    *Device = &Devices[Guid->Data1].Device;
    return DI_OK;
}

static IDirectInput8WVtbl InputVtbl = { .EnumDevices = Enumerate, .CreateDevice = CreateDevice };
static IDirectInput8W Input = { &InputVtbl };

BOOL WINAPI
InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, LPVOID *Context)
{
    dinput = &Input;
    return TRUE;
}

/* What find_joysticks finds on its stack is no pointer */
static void __attribute__((noinline))
DirtyStack(void)
{
    volatile unsigned char Stack[4096];
    size_t i;

    for (i = 0; i < sizeof(Stack); i++)
        Stack[i] = 0x5A;
}

static void
Find(void)
{
    int i, j, Used, Listed = 0;

    DirtyStack();
    find_joysticks();
    HOST_CHECK(Created == DEVICES);
    for (i = 0; i < DEVICES; i++)
    {
        for (j = Used = 0; j < ARRAY_SIZE(joysticks); j++)
            Used += joysticks[j].device == &Devices[i].Device;
        HOST_CHECK_MSG(Used == (Kind == NOTHING_FAILS || i != DEVICES - FailedDevice), "joystick %d is listed %d times", i, Used);
        HOST_CHECK_MSG(Devices[i].References == Used, "joystick %d is listed %d times and has %d references", i, Used,
                       (int)Devices[i].References);
        Listed += Used;
    }
    HOST_CHECK(Events == Listed);
}

int
main(void)
{
    static const char *const Names[] = { "nothing", "event", "device", "notification", "acquiring" };
    int Status;
    pid_t Child;

    for (Kind = NOTHING_FAILS; Kind < FAILURES; Kind++)
    {
        for (FailedDevice = 1; FailedDevice <= DEVICES; FailedDevice++)
        {
            fflush(NULL);
            Child = fork();
            if (Child == 0)
            {
                HostCheckFailures = 0;
                Find();
                _exit(HostCheckFailures != 0);
            }
            HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
            HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s fails for open %d", Names[Kind], FailedDevice);
        }
    }
    return HOST_CHECK_DONE();
}
