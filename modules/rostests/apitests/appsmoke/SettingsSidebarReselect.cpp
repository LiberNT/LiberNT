#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <uiautomation.h>
#include <atlbase.h>
#include <atlcom.h>
#include <stdio.h>

static HRESULT FindVisibleLabel(IUIAutomation *automation, IUIAutomationElement *root,
                                const WCHAR *label, const WCHAR *className, CONTROLTYPEID type, bool *found)
{
    *found = false;
    CComVariant value(label);
    CComPtr<IUIAutomationCondition> condition;
    HRESULT hr = automation->CreatePropertyCondition(UIA_NamePropertyId, value, &condition);
    if (FAILED(hr))
        return hr;

    CComPtr<IUIAutomationElementArray> result;
    hr = root->FindAll(TreeScope_Descendants, condition, &result);
    if (FAILED(hr))
        return hr;

    int count = 0;
    hr = result->get_Length(&count);
    if (FAILED(hr))
        return hr;

    for (int i = 0; i < count; ++i)
    {
        CComPtr<IUIAutomationElement> child;
        CComBSTR currentClass;
        CONTROLTYPEID currentType = 0;
        BOOL hidden = TRUE;
        if (SUCCEEDED(result->GetElement(i, &child)) &&
            SUCCEEDED(child->get_CurrentControlType(&currentType)) && currentType == type &&
            SUCCEEDED(child->get_CurrentIsOffscreen(&hidden)) && !hidden &&
            SUCCEEDED(child->get_CurrentClassName(&currentClass)) && currentClass &&
            !wcscmp(currentClass, className))
        {
            *found = true;
            break;
        }
    }
    return S_OK;
}

static bool ReadWindowsPage(IUIAutomation *automation, HWND window, bool *background, bool *landing)
{
    CComPtr<IUIAutomationElement> root;
    if (FAILED(automation->ElementFromHandle(window, &root)))
        return false;

    bool navigation = false;
    return SUCCEEDED(FindVisibleLabel(automation, root, L"Personalization",
                                     L"Microsoft.UI.Xaml.Controls.NavigationViewItem", UIA_ListItemControlTypeId, &navigation)) &&
           navigation &&
           SUCCEEDED(FindVisibleLabel(automation, root, L"Background",
                                     L"Microsoft.UI.Xaml.Controls.BreadcrumbBarItem", UIA_ButtonControlTypeId, background)) &&
           SUCCEEDED(FindVisibleLabel(automation, root, L"Background",
                                     L"ListViewItem", UIA_ListItemControlTypeId, landing));
}

static DWORD_PTR ReadCaret(HWND tree)
{
    DWORD_PTR caret = 0;
    if (!SendMessageTimeoutW(tree, TVM_GETNEXTITEM, TVGN_CARET, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &caret))
        return 0;
    return caret;
}

static bool ReadLiberNTBackground(HWND breadcrumb)
{
    WCHAR markup[256];
    DWORD_PTR size = 0;
    return IsWindowVisible(breadcrumb) &&
           SendMessageTimeoutW(breadcrumb, WM_GETTEXT, _countof(markup), reinterpret_cast<LPARAM>(markup),
                               SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &size) && size &&
           wcsstr(markup, L"Personalization") && wcsstr(markup, L"Background");
}

START_TEST(SettingsSidebarReselect)
{
    if (!winetest_interactive || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("This test requires an interactive US English session\n");
        return;
    }

    HINSTANCE opened = ShellExecuteW(NULL, L"open", L"ms-settings:", NULL, NULL, SW_SHOWNORMAL);
    ok(reinterpret_cast<INT_PTR>(opened) > 32, "Could not open Settings\n");
    if (reinterpret_cast<INT_PTR>(opened) <= 32)
        return;

    HWND window = NULL;
    bool libernt = false;
    for (unsigned int attempt = 0; attempt < 25; ++attempt)
    {
        window = FindWindowW(L"LiberNTSettingsWindow", NULL);
        libernt = window != NULL;
        if (!window)
            window = FindWindowW(NULL, L"Settings");
        if (window && GetForegroundWindow() == window)
            break;
        Sleep(500);
    }
    ok(window && GetForegroundWindow() == window, "Settings did not become foreground\n");
    if (!window || GetForegroundWindow() != window)
        return;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "COM initialization returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    {
        CComPtr<IUIAutomation> automation;
        HWND tree = NULL, breadcrumb = NULL;
        DWORD_PTR caret = 0;
        bool background = false, landing = false;
        HRESULT ui = S_OK;
        if (libernt)
        {
            tree = GetDlgItem(window, 104);
            breadcrumb = GetDlgItem(window, 105);
        }
        else
        {
            ui = CoCreateInstance(__uuidof(CUIAutomation), NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
        }

        DWORD_PTR home = 0;
        bool homeReady = false;
        for (unsigned int attempt = 0; attempt < 24 && SUCCEEDED(ui); ++attempt)
        {
            if (libernt)
            {
                home = tree && breadcrumb ? ReadCaret(tree) : 0;
                homeReady = home && !IsWindowVisible(breadcrumb);
            }
            else
                homeReady = ReadWindowsPage(automation, window, &background, &landing) && !background && !landing;
            if (homeReady)
                break;
            Sleep(500);
        }
        ok(homeReady, "Settings did not show its starting page and sidebar, UIA %#lx\n", ui);

        bool category = false;
        if (homeReady)
        {
            trace("SETTINGS_HOME_READY\n");
            fflush(stdout);
            FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
            const ULONGLONG until = GetTickCount64() + 65000;
            while (GetTickCount64() < until && IsWindow(window))
            {
                if (GetForegroundWindow() == window)
                {
                    if (libernt)
                    {
                        caret = ReadCaret(tree);
                        category = caret && caret != home && !IsWindowVisible(breadcrumb);
                    }
                    else
                        category = ReadWindowsPage(automation, window, &background, &landing) && !background && landing;
                }
                if (category)
                    break;
                Sleep(500);
            }
            ok(category, "The Personalization landing did not appear\n");
        }

        bool ready = false;
        if (category)
        {
            trace("SETTINGS_CATEGORY_READY\n");
            fflush(stdout);
            FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
            const ULONGLONG until = GetTickCount64() + 65000;
            while (GetTickCount64() < until && IsWindow(window))
            {
                if (GetForegroundWindow() == window)
                {
                    if (libernt)
                        ready = ReadCaret(tree) == caret && ReadLiberNTBackground(breadcrumb);
                    else
                        ready = ReadWindowsPage(automation, window, &background, &landing) && background && !landing;
                }
                if (ready)
                    break;
                Sleep(500);
            }
            ok(ready, "Clicking Background did not open its page under Personalization\n");
        }

        if (ready)
        {
            trace("SETTINGS_SIDEBAR_READY\n");
            fflush(stdout);
            FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
            bool returned = false;
            const ULONGLONG until = GetTickCount64() + 65000;
            while (GetTickCount64() < until && IsWindow(window))
            {
                if (GetForegroundWindow() == window)
                {
                    if (libernt)
                        returned = !IsWindowVisible(breadcrumb) && ReadCaret(tree) == caret;
                    else
                        returned = ReadWindowsPage(automation, window, &background, &landing) && !background && landing;
                }
                if (returned)
                    break;
                Sleep(500);
            }
            ok(returned, "The category landing did not replace the Background page\n");
        }
    }
    CoUninitialize();
}
