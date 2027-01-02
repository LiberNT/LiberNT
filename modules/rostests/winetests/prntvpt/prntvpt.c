/*
 * Copyright 2019 Dmitry Timoshkov
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define COBJMACROS

#include <stdarg.h>

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <objbase.h>
#include <prntvpt.h>

#include "wine/test.h"

static WCHAR default_name[256];

struct hprov_data
{
    HPTPROVIDER hprov;
    HRESULT hr;
};

static DWORD WINAPI CloseProvider_proc(void *param)
{
    struct hprov_data *data = param;

    data->hr = PTCloseProvider(data->hprov);

    return 0;
}

static void test_PTOpenProvider(void)
{
    DWORD tid, i;
    HPTPROVIDER hprov;
    HRESULT hr;
    HANDLE hthread;
    struct hprov_data data;

    hr = PTOpenProvider(default_name, 1, &hprov);
    ok(hr == S_OK, "got %#lx\n", hr);

    data.hprov = hprov;
    hthread = CreateThread(NULL, 0, CloseProvider_proc, &data, 0, &tid);
    WaitForSingleObject(hthread, INFINITE);
    CloseHandle(hthread);
    ok(data.hr == E_HANDLE || data.hr == E_INVALIDARG /* XP */ || broken(data.hr == S_OK) /* Win8 */, "got %#lx\n", data.hr);

    if (data.hr != S_OK)
    {
        hr = PTCloseProvider(hprov);
        ok(hr == S_OK, "got %#lx\n", hr);
    }

    hr = PTOpenProvider(default_name, 0, &hprov);
    ok(hr == E_INVALIDARG, "got %#lx\n", hr);

    for (i = 2; i < 20; i++)
    {
        hr = PTOpenProvider(default_name, i, &hprov);
        ok(hr == 0x80040001 || hr == E_INVALIDARG /* Wine */, "%lu: got %#lx\n", i, hr);
    }
}

static void test_PTOpenProviderEx(void)
{
    DWORD tid, ver, i;
    HPTPROVIDER hprov;
    HRESULT hr;
    HANDLE hthread;
    struct hprov_data data;

    hr = PTOpenProviderEx(default_name, 1, 1, &hprov, NULL);
    ok(hr == E_INVALIDARG, "got %#lx\n", hr);

    ver = 0xdeadbeef;
    hr = PTOpenProviderEx(default_name, 1, 1, &hprov, &ver);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(ver == 1, "got %#lx\n", ver);

    data.hprov = hprov;
    hthread = CreateThread(NULL, 0, CloseProvider_proc, &data, 0, &tid);
    WaitForSingleObject(hthread, INFINITE);
    CloseHandle(hthread);
    ok(data.hr == E_HANDLE || data.hr == E_INVALIDARG /* XP */ || broken(data.hr == S_OK) /* Win8 */, "got %#lx\n", data.hr);

    if (data.hr != S_OK)
    {
        hr = PTCloseProvider(hprov);
        ok(hr == S_OK, "got %#lx\n", hr);
    }

    for (i = 1; i < 20; i++)
    {
        hr = PTOpenProviderEx(default_name, 0, i, &hprov, &ver);
        ok(hr == E_INVALIDARG, "%lu: got %#lx\n", i, hr);

        ver = 0xdeadbeef;
        hr = PTOpenProviderEx(default_name, 1, i, &hprov, &ver);
        ok(hr == S_OK, "%lu: got %#lx\n", i, hr);
        ok(ver == 1, "%lu: got %#lx\n", i, ver);
        PTCloseProvider(hprov);

        ver = 0xdeadbeef;
        hr = PTOpenProviderEx(default_name, i, i, &hprov, &ver);
        ok(hr == S_OK, "%lu: got %#lx\n", i, hr);
        ok(ver == 1, "%lu: got %#lx\n", i, ver);
        PTCloseProvider(hprov);
    }
}

#ifdef __LIBERNT__
static IStream *create_stream(void)
{
    IStream *stream = NULL;
    HRESULT hr;

    hr = CreateStreamOnHGlobal(NULL, TRUE, &stream);
    ok(hr == S_OK, "got %#lx\n", hr);
    return stream;
}

static void rewind_stream(IStream *stream)
{
    static const LARGE_INTEGER zero;
    HRESULT hr;

    hr = IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
    ok(hr == S_OK, "got %#lx\n", hr);
}

static char *stream_text(IStream *stream)
{
    STATSTG stat;
    ULONG read = 0;
    char *text;
    HRESULT hr;

    hr = IStream_Stat(stream, &stat, STATFLAG_NONAME);
    ok(hr == S_OK, "got %#lx\n", hr);
    text = calloc(1, stat.cbSize.LowPart + 1);
    rewind_stream(stream);
    hr = IStream_Read(stream, text, stat.cbSize.LowPart, &read);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(read == stat.cbSize.LowPart, "got %lu of %lu bytes\n", read, stat.cbSize.LowPart);
    return text;
}

static char *get_imageable_size(HPTPROVIDER hprov, IStream *ticket)
{
    char *text, *start, *end = NULL;
    BSTR error = (BSTR)0xdeadbeef;
    IStream *caps;
    HRESULT hr;

    caps = create_stream();
    hr = PTGetPrintCapabilities(hprov, ticket, caps, &error);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(!error, "got error %p\n", error);
    text = stream_text(caps);
    IStream_Release(caps);

    ok(!!strstr(text, "<psf:PrintCapabilities"), "no PrintCapabilities element\n");
    start = strstr(text, "psk:PageImageableSize");
    if (start) end = strstr(start, "psk:ExtentHeight");
    if (end) end = strstr(end, "</psf:Value>");
    ok(!!end, "no complete PageImageableSize property\n");
    if (!end)
    {
        free(text);
        return NULL;
    }
    *end = 0;
    memmove(text, start, end - start + 1);
    return text;
}

static DEVMODEW *get_default_devmode(LONG *size)
{
    DEVMODEW *dm;
    HANDLE printer;
    LONG ret;
    BOOL opened;

    opened = OpenPrinterW(default_name, &printer, NULL);
    ok(opened, "OpenPrinterW failed: %lu\n", GetLastError());
    if (!opened) return NULL;

    *size = DocumentPropertiesW(NULL, printer, default_name, NULL, NULL, 0);
    ok(*size > 0, "got %ld\n", *size);
    if (*size <= 0)
    {
        ClosePrinter(printer);
        return NULL;
    }
    dm = calloc(1, *size);
    ret = DocumentPropertiesW(NULL, printer, default_name, dm, NULL, DM_OUT_BUFFER);
    ok(ret == IDOK, "got %ld\n", ret);
    ClosePrinter(printer);
    return dm;
}

static void test_PTGetPrintCapabilities(void)
{
    static const short orientations[] = { DMORIENT_PORTRAIT, DMORIENT_LANDSCAPE };
    IStream *ticket, *merged;
    char *text, *default_size, *size_text[ARRAY_SIZE(orientations)] = { NULL };
    HPTPROVIDER hprov;
    BSTR error;
    DEVMODEW *dm, *dm_out;
    LONG size;
    ULONG size_out;
    unsigned int i;
    short default_orientation;
    HRESULT hr;

    hr = PTOpenProvider(default_name, 1, &hprov);
    ok(hr == S_OK, "got %#lx\n", hr);
    if (hr != S_OK) return;

    hr = PTGetPrintCapabilities(hprov, NULL, NULL, NULL);
    ok(hr == E_INVALIDARG, "got %#lx\n", hr);

    default_size = get_imageable_size(hprov, NULL);

    dm = get_default_devmode(&size);
    if (!dm) goto done;
    default_orientation = (dm->dmFields & DM_ORIENTATION) ? dm->dmOrientation : DMORIENT_PORTRAIT;
    dm->dmFields |= DM_ORIENTATION;

    for (i = 0; i < ARRAY_SIZE(orientations); i++)
    {
        winetest_push_context("orientation %d", orientations[i]);

        dm->dmOrientation = orientations[i];
        ticket = create_stream();
        hr = PTConvertDevModeToPrintTicket(hprov, size, dm, kPTJobScope, ticket);
        ok(hr == S_OK, "got %#lx\n", hr);
        text = stream_text(ticket);
        ok(!!strstr(text, "<psf:PrintTicket"), "got %s\n", text);
        ok(!!strstr(text, orientations[i] == DMORIENT_PORTRAIT ? "psk:Portrait" : "psk:Landscape"),
           "got %s\n", text);
        free(text);

        rewind_stream(ticket);
        size_text[i] = get_imageable_size(hprov, ticket);
        if (orientations[i] == default_orientation && default_size && size_text[i])
            ok(!strcmp(size_text[i], default_size), "got %s, expected %s\n", size_text[i], default_size);

        rewind_stream(ticket);
        dm_out = NULL;
        size_out = 0;
        error = (BSTR)0xdeadbeef;
        hr = PTConvertPrintTicketToDevMode(hprov, ticket, kUserDefaultDevmode, kPTJobScope,
                                           &size_out, &dm_out, &error);
        ok(hr == S_OK, "got %#lx\n", hr);
        ok(!error, "got error %p\n", error);
        ok(!!dm_out, "no DEVMODE\n");
        if (dm_out)
        {
            ok(dm_out->dmOrientation == orientations[i], "got %d\n", dm_out->dmOrientation);
            PTReleaseMemory(dm_out);
        }

        rewind_stream(ticket);
        merged = create_stream();
        error = (BSTR)0xdeadbeef;
        hr = PTMergeAndValidatePrintTicket(hprov, ticket, NULL, kPTJobScope, merged, &error);
        ok(hr == S_PT_NO_CONFLICT, "got %#lx\n", hr);
        ok(!error, "got error %p\n", error);
        text = stream_text(merged);
        ok(!!strstr(text, orientations[i] == DMORIENT_PORTRAIT ? "psk:Portrait" : "psk:Landscape"),
           "got %s\n", text);
        free(text);
        IStream_Release(merged);
        IStream_Release(ticket);

        winetest_pop_context();
    }

    if (size_text[0] && size_text[1])
        ok(strcmp(size_text[0], size_text[1]), "both orientations got %s\n", size_text[0]);

    for (i = 0; i < ARRAY_SIZE(orientations); i++)
        free(size_text[i]);
    free(dm);
done:
    free(default_size);
    hr = PTCloseProvider(hprov);
    ok(hr == S_OK, "got %#lx\n", hr);
}

static void test_provider_apartment(void)
{
    APTTYPEQUALIFIER qualifier;
    HPTPROVIDER hprov, hprov2;
    IStream *caps;
    APTTYPE type;
    HRESULT hr;

    hr = CoGetApartmentType(&type, &qualifier);
    ok(hr == CO_E_NOTINITIALIZED, "got %#lx\n", hr);

    hr = PTOpenProvider(L"no such printer", 1, &hprov);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_PRINTER_NAME), "got %#lx\n", hr);
    hr = CoGetApartmentType(&type, &qualifier);
    ok(hr == CO_E_NOTINITIALIZED, "got %#lx\n", hr);

    hr = PTOpenProvider(default_name, 1, &hprov);
    ok(hr == S_OK, "got %#lx\n", hr);
    if (hr != S_OK) return;

    hr = CoGetApartmentType(&type, &qualifier);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(hr != S_OK || (type == APTTYPE_MTA && qualifier == APTTYPEQUALIFIER_NONE),
       "got type %d, qualifier %d\n", type, qualifier);
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == RPC_E_CHANGED_MODE, "got %#lx\n", hr);
    if (SUCCEEDED(hr)) CoUninitialize();

    hr = PTOpenProvider(default_name, 1, &hprov2);
    ok(hr == S_OK, "got %#lx\n", hr);
    if (hr == S_OK) PTCloseProvider(hprov2);
    hr = CoGetApartmentType(&type, &qualifier);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(hr != S_OK || (type == APTTYPE_MTA && qualifier == APTTYPEQUALIFIER_NONE),
       "got type %d, qualifier %d\n", type, qualifier);

    caps = create_stream();
    hr = PTGetPrintCapabilities(hprov, NULL, caps, NULL);
    ok(hr == S_OK, "got %#lx\n", hr);
    IStream_Release(caps);

    hr = PTCloseProvider(hprov);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = CoGetApartmentType(&type, &qualifier);
    ok(hr == CO_E_NOTINITIALIZED || (hr == S_OK && qualifier == APTTYPEQUALIFIER_IMPLICIT_MTA),
       "got %#lx, type %d, qualifier %d\n", hr, type, qualifier);

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = PTOpenProvider(default_name, 1, &hprov);
    ok(hr == S_OK, "got %#lx\n", hr);
    if (hr == S_OK)
    {
        caps = create_stream();
        hr = PTGetPrintCapabilities(hprov, NULL, caps, NULL);
        ok(hr == S_OK, "got %#lx\n", hr);
        IStream_Release(caps);
        hr = PTCloseProvider(hprov);
        ok(hr == S_OK, "got %#lx\n", hr);
    }

    hr = CoGetApartmentType(&type, &qualifier);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(hr != S_OK || type == APTTYPE_MAINSTA, "got type %d, qualifier %d\n", type, qualifier);

    CoUninitialize();
}
#endif

START_TEST(prntvpt)
{
    DWORD size;

#ifndef __LIBERNT__
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
#endif

    size = ARRAY_SIZE(default_name);
    if (!GetDefaultPrinterW(default_name, &size))
    {
        skip("no default printer set\n");
        return;
    }

    trace("default printer: %s\n", wine_dbgstr_w(default_name));

#ifdef __LIBERNT__
    test_provider_apartment();
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
#endif

    test_PTOpenProvider();
    test_PTOpenProviderEx();
#ifdef __LIBERNT__
    test_PTGetPrintCapabilities();
#endif

    CoUninitialize();
}
