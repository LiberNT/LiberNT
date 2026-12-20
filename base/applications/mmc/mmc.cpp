/*
 * PROJECT:     ReactOS Management Console
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entrypoint of the application
 * COPYRIGHT:   Copyright 2006-2007 Thomas Weidenmueller
 *              Copyright 2017-2020 Mark Jansen (mark.jansen@reactos.org)
 */

#include "precomp.h"


static BOOL
GetConsoleFileName(CAtlString &FileName)
{
    WCHAR Path[MAX_PATH];
    LPWSTR *Arguments;
    DWORD Length;
    int Count;
    BOOL Found = FALSE;

    Arguments = CommandLineToArgvW(GetCommandLineW(), &Count);
    if (Arguments == NULL)
        return FALSE;

    if (Count > 1 && Arguments[1][0] != L'/' && Arguments[1][0] != L'-')
    {
        Length = GetFullPathNameW(Arguments[1], _countof(Path), Path, NULL);
        if (Length != 0 && Length < _countof(Path))
            FileName = Path;
        else
            FileName = Arguments[1];
        Found = TRUE;
    }

    LocalFree((HLOCAL)Arguments);
    return Found;
}

static BOOL
LaunchConsoleTarget(const CAtlString &FileName, int nShowCmd)
{
    MscFile File(FileName.GetString());
    IXMLDOMElement *pRootElement = NULL;
    IXMLDOMElement *pLaunchElement = NULL;
    SHELLEXECUTEINFOW Info;
    VARIANT Target, Parameters;
    BOOL Launched = FALSE;

    VariantInit(&Target);
    VariantInit(&Parameters);

    if (File.CreateAndInitDOM() != S_OK || File.LoadDOM() != S_OK || File.CheckMscFile(&pRootElement) != S_OK)
        goto done;

    if (File.GetElement(pRootElement, (LPWSTR)L"RosLaunch", &pLaunchElement) != S_OK || pLaunchElement == NULL)
        goto done;

    if (File.GetAttribute(pLaunchElement, (LPWSTR)L"File", &Target) != S_OK ||
        V_VT(&Target) != VT_BSTR || V_BSTR(&Target) == NULL || V_BSTR(&Target)[0] == UNICODE_NULL)
    {
        goto done;
    }

    if (File.GetAttribute(pLaunchElement, (LPWSTR)L"Parameters", &Parameters) != S_OK || V_VT(&Parameters) != VT_BSTR)
        VariantClear(&Parameters);

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SEE_MASK_DOENVSUBST | SEE_MASK_FLAG_DDEWAIT | SEE_MASK_FLAG_NO_UI;
    Info.lpFile = V_BSTR(&Target);
    Info.lpParameters = (V_VT(&Parameters) == VT_BSTR) ? V_BSTR(&Parameters) : NULL;
    Info.nShow = nShowCmd;
    Launched = ShellExecuteExW(&Info);

done:
    VariantClear(&Parameters);
    VariantClear(&Target);
    SAFE_RELEASE(pLaunchElement);
    SAFE_RELEASE(pRootElement);
    return Launched;
}

static BOOL
RunRosLaunch(const CAtlString &FileName, int nShowCmd)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    BOOL Launched;

    if (FAILED(hr))
        return FALSE;

    Launched = LaunchConsoleTarget(FileName, nShowCmd);
    CoUninitialize();
    return Launched;
}

class CMMCModule : public CAtlExeModuleT<CMMCModule>
{
public:
    CMainWnd m_MainWnd;
    HACCEL m_hAccel;

    CAtlString m_Filename;
    BOOL m_HasFilename;

    HRESULT PreMessageLoop(int nShowCmd)
    {
        HRESULT hr = RegisterClassObjects(CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE);
        if (FAILED_UNEXPECTEDLY(hr))
            return hr;

        m_hAccel = LoadAcceleratorsW(_AtlBaseModule.GetModuleInstance(), MAKEINTRESOURCEW(IDA_MMC));
        if (!m_hAccel)
        {
            DPRINT1("ERROR: Failed to load accelerators\n");
            return E_FAIL;
        }

        WNDPROC ret = NULL;
        if (!CConsoleWnd::GetWndClassInfo().Register(&ret))
        {
            DPRINT1("ERROR: Failed to register CConsoleWnd class\n");
            return E_FAIL;
        }

        if (!m_MainWnd.Create(NULL, NULL, L"",
                                WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, WS_EX_WINDOWEDGE,
                                0U, m_HasFilename ? (LPVOID)m_Filename.GetString() : NULL))
        {
            DPRINT1("ERROR: Failed to create m_MainWnd\n");
            return E_FAIL;
        }

        m_MainWnd.ShowWindow(nShowCmd);
        if (m_HasFilename)
            m_MainWnd.OpenConsoleFile(m_Filename);
        return S_OK;
    }


    void RunMessageLoop()
    {
        MSG msg;
        BOOL bRet;
        while ((bRet = GetMessageW(&msg, NULL, 0, 0)) != 0)
        {
            if (bRet == -1)
            {
                DPRINT1("ERROR: GetMessage\n");
                break;
            }
            if (!TranslateMDISysAccel(m_MainWnd.m_MDIClient, &msg) &&
                !TranslateAcceleratorW(m_MainWnd, m_hAccel, &msg))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }

    // We want apartment threading.
    // The default UninitializeCom works fine, so we do not need to implement that
    static HRESULT InitializeCom()
    {
        return ::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    }
};

static CMMCModule g_AtlModule;

int WINAPI
wWinMain(HINSTANCE /*hInstance*/,
          HINSTANCE /*hPrevInstance*/,
          LPWSTR /*lpCmdLine*/,
          int nCmdShow)
{
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES | ICC_COOL_CLASSES };

    g_AtlModule.m_HasFilename = GetConsoleFileName(g_AtlModule.m_Filename);
    if (g_AtlModule.m_HasFilename && RunRosLaunch(g_AtlModule.m_Filename, nCmdShow))
        return 0;

    if (!InitCommonControlsEx(&icc))
    {
        DPRINT1("ERROR: InitCommonControlsEx\n");
    }

    return g_AtlModule.WinMain(nCmdShow);
}
