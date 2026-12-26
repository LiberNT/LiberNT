/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     File Explorer window threads
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "cabinet.h"
#include <shellframe.h>
#include <browseui_undoc.h>

extern "C" HRESULT WINAPI SHOpenFolderWindow(PIE_THREAD_PARAM_BLOCK parameters);
extern "C" IEThreadParamBlock *WINAPI SHCreateIETHREADPARAM(long param8, long paramC, IUnknown *param10,
                                                            IUnknown *param14);

HRESULT
Cabinet_RunWindow(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd, PCWSTR readyEvent,
                  PCWSTR slowPath, BOOL selectSlow)
{
    CCabinetWindow *window;
    HRESULT hr;
    MSG msg;
    PIDLIST_ABSOLUTE fallback = NULL;

    if (!ShellFrame::Startup())
        return E_FAIL;
    if (!pidl && !slowPath && SUCCEEDED(Cabinet_GetDefaultFolder(&fallback)))
        pidl = fallback;
    window = new CCabinetWindow();
    if (!window)
        hr = E_OUTOFMEMORY;
    else if (slowPath)
        hr = window->OpenPath(slowPath, selectSlow, showCmd ? showCmd : SW_SHOWNORMAL, readyEvent);
    else
        hr = window->Open(pidl, select, showCmd ? showCmd : SW_SHOWNORMAL, readyEvent);
    if (SUCCEEDED(hr))
    {
        while (GetMessageW(&msg, NULL, 0, 0) > 0)
        {
            if (!window->TranslateAcceleratorMessage(&msg))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    delete window;
    if (fallback)
        ILFree(fallback);
    ShellFrame::Shutdown();
    return hr;
}

HRESULT
Cabinet_OpenWindow(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd)
{
    PIE_THREAD_PARAM_BLOCK parameters;
    HRESULT hr;

    UNREFERENCED_PARAMETER(select);
    parameters = SHCreateIETHREADPARAM(0, showCmd, NULL, NULL);
    if (!parameters)
        return E_OUTOFMEMORY;
    parameters->directoryPIDL = ILClone(pidl);
    hr = SHOpenFolderWindow(parameters);
    return hr;
}
