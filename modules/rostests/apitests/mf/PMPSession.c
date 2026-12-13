/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test MFCreatePMPMediaSession
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>

typedef HRESULT (WINAPI *PFN_CREATE_PMP_SESSION)(DWORD, IMFAttributes *, IMFMediaSession **, IMFActivate **);

static PFN_CREATE_PMP_SESSION CreatePMPSession;

static void
CheckSession(DWORD Flags, BOOL WithEnabler, BOOL WithConfig)
{
    IMFMediaSession *Session = (IMFMediaSession *)0xdeadbeef;
    IMFActivate *Enabler = (IMFActivate *)0xdeadbeef;
    IMFAttributes *Config = NULL;
    IUnknown *Unknown;
    DWORD Caps;
    HRESULT hr;

    if (WithConfig)
        MFCreateAttributes(&Config, 1);
    hr = CreatePMPSession(Flags, Config, &Session, WithEnabler ? &Enabler : NULL);
    ok(hr == S_OK, "flags 0x%lx: 0x%lx\n", Flags, hr);
    if (WithEnabler)
        ok(Enabler == NULL, "flags 0x%lx: enabler %p\n", Flags, Enabler);
    if (SUCCEEDED(hr))
    {
        ok(Session != NULL, "flags 0x%lx: no session\n", Flags);
        ok(IMFMediaSession_QueryInterface(Session, &IID_IMFMediaEventGenerator, (void **)&Unknown) == S_OK,
           "flags 0x%lx: no IMFMediaEventGenerator\n", Flags);
        IUnknown_Release(Unknown);
        Caps = 0xdeadbeef;
        ok(IMFMediaSession_GetSessionCapabilities(Session, &Caps) == S_OK, "flags 0x%lx: GetSessionCapabilities failed\n", Flags);
        ok(Caps != 0xdeadbeef, "flags 0x%lx: capabilities not written\n", Flags);
        ok(IMFMediaSession_Shutdown(Session) == S_OK, "flags 0x%lx: Shutdown failed\n", Flags);
        hr = IMFMediaSession_GetSessionCapabilities(Session, &Caps);
        if (Flags & MFPMPSESSION_IN_PROCESS)
            ok(hr == MF_E_SHUTDOWN, "flags 0x%lx: capabilities after Shutdown: 0x%lx\n", Flags, hr);
        else
            trace("flags 0x%lx: capabilities after Shutdown: 0x%lx\n", Flags, hr);
        IMFMediaSession_Release(Session);
    }
    else
    {
        ok(Session == NULL, "flags 0x%lx: session %p after a failure\n", Flags, Session);
    }
    if (Config)
        IMFAttributes_Release(Config);
}

START_TEST(PMPSession)
{
    IMFMediaSession *Session;
    HMODULE Module;
    HRESULT hr;

    Module = LoadLibraryW(L"mf.dll");
    CreatePMPSession = Module ? (PFN_CREATE_PMP_SESSION)GetProcAddress(Module, "MFCreatePMPMediaSession") : NULL;
    if (!CreatePMPSession)
    {
        skip("MFCreatePMPMediaSession is not available\n");
        return;
    }
    ok(MFStartup(MF_VERSION, MFSTARTUP_FULL) == S_OK, "MFStartup failed\n");

    Session = (IMFMediaSession *)0xdeadbeef;
    hr = CreatePMPSession(0x4, NULL, &Session, NULL);
    ok(hr == S_OK, "unknown flag: 0x%lx\n", hr);
    if (SUCCEEDED(hr) && Session)
    {
        IMFMediaSession_Shutdown(Session);
        IMFMediaSession_Release(Session);
    }

    CheckSession(MFPMPSESSION_IN_PROCESS, TRUE, FALSE);
    CheckSession(MFPMPSESSION_IN_PROCESS, FALSE, TRUE);
    CheckSession(MFPMPSESSION_UNPROTECTED_PROCESS, TRUE, TRUE);
    CheckSession(MFPMPSESSION_UNPROTECTED_PROCESS | MFPMPSESSION_IN_PROCESS, TRUE, FALSE);
    CheckSession(0, TRUE, FALSE);

    MFShutdown();
    FreeLibrary(Module);
}
