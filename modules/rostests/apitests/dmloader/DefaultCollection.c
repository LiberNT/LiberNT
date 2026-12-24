/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the General MIDI collection every DirectMusic loader starts with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#include <objbase.h>
#include <dmusici.h>

#define GM_PROGRAMS 128
#define DRUM_PATCH 0x80000000

static
VOID
CheckCollection(
    _In_ IDirectMusicCollection *Collection,
    _In_ PCSTR Source)
{
    IDirectMusicInstrument *Instrument;
    WCHAR Name[MAX_PATH];
    DWORD Patch, Program;
    HRESULT hr;

    for (Program = 0; Program <= GM_PROGRAMS; Program++)
    {
        DWORD Wanted = (Program == GM_PROGRAMS) ? DRUM_PATCH : Program;

        Instrument = NULL;
        hr = IDirectMusicCollection_GetInstrument(Collection, Wanted, &Instrument);
        ok(hr == S_OK, "%s: patch %08lx: hr %08lx\n", Source, Wanted, hr);
        if (hr != S_OK)
            continue;
        Patch = MAXDWORD;
        hr = IDirectMusicInstrument_GetPatch(Instrument, &Patch);
        ok(hr == S_OK, "%s: patch %08lx: GetPatch %08lx\n", Source, Wanted, hr);
        ok(Patch == Wanted, "%s: patch %08lx reports %08lx\n", Source, Wanted, Patch);
        IDirectMusicInstrument_Release(Instrument);
    }

    Name[0] = UNICODE_NULL;
    hr = IDirectMusicCollection_EnumInstrument(Collection, GM_PROGRAMS, &Patch, Name, ARRAYSIZE(Name));
    ok(hr == S_OK, "%s: instrument 128: hr %08lx\n", Source, hr);
    ok(Name[0] != UNICODE_NULL, "%s: instrument 128 has no name\n", Source);
}

static
VOID
TestLoad(
    _In_ DWORD ValidData,
    _In_opt_ PCWSTR FileName,
    _In_ PCSTR Source)
{
    IDirectMusicCollection *Collection = NULL;
    IDirectMusicLoader8 *Loader;
    DMUS_OBJECTDESC Desc;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IDirectMusicLoader8, (PVOID *)&Loader);
    ok(hr == S_OK, "%s: no loader, hr %08lx\n", Source, hr);
    if (hr != S_OK)
        return;

    ZeroMemory(&Desc, sizeof(Desc));
    Desc.dwSize = sizeof(Desc);
    Desc.dwValidData = DMUS_OBJ_CLASS | ValidData;
    Desc.guidClass = CLSID_DirectMusicCollection;
    Desc.guidObject = GUID_DefaultGMCollection;
    if (FileName != NULL)
        lstrcpynW(Desc.wszFileName, FileName, ARRAYSIZE(Desc.wszFileName));
    hr = IDirectMusicLoader8_GetObject(Loader, &Desc, &IID_IDirectMusicCollection, (PVOID *)&Collection);
    ok(hr == S_OK, "%s: GetObject %08lx\n", Source, hr);
    if (hr == S_OK)
    {
        CheckCollection(Collection, Source);
        IDirectMusicCollection_Release(Collection);
    }
    IDirectMusicLoader8_Release(Loader);
}

START_TEST(DefaultCollection)
{
    WCHAR Bank[MAX_PATH], Registered[MAX_PATH];
    DWORD Size = sizeof(Registered), Type = REG_NONE;
    LONG Error;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %08lx\n", hr);

    GetSystemDirectoryW(Bank, ARRAYSIZE(Bank));
    lstrcatW(Bank, L"\\drivers\\gm.dls");
    ok(GetFileAttributesW(Bank) != INVALID_FILE_ATTRIBUTES, "%ls: error %lu\n", Bank, GetLastError());

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\DirectMusic", L"GMFilePath",
                         RRF_RT_ANY, &Type, Registered, &Size);
    ok(Error == ERROR_SUCCESS, "GMFilePath: error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        trace("GMFilePath type %lu: %ls\n", Type, Registered);
        ok(GetFileAttributesW(Registered) != INVALID_FILE_ATTRIBUTES, "%ls: error %lu\n", Registered, GetLastError());
    }

    TestLoad(DMUS_OBJ_OBJECT, NULL, "by object");
    TestLoad(DMUS_OBJ_FILENAME | DMUS_OBJ_FULLPATH, Bank, "by file");

    CoUninitialize();
}
