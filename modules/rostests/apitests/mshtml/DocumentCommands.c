/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CLSID_HTMLDocument CGID_MSHTML command status in browse mode
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <docobj.h>
#include <mshtml.h>
#include <mshtmhst.h>
#include <mshtmcid.h>

static const struct
{
    ULONG Id;
    DWORD Flags;
} BrowseCommands[] =
{
    { IDM_FONTNAME, OLECMDF_SUPPORTED },
    { IDM_FONTSIZE, OLECMDF_SUPPORTED },
    { IDM_SELECTALL, OLECMDF_SUPPORTED | OLECMDF_ENABLED },
    { IDM_BOLD, OLECMDF_SUPPORTED },
    { IDM_FORECOLOR, OLECMDF_SUPPORTED },
    { IDM_JUSTIFYCENTER, OLECMDF_SUPPORTED },
    { IDM_JUSTIFYLEFT, OLECMDF_SUPPORTED },
    { IDM_JUSTIFYRIGHT, OLECMDF_SUPPORTED },
    { IDM_ITALIC, OLECMDF_SUPPORTED },
    { IDM_UNDERLINE, OLECMDF_SUPPORTED },
    { IDM_HORIZONTALLINE, OLECMDF_SUPPORTED },
    { IDM_ORDERLIST, OLECMDF_SUPPORTED },
    { IDM_UNORDERLIST, OLECMDF_SUPPORTED },
    { IDM_INDENT, OLECMDF_SUPPORTED },
    { IDM_OUTDENT, OLECMDF_SUPPORTED },
    { IDM_DELETE, OLECMDF_SUPPORTED },
};

static VOID CheckBrowseCommands(IOleCommandTarget *Target, PCSTR When)
{
    OLECMD Commands[ARRAYSIZE(BrowseCommands)];
    OLECMD Command;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(BrowseCommands); i++)
    {
        Command.cmdID = BrowseCommands[i].Id;
        Command.cmdf = 0xdeadbeef;
        hr = IOleCommandTarget_QueryStatus(Target, &CGID_MSHTML, 1, &Command, NULL);
        ok(hr == S_OK, "%s: QueryStatus(%lu) returned %08lx\n", When, BrowseCommands[i].Id, hr);
        ok(Command.cmdID == BrowseCommands[i].Id, "%s: QueryStatus(%lu) changed the id to %lu\n", When,
           BrowseCommands[i].Id, Command.cmdID);
        ok(Command.cmdf == BrowseCommands[i].Flags, "%s: QueryStatus(%lu) gave %08lx, expected %08lx\n", When,
           BrowseCommands[i].Id, Command.cmdf, BrowseCommands[i].Flags);
        Commands[i].cmdID = BrowseCommands[i].Id;
        Commands[i].cmdf = 0xdeadbeef;
    }
    hr = IOleCommandTarget_QueryStatus(Target, &CGID_MSHTML, ARRAYSIZE(Commands), Commands, NULL);
    ok(hr == S_OK, "%s: QueryStatus of %u commands returned %08lx\n", When, (UINT)ARRAYSIZE(Commands), hr);
    for (i = 0; i < ARRAYSIZE(Commands); i++)
        ok(Commands[i].cmdf == BrowseCommands[i].Flags, "%s: batched QueryStatus(%lu) gave %08lx, expected %08lx\n",
           When, BrowseCommands[i].Id, Commands[i].cmdf, BrowseCommands[i].Flags);
}

START_TEST(DocumentCommands)
{
    IHTMLDocument2 *Document = NULL;
    IOleCommandTarget *Target = NULL;
    IPersistStreamInit *Persist = NULL;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned %08lx\n", hr);
    hr = CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document);
    ok(hr == S_OK, "CoCreateInstance(CLSID_HTMLDocument) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Uninit;
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IOleCommandTarget, (VOID **)&Target);
    ok(hr == S_OK, "QueryInterface(IOleCommandTarget) returned %08lx\n", hr);
    if (FAILED(hr))
        goto Release;

    CheckBrowseCommands(Target, "created");
    hr = IHTMLDocument2_QueryInterface(Document, &IID_IPersistStreamInit, (VOID **)&Persist);
    ok(hr == S_OK, "QueryInterface(IPersistStreamInit) returned %08lx\n", hr);
    if (Persist)
    {
        hr = IPersistStreamInit_InitNew(Persist);
        ok(hr == S_OK, "InitNew returned %08lx\n", hr);
        CheckBrowseCommands(Target, "after InitNew");
        IPersistStreamInit_Release(Persist);
    }
    IOleCommandTarget_Release(Target);
Release:
    IHTMLDocument2_Release(Document);
Uninit:
    CoUninitialize();
}
