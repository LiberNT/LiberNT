#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <oleauto.h>
#include <initguid.h>
#include <uiautomation.h>
#include <tlhelp32.h>

static BOOL IsSettingsProcess(DWORD Pid)
{
    WCHAR Path[1024], *Name;
    DWORD Size = _countof(Path);
    HANDLE Process;
    BOOL Result = FALSE;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
    if (!Process)
        return FALSE;
    if (QueryFullProcessImageNameW(Process, 0, Path, &Size))
    {
        Name = wcsrchr(Path, L'\\');
        Result = !lstrcmpiW(Name ? Name + 1 : Path, L"SystemSettings.exe");
    }
    CloseHandle(Process);
    return Result;
}

static BOOL CALLBACK FindSettingsChild(HWND Window, LPARAM Param)
{
    DWORD Pid = 0;
    GetWindowThreadProcessId(Window, &Pid);
    if (IsSettingsProcess(Pid))
    {
        *(BOOL *)Param = TRUE;
        return FALSE;
    }
    return TRUE;
}

static BOOL IsSettingsForeground(HWND Window)
{
    DWORD Pid = 0;
    BOOL Found = FALSE;
    if (!Window || !IsWindowVisible(Window))
        return FALSE;
    GetWindowThreadProcessId(Window, &Pid);
    if (IsSettingsProcess(Pid))
        return TRUE;
    EnumChildWindows(Window, FindSettingsChild, (LPARAM)&Found);
    return Found;
}

static BOOL HasInputDesktop(void)
{
    HDESK Input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    HDESK Thread = GetThreadDesktop(GetCurrentThreadId());
    WCHAR InputName[256], ThreadName[256];
    BOOL Result = FALSE;
    if (Input && Thread &&
        GetUserObjectInformationW(Input, UOI_NAME, InputName, sizeof(InputName), NULL) &&
        GetUserObjectInformationW(Thread, UOI_NAME, ThreadName, sizeof(ThreadName), NULL))
        Result = !lstrcmpiW(InputName, ThreadName);
    if (Input)
        CloseDesktop(Input);
    return Result;
}

static int SettingsProcessExists(void)
{
    PROCESSENTRY32W Entry = { 0 };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    BOOL More;
    int Found = 0;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return -1;
    Entry.dwSize = sizeof(Entry);
    More = Process32FirstW(Snapshot, &Entry);
    if (!More)
        Found = -1;
    while (More)
    {
        if (!lstrcmpiW(Entry.szExeFile, L"SystemSettings.exe"))
        {
            Found = 1;
            break;
        }
        More = Process32NextW(Snapshot, &Entry);
        if (!More && GetLastError() != ERROR_NO_MORE_FILES)
            Found = -1;
    }
    CloseHandle(Snapshot);
    return Found;
}

START_TEST(SettingsColdFocus)
{
    IUIAutomation *Automation = NULL;
    IUIAutomationElement *Element = NULL;
    HWND Foreground = NULL;
    DWORD Start, ThreadId;
    GUITHREADINFO Gui = { 0 };
    WCHAR ClassName[64];
    int Pid = 0, Type = 0, Existing;
    BOOL Focus = FALSE, Classic = FALSE, Uia = FALSE, ComInitialized = FALSE;
    HRESULT Hr, PidHr = E_FAIL, TypeHr = E_FAIL, FocusHr = E_FAIL;

    if (!winetest_interactive)
    {
        skip("set WINETEST_INTERACTIVE=1 for the manual cold Settings focus test\n");
        return;
    }
    if (!HasInputDesktop())
    {
        skip("an accessible input desktop is required\n");
        return;
    }
    Existing = SettingsProcessExists();
    if (Existing != 0)
    {
        skip("cannot establish cold start: process check returned %d\n", Existing);
        return;
    }
    Hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(Hr))
    {
        ComInitialized = TRUE;
        Hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
                              &IID_IUIAutomation, (void **)&Automation);
    }
    trace("UI Automation initialization: %#lx\n", Hr);
    trace("Press Win+I within 90 seconds and leave Settings foreground.\n");
    Start = GetTickCount();
    while (GetTickCount() - Start < 90000)
    {
        Foreground = GetForegroundWindow();
        if (IsSettingsForeground(Foreground))
            break;
        Foreground = NULL;
        Sleep(200);
    }
    if (!Foreground)
    {
        skip("Settings foreground window was not identified within 90 seconds\n");
        goto cleanup;
    }
    Sleep(2000);
    if (GetForegroundWindow() != Foreground || !IsSettingsForeground(Foreground))
    {
        skip("Settings lost the foreground during the settle period\n");
        goto cleanup;
    }
    ThreadId = GetWindowThreadProcessId(Foreground, NULL);
    Gui.cbSize = sizeof(Gui);
    if (GetGUIThreadInfo(ThreadId, &Gui) && Gui.hwndFocus && IsWindow(Gui.hwndFocus) &&
        IsChild(Foreground, Gui.hwndFocus) &&
        GetClassNameW(Gui.hwndFocus, ClassName, _countof(ClassName)))
        Classic = !lstrcmpiW(ClassName, L"Edit");
    trace("classic focus: hwnd=%p class=%s edit=%d\n", Gui.hwndFocus,
          Classic ? "Edit" : "other or unavailable", Classic);

    Hr = E_FAIL;
    if (Automation)
    {
        Hr = IUIAutomation_GetFocusedElement(Automation, &Element);
        if (SUCCEEDED(Hr) && Element)
        {
            PidHr = IUIAutomationElement_get_CurrentProcessId(Element, &Pid);
            TypeHr = IUIAutomationElement_get_CurrentControlType(Element, &Type);
            FocusHr = IUIAutomationElement_get_CurrentHasKeyboardFocus(Element, &Focus);
            Uia = SUCCEEDED(PidHr) && IsSettingsProcess((DWORD)Pid) &&
                  SUCCEEDED(TypeHr) && Type == UIA_EditControlTypeId &&
                  SUCCEEDED(FocusHr) && Focus;
        }
    }
    trace("UI Automation focus: element=%#lx pid=%d (%#lx) type=%d (%#lx) focused=%d (%#lx) accepted=%d\n",
          Hr, Pid, PidHr, Type, TypeHr, Focus, FocusHr, Uia);
    if (GetForegroundWindow() != Foreground || !IsSettingsForeground(Foreground))
    {
        skip("Settings lost the foreground while focus was sampled\n");
        goto cleanup;
    }
    ok(Classic || Uia, "Settings did not initially focus an Edit control\n");

cleanup:
    if (Element)
        IUIAutomationElement_Release(Element);
    if (Automation)
        IUIAutomation_Release(Automation);
    if (ComInitialized)
        CoUninitialize();
}
