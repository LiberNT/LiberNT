/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Sound control panel offers the options of Windows 11 and stores each where the audio engine reads it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <commctrl.h>
#include <prsht.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <audioclient.h>
#include <spatialaudioclient.h>

#define ENDPOINTS L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\"
#define EXCLUSIVE L"{b3f8fa53-0004-438e-9003-51a46e139bfc},3"
#define PRIORITY L"{b3f8fa53-0004-438e-9003-51a46e139bfc},4"
#define NAME L"{a45c254e-df1c-4efd-8020-67d146a850e0},2"
#define SPATIAL L"{8a845654-d6c3-4cd7-b4eb-243d4bd99032},2"
#define LISTEN L"{24dbb0fc-9311-4b3d-9cf0-18ff155639d4},1"
#define LISTEN_POWER L"{24dbb0fc-9311-4b3d-9cf0-18ff155639d4},2"
#define EFFECTS L"FxProperties\\{b13412ee-07af-4c57-b08b-e327f8db085b}\\User"
#define NO_EFFECTS L"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5"
#define STARTUP_CHOICE L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\EditionOverrides"
#define STARTUP L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\LogonUI\\BootAnimation"

static DWORD panel_process;
static HWND panel, properties;
static WCHAR device_key[2][128];
static HWND ignored[8];
static UINT ignored_count;

struct search
{
    const WCHAR *class_name;
    const WCHAR *text;
    UINT index;
    HWND found;
};

static BOOL CALLBACK match_child(HWND window, LPARAM context)
{
    struct search *search = (struct search *)context;
    WCHAR name[64], text[128] = L"";

    GetClassNameW(window, name, ARRAYSIZE(name));
    if (!IsWindowVisible(window) || lstrcmpiW(name, search->class_name))
        return TRUE;
    SendMessageW(window, WM_GETTEXT, ARRAYSIZE(text), (LPARAM)text);
    if (search->text && !wcsstr(text, search->text))
        return TRUE;
    if (search->index--)
        return TRUE;
    search->found = window;
    return FALSE;
}

static HWND find_control(HWND sheet, const WCHAR *class_name, const WCHAR *text, UINT index)
{
    struct search search = { class_name, text, index };
    HWND page = (HWND)SendMessageW(sheet, PSM_GETCURRENTPAGEHWND, 0, 0);

    EnumChildWindows(page ? page : sheet, match_child, (LPARAM)&search);
    return search.found;
}

static BOOL CALLBACK match_dialog(HWND window, LPARAM context)
{
    WCHAR name[16];
    DWORD process;
    UINT i;

    GetWindowThreadProcessId(window, &process);
    GetClassNameW(window, name, ARRAYSIZE(name));
    if (process != panel_process || !IsWindowVisible(window) || lstrcmpW(name, L"#32770"))
        return TRUE;
    for (i = 0; i < ignored_count; i++)
    {
        if (ignored[i] == window)
            return TRUE;
    }
    *(HWND *)context = window;
    return FALSE;
}

static HWND next_dialog(HANDLE process)
{
    HWND window = NULL;

    while (WaitForSingleObject(process, 10) == WAIT_TIMEOUT)
    {
        EnumWindows(match_dialog, (LPARAM)&window);
        if (window && SendMessageW(window, PSM_GETCURRENTPAGEHWND, 0, 0))
        {
            ignored[ignored_count++] = window;
            return window;
        }
    }
    return NULL;
}

static void check_tabs(HWND sheet, const char *names)
{
    HWND tab = (HWND)SendMessageW(sheet, PSM_GETTABCONTROL, 0, 0);
    HANDLE process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, panel_process);
    BYTE *remote = VirtualAllocEx(process, NULL, 4096, MEM_COMMIT, PAGE_READWRITE);
    char text[256] = "";
    int i, count = (int)SendMessageW(tab, TCM_GETITEMCOUNT, 0, 0);

    for (i = 0; i < count; i++)
    {
        TCITEMA item = { TCIF_TEXT };
        char name[64] = "";

        item.pszText = (char *)remote + sizeof(item);
        item.cchTextMax = ARRAYSIZE(name);
        WriteProcessMemory(process, remote, &item, sizeof(item), NULL);
        SendMessageA(tab, TCM_GETITEMA, i, (LPARAM)remote);
        ReadProcessMemory(process, remote + sizeof(item), name, sizeof(name) - 1, NULL);
        lstrcatA(text, name);
        lstrcatA(text, "|");
    }
    ok(!lstrcmpA(text, names), "tabs %s, expected %s\n", text, names);
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
}

static void check_item(HWND list, int index, BOOL checked)
{
    HANDLE process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, panel_process);
    LVITEMW *remote = VirtualAllocEx(process, NULL, 4096, MEM_COMMIT, PAGE_READWRITE), item = { 0 };

    item.stateMask = LVIS_STATEIMAGEMASK;
    item.state = INDEXTOSTATEIMAGEMASK(checked ? 2 : 1);
    WriteProcessMemory(process, remote, &item, sizeof(item), NULL);
    SendMessageW(list, LVM_SETITEMSTATE, index, (LPARAM)remote);
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
}

static void click(HWND sheet, const WCHAR *text)
{
    HWND button = find_control(sheet, L"Button", text, 0);

    ok(button != NULL, "no button %ls\n", text);
    SendMessageW(button, BM_CLICK, 0, 0);
}

static void choose(HWND sheet, UINT box, int index)
{
    HWND combo = find_control(sheet, L"ComboBox", NULL, box);

    ok(combo != NULL, "no list %u\n", box);
    SendMessageW(combo, WM_KEYDOWN, index ? VK_DOWN : VK_UP, 0);
    ok(SendMessageW(combo, CB_GETCURSEL, 0, 0) == index, "entry %d is selected, expected %d\n", (int)SendMessageW(combo, CB_GETCURSEL, 0, 0), index);
}

#define apply(sheet) apply_(__LINE__, sheet)

static void apply_(int line, HWND sheet)
{
    ok_(__FILE__, line)(IsWindowEnabled(GetDlgItem(sheet, 0x3021)), "a change does not enable Apply\n");
    SendMessageW(sheet, PSM_APPLY, 0, 0);
}

static DWORD read_value(BOOL capture, const WCHAR *subkey, const WCHAR *name, BYTE *data, DWORD size)
{
    WCHAR path[320];

    ZeroMemory(data, size);
    swprintf(path, ARRAYSIZE(path), L"%ls\\%ls", device_key[capture], subkey);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, path, name, RRF_RT_ANY | RRF_SUBKEY_WOW6464KEY, NULL, data, &size))
        return 0;
    return size;
}

/* Windows stores some choices from another thread; this returns once the value has arrived */
static void wait_number(const WCHAR *path, const WCHAR *name, DWORD expected)
{
    HANDLE changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    DWORD value, size;
    HKEY key;

    RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_READ | KEY_WOW64_64KEY, NULL, &key, NULL);
    for (;;)
    {
        RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE);
        size = sizeof(value);
        if (!RegGetValueW(key, NULL, name, RRF_RT_REG_DWORD, NULL, &value, &size) && value == expected)
            break;
        WaitForSingleObject(changed, INFINITE);
    }
    ok(value == expected, "%ls is %#lx\n", name, value);
    RegCloseKey(key);
    CloseHandle(changed);
}

static void check_number(BOOL capture, const WCHAR *subkey, const WCHAR *name, DWORD expected)
{
    DWORD value;

    ok(read_value(capture, subkey, name, (BYTE *)&value, sizeof(value)) == sizeof(value) && value == expected, "%ls is %#lx, expected %#lx\n", name, value, expected);
}

/* Windows stores these with the type and a one in front */
static void check_typed(BOOL capture, const WCHAR *subkey, const WCHAR *name, DWORD type, DWORD expected)
{
    DWORD value[3], size = read_value(capture, subkey, name, (BYTE *)value, sizeof(value));

    ok(size == sizeof(value) && value[0] == type && value[1] == 1 && value[2] == expected, "%ls has %lu bytes, type %lu, value %#lx, expected %#lx\n", name, size,
       value[0], value[2], expected);
}

static BOOL read_device(EDataFlow flow)
{
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    WCHAR *id;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "no enumerator: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, flow, eConsole, &device);
    IMMDeviceEnumerator_Release(enumerator);
    if (FAILED(hr))
        return FALSE;
    IMMDevice_GetId(device, &id);
    swprintf(device_key[flow == eCapture], ARRAYSIZE(device_key[0]), L"%ls%ls\\%ls", ENDPOINTS, flow == eCapture ? L"Capture" : L"Render", wcsrchr(id, L'{'));
    CoTaskMemFree(id);
    IMMDevice_Release(device);
    return TRUE;
}

static HWND open_properties(HANDLE process, int page)
{
    HWND list, dialog;

    SendMessageW(panel, PSM_SETCURSEL, page, 0);
    if ((list = find_control(panel, L"ListBox", NULL, 0)))
    {
        SendMessageW(list, LB_SETCURSEL, 0, 0);
        SendMessageW(GetParent(list), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(list), LBN_SELCHANGE), (LPARAM)list);
    }
    else if ((list = find_control(panel, L"SysListView32", NULL, 0)))
    {
        HANDLE target = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, panel_process);
        LVITEMW *remote = VirtualAllocEx(target, NULL, 4096, MEM_COMMIT, PAGE_READWRITE), item = { 0 };

        item.stateMask = item.state = LVIS_SELECTED | LVIS_FOCUSED;
        WriteProcessMemory(target, remote, &item, sizeof(item), NULL);
        SendMessageW(list, LVM_SETITEMSTATE, 0, (LPARAM)remote);
        VirtualFreeEx(target, remote, 0, MEM_RELEASE);
        CloseHandle(target);
    }
    ok(list != NULL, "no list of devices\n");
    PostMessageW(find_control(panel, L"Button", L"&Properties", 0), BM_CLICK, 0, 0);
    dialog = next_dialog(process);
    ok(dialog != NULL, "no properties\n");
    return dialog;
}

static DWORD default_state(BOOL capture)
{
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    DWORD state = 0;

    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator)))
        return 0;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, capture ? eCapture : eRender, eConsole, &device)))
    {
        IMMDevice_GetState(device, &state);
        IMMDevice_Release(device);
    }
    IMMDeviceEnumerator_Release(enumerator);
    return state;
}

static void test_general(BOOL capture)
{
    HWND edit = find_control(properties, L"Edit", NULL, 0);
    WCHAR old[128], stored[128];

    ok(find_control(properties, L"Button", L"Change &Icon", 0) != NULL, "no button for the icon\n");
    SendMessageW(edit, WM_GETTEXT, ARRAYSIZE(old), (LPARAM)old);
    SendMessageW(edit, WM_SETTEXT, 0, (LPARAM)L"Loud Box");
    apply(properties);
    read_value(capture, L"Properties", NAME, (BYTE *)stored, sizeof(stored));
    ok(!lstrcmpW(stored, L"Loud Box"), "the name is %ls\n", stored);
    SendMessageW(edit, WM_SETTEXT, 0, (LPARAM)old);
    apply(properties);
    read_value(capture, L"Properties", NAME, (BYTE *)stored, sizeof(stored));
    ok(!lstrcmpW(stored, old), "the name is %ls, expected %ls\n", stored, old);

    choose(properties, 0, 1);
    apply(properties);
    wait_number(device_key[capture], L"DeviceState", 0x10000001);
    ok(default_state(capture) == 0, "a disabled device is still the default\n");
    choose(properties, 0, 0);
    apply(properties);
    wait_number(device_key[capture], L"DeviceState", DEVICE_STATE_ACTIVE);
    ok(default_state(capture) == DEVICE_STATE_ACTIVE, "the enabled device is not the default\n");
}

static void test_exclusive(BOOL capture)
{
    HWND priority;

    click(properties, L"Allow applications");
    apply(properties);
    check_number(capture, L"Properties", EXCLUSIVE, 0);
    check_number(capture, L"Properties", PRIORITY, 0);
    priority = find_control(properties, L"Button", L"Give exclusive", 0);
    ok(!IsWindowEnabled(priority), "the priority can be chosen without exclusive streams\n");
    click(properties, L"Allow applications");
    apply(properties);
    check_number(capture, L"Properties", EXCLUSIVE, 1);
    check_number(capture, L"Properties", PRIORITY, 0);
    click(properties, L"Restore &Defaults");
    apply(properties);
    check_number(capture, L"Properties", EXCLUSIVE, 1);
    check_number(capture, L"Properties", PRIORITY, 1);
}

static void test_effects(void)
{
    HWND list = find_control(properties, L"SysListView32", NULL, 0);

    ok(SendMessageW(list, LVM_GETITEMCOUNT, 0, 0) >= 3, "%d enhancements\n", (int)SendMessageW(list, LVM_GETITEMCOUNT, 0, 0));
    click(properties, L"&Disable all enhancements");
    apply(properties);
    check_number(FALSE, L"FxProperties", NO_EFFECTS, 1);
    click(properties, L"&Disable all enhancements");
    apply(properties);
    check_number(FALSE, L"FxProperties", NO_EFFECTS, 0);

    check_item(list, 0, TRUE);
    apply(properties);
    check_typed(FALSE, EFFECTS, L"{1864a4e0-efc1-45e6-a675-5786cbf3b9f0},4", VT_I4, 2);
    check_typed(FALSE, EFFECTS, L"{61e8acb9-f04f-4f40-a65f-8f49fab3ba10},4", VT_I4, 80);
    check_typed(FALSE, EFFECTS, L"{ae7f0b2a-96fc-493a-9247-a019f1f701e1},3", VT_I4, 1);
    check_typed(FALSE, EFFECTS, L"{1b5c2483-0839-4523-ba87-95f89d27bd8c},3", VT_I4, 0);
    check_item(list, 1, TRUE);
    apply(properties);
    check_typed(FALSE, EFFECTS, L"{1b5c2483-0839-4523-ba87-95f89d27bd8c},3", VT_I4, 4);
    check_item(list, 0, FALSE);
    check_item(list, 1, FALSE);
    apply(properties);
    check_typed(FALSE, EFFECTS, L"{1864a4e0-efc1-45e6-a675-5786cbf3b9f0},4", VT_I4, 0);
    check_typed(FALSE, EFFECTS, L"{1b5c2483-0839-4523-ba87-95f89d27bd8c},3", VT_I4, 0);
}

static void check_spatial_client(BOOL on)
{
    static const struct { AudioObjectType type; float off[3], on[3]; } places[] =
    {
        { AudioObjectType_FrontLeft, { -1.44338f, 0.0f, -2.5f }, { -1.44338f, 0.0f, -2.5f } },
        { AudioObjectType_LowFrequency, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } },
        { AudioObjectType_SideRight, { 2.5f, 0.0f, 0.44082f }, { 1.82875f, 0.0f, 0.0f } },
        { AudioObjectType_BackLeft, { -1.44338f, 0.0f, 2.5f }, { -1.524f, 0.0f, 1.524f } },
        { AudioObjectType_TopFrontRight, { 0.72169f, 2.5f, -1.25f }, { 1.02498f, 1.2384f, -0.69501f } },
        { AudioObjectType_BottomBackLeft, { -0.72169f, -2.5f, 1.25f }, { -1.02498f, -1.2384f, 0.69501f } },
        { AudioObjectType_BackCenter, { 0.0f, 0.0f, 2.5f }, { 0.0f, 0.0f, 1.524f } },
    };
    static const struct { UINT32 least, most, available; } counts[] = { { 0, 1, 1 }, { 1, 3, 3 }, { 2, 1, 0 }, { 128, 128, 128 }, { 0, 129, 0 } };
    static const WAVEFORMATEX object_format = { WAVE_FORMAT_IEEE_FLOAT, 1, 48000, 48000 * 4, 4, 32, 0 };
    IMMDeviceEnumerator *enumerator = NULL;
    ISpatialAudioClient *client = NULL;
    IMMDevice *device = NULL;
    AudioObjectType mask = AudioObjectType_None;
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    UINT32 count = 77;
    HRESULT hr;
    UINT i;

    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    hr = IMMDevice_Activate(device, &IID_ISpatialAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&client);
    ok(hr == S_OK, "no spatial client: %#lx\n", hr);
    if (hr != S_OK)
        return;
    hr = ISpatialAudioClient_GetMaxDynamicObjectCount(client, &count);
    ok(hr == S_OK && count == (on ? 128 : 0), "%d: %#lx, %u dynamic objects\n", on, hr, count);
    hr = ISpatialAudioClient_GetNativeStaticObjectTypeMask(client, &mask);
    ok(hr == S_OK && mask == 0xffffe, "%d: %#lx, static objects %#x\n", on, hr, mask);
    for (i = 0; i < ARRAYSIZE(places); i++)
    {
        const float *expected = on ? places[i].on : places[i].off;
        float x = 99.0f, y = 99.0f, z = 99.0f;

        hr = ISpatialAudioClient_GetStaticObjectPosition(client, places[i].type, &x, &y, &z);
        ok(hr == S_OK && x - expected[0] < 1e-4f && expected[0] - x < 1e-4f && y - expected[1] < 1e-4f && expected[1] - y < 1e-4f &&
           z - expected[2] < 1e-4f && expected[2] - z < 1e-4f, "%d: object %#x: %#lx, %d %d %d of 1000\n", on, places[i].type, hr,
           (int)(x * 1000), (int)(y * 1000), (int)(z * 1000));
    }
    for (i = 0; i < ARRAYSIZE(counts); i++)
    {
        SpatialAudioObjectRenderStreamActivationParams params;
        const HRESULT expected = on && counts[i].available ? S_OK : E_INVALIDARG;
        ISpatialAudioObjectRenderStream *stream = NULL;
        PROPVARIANT value;

        ZeroMemory(&params, sizeof(params));
        params.ObjectFormat = &object_format;
        params.MinDynamicObjectCount = counts[i].least;
        params.MaxDynamicObjectCount = counts[i].most;
        params.Category = AudioCategory_GameEffects;
        params.EventHandle = event;
        PropVariantInit(&value);
        value.vt = VT_BLOB;
        value.blob.cbSize = sizeof(params);
        value.blob.pBlobData = (BYTE *)&params;
        hr = ISpatialAudioClient_ActivateSpatialAudioStream(client, &value, &IID_ISpatialAudioObjectRenderStream, (void **)&stream);
        ok(hr == expected, "%d: a stream of %u to %u objects: %#lx, expected %#lx\n", on, counts[i].least, counts[i].most, hr, expected);
        if (!stream)
            continue;
        count = 77;
        ISpatialAudioObjectRenderStream_GetAvailableDynamicObjectCount(stream, &count);
        ok(count == counts[i].available, "%u objects, expected %u\n", count, counts[i].available);
        ISpatialAudioObjectRenderStream_Release(stream);
    }
    ISpatialAudioClient_Release(client);
    IMMDevice_Release(device);
    IMMDeviceEnumerator_Release(enumerator);
    CloseHandle(event);
}

static void test_spatial(void)
{
    static const GUID headphones = { 0xb53d940c, 0xb846, 0x4831, { 0x9f, 0x76, 0xd1, 0x02, 0xb9, 0xb7, 0x25, 0xa0 } };
    static const GUID none;
    struct { DWORD type; DWORD one; DWORD zero[2]; GUID format; } value;
    DWORD size;

    choose(properties, 0, 1);
    apply(properties);
    size = read_value(FALSE, L"Properties", SPATIAL, (BYTE *)&value, sizeof(value));
    ok(size == sizeof(value) && value.type == VT_BLOB && value.one == 1 && !value.zero[0] && !value.zero[1] && IsEqualGUID(&value.format, &headphones),
       "the spatial format has %lu bytes, type %lu, %s\n", size, value.type, wine_dbgstr_guid(&value.format));
    choose(properties, 0, 0);
    apply(properties);
    size = read_value(FALSE, L"Properties", SPATIAL, (BYTE *)&value, sizeof(value));
    ok(size == sizeof(value) && IsEqualGUID(&value.format, &none), "the spatial format has %lu bytes, %s\n", size, wine_dbgstr_guid(&value.format));
}

static void test_listen(void)
{
    click(properties, L"Listen to this device");
    click(properties, L"Disable automatically");
    apply(properties);
    check_typed(TRUE, L"Properties", LISTEN, VT_BOOL, 0xffff);
    check_typed(TRUE, L"Properties", LISTEN_POWER, VT_BOOL, 0xffff);
    click(properties, L"Listen to this device");
    click(properties, L"Continue running");
    apply(properties);
    check_typed(TRUE, L"Properties", LISTEN, VT_BOOL, 0);
    check_typed(TRUE, L"Properties", LISTEN_POWER, VT_BOOL, 0);
}

static DWORD startup_off(const WCHAR *key, const WCHAR *name)
{
    DWORD value = 0, size = sizeof(value);

    RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &value, &size);
    return value;
}

static void test_sounds(HANDLE process)
{
    HWND box;
    BOOL on;

    SendMessageW(panel, PSM_SETCURSEL, 2, 0);
    while (WaitForSingleObject(process, 10) == WAIT_TIMEOUT && !SendMessageW(find_control(panel, L"SysTreeView32", NULL, 0), TVM_GETCOUNT, 0, 0));
    box = find_control(panel, L"Button", L"&Play Windows Startup sound", 0);
    on = SendMessageW(box, BM_GETCHECK, 0, 0) == BST_CHECKED;
    ok(on == !startup_off(STARTUP_CHOICE, L"UserSetting_DisableStartupSound"), "the startup sound is shown as %d\n", on);
    click(panel, L"&Play Windows Startup sound");
    apply(panel);
    wait_number(STARTUP_CHOICE, L"UserSetting_DisableStartupSound", on);
    wait_number(STARTUP, L"DisableStartupSound", on);
}

static void test_communications(void)
{
    static const struct { const WCHAR *text; DWORD value; } choices[] = { { L"Mute all", 0 }, { L"50%", 2 }, { L"Do nothing", 3 }, { L"80%", 1 } };
    DWORD value, size;
    UINT i;

    SendMessageW(panel, PSM_SETCURSEL, 3, 0);
    for (i = 0; i < ARRAYSIZE(choices); i++)
    {
        click(panel, choices[i].text);
        apply(panel);
        size = sizeof(value);
        value = 77;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Multimedia\\Audio", L"UserDuckingPreference", RRF_RT_REG_DWORD, NULL, &value, &size);
        ok(value == choices[i].value, "%ls stores %lu\n", choices[i].text, value);
    }
}

static BOOL open_panel(PROCESS_INFORMATION *process)
{
    WCHAR command[] = L"rundll32.exe shell32.dll,Control_RunDLL mmsys.cpl";
    STARTUPINFOW startup = { sizeof(startup) };

    ok(CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, process), "no panel: %lu\n", GetLastError());
    panel_process = process->dwProcessId;
    ignored_count = 0;
    panel = next_dialog(process->hProcess);
    ok(panel != NULL, "no window\n");
    return panel != NULL;
}

static void close_panel(PROCESS_INFORMATION *process)
{
    PostMessageW(panel, WM_COMMAND, IDCANCEL, 0);
    WaitForSingleObject(process->hProcess, INFINITE);
    CloseHandle(process->hThread);
    CloseHandle(process->hProcess);
}

START_TEST(SoundPanel)
{
    PROCESS_INFORMATION process;
    BOOL playback, recording, wow64 = FALSE;
    UINT i;

    IsWow64Process(GetCurrentProcess(), &wow64);
    if (wow64)
    {
        skip("the 32-bit panel of a 64-bit system has no enhancements\n");
        return;
    }
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    playback = read_device(eRender);
    recording = read_device(eCapture);
    if (open_panel(&process))
    {
        check_tabs(panel, "Playback|Recording|Sounds|Communications|");
        if (playback && (properties = open_properties(process.hProcess, 0)))
        {
            check_tabs(properties, "General|Levels|Enhancements|Advanced|Spatial sound|");
            SendMessageW(properties, PSM_SETCURSEL, 1, 0);
            ok(find_control(properties, L"Button", L"&Balance", 0) != NULL, "no balance\n");
            SendMessageW(properties, PSM_SETCURSEL, 2, 0);
            test_effects();
            SendMessageW(properties, PSM_SETCURSEL, 3, 0);
            test_exclusive(FALSE);
            SendMessageW(properties, PSM_SETCURSEL, 4, 0);
            test_spatial();
            SendMessageW(properties, PSM_SETCURSEL, 0, 0);
            test_general(FALSE);
            SendMessageW(properties, WM_COMMAND, IDCANCEL, 0);
        }
        else
            skip("no playback device\n");
        if (recording && (properties = open_properties(process.hProcess, 1)))
        {
            check_tabs(properties, "General|Listen|Levels|Advanced|");
            SendMessageW(properties, PSM_SETCURSEL, 1, 0);
            test_listen();
            SendMessageW(properties, PSM_SETCURSEL, 3, 0);
            test_exclusive(TRUE);
            SendMessageW(properties, WM_COMMAND, IDCANCEL, 0);
        }
        else
            skip("no recording device\n");
        test_communications();
        close_panel(&process);
    }
    /* The endpoint starts again after this change, so each has a panel of its own */
    for (i = 0; i < 2 && playback && open_panel(&process); i++)
    {
        if ((properties = open_properties(process.hProcess, 0)))
        {
            SendMessageW(properties, PSM_SETCURSEL, 4, 0);
            choose(properties, 0, !i);
            apply(properties);
            SendMessageW(properties, WM_COMMAND, IDCANCEL, 0);
        }
        close_panel(&process);
        check_spatial_client(!i);
    }
    /* Windows keeps only the first change of one panel */
    for (i = 0; i < 2 && open_panel(&process); i++)
    {
        test_sounds(process.hProcess);
        close_panel(&process);
    }
    CoUninitialize();
}
