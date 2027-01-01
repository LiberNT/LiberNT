/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The strings of a link are longer than any path, and none of them leaves its buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

#define LONGEST 0xffff

static WCHAR Long[LONGEST + 1], Text[LONGEST + 1];

/* Loads a file that has the string as its relative path, its working directory or both */
static void LoadLongPaths(DWORD Parts, UINT Count)
{
    HostStream *Stream = new HostStream;
    HOST_LINK Link;

    HostPutHeader(Stream, SLDF_UNICODE | Parts);
    if (Parts & SLDF_HAS_RELPATH)
        HostPutString(Stream, Long, Count);
    if (Parts & SLDF_HAS_WORKINGDIR)
        HostPutString(Stream, Long, Count);
    Stream->PutLong(0);
    HostPutFile(L"C:\\links\\long.lnk", Stream);
    Stream->Release();

    HOST_CHECK(Link.File->Load(L"C:\\links\\long.lnk", STGM_READ) == S_OK);
    HOST_CHECK(Link.Link->GetPath(Text, _countof(Text), NULL, 0) == S_FALSE);
    HOST_CHECK(!Text[0]);
    HOST_CHECK(SUCCEEDED(Link.Link->SetRelativePath(L"C:\\links\\other.lnk", 0)));
    HOST_CHECK(SUCCEEDED(Link.LinkA->SetRelativePath("C:\\links\\other.lnk", 0)));
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_OK);
}

int main(int argc, char **argv)
{
    static const DWORD Parts[] = { SLDF_HAS_RELPATH, SLDF_HAS_WORKINGDIR, SLDF_HAS_RELPATH | SLDF_HAS_WORKINGDIR };
    static const UINT Counts[] = { MAX_PATH - 1, MAX_PATH, 2 * MAX_PATH, 2 * MAX_PATH + 1, 5000, LONGEST };

    HostReset();
    for (UINT i = 0; i < LONGEST; i++)
        Long[i] = i % 20 == 19 ? L'\\' : L'x';
    for (UINT i = argc > 1 ? atoi(argv[1]) : 0; i < _countof(Parts); i++)
    {
        for (UINT j = argc > 2 ? atoi(argv[2]) : 0; j < _countof(Counts); j++)
            LoadLongPaths(Parts[i], Counts[j]);
    }
    HOST_CHECK(!HostStreams);
    return HOST_CHECK_DONE();
}
