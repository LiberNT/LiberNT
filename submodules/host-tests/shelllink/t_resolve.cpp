/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where a link looks for its target, what it does without one, and that the error modes stay as they are
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"
#include <pthread.h>
#include <semaphore.h>

static WCHAR Text[MAX_PATH];

/* One thread that looks for a target */
struct CALLER
{
    PCWSTR Path;
    DWORD Before, Inside, After;
    HRESULT Result;
    UINT Probes;
    BOOL Hold;
    sem_t Entered, Leave;
    pthread_t Thread;
};

static thread_local CALLER *Current;

static void Probe(PCWSTR Path)
{
    if (!Current)
        return;
    if (Current->Probes++)
    {
        HOST_CHECK(HostThreadMode == Current->Inside);
        return;
    }
    Current->Inside = HostThreadMode;
    if (Current->Hold)
    {
        sem_post(&Current->Entered);
        sem_wait(&Current->Leave);
    }
}

static void *Look(void *Context)
{
    CALLER *Caller = (CALLER *)Context;
    WCHAR Path[MAX_PATH];

    Current = Caller;
    HostThreadMode = Caller->Before;
    wcscpy(Path, Caller->Path);
    Caller->Result = CheckTarget(Path);
    Caller->After = HostThreadMode;
    Current = NULL;
    HostThreadMode = 0;
    return NULL;
}

static void Start(CALLER *Caller)
{
    Caller->Hold = TRUE;
    sem_init(&Caller->Entered, 0, 0);
    sem_init(&Caller->Leave, 0, 0);
    pthread_create(&Caller->Thread, NULL, Look, Caller);
    sem_wait(&Caller->Entered);
}

static void Finish(CALLER *Caller)
{
    sem_post(&Caller->Leave);
    pthread_join(Caller->Thread, NULL);
    sem_destroy(&Caller->Entered);
    sem_destroy(&Caller->Leave);
}

/* Two threads look at the same time and leave in either order */
static void TestOverlap(PCWSTR Path, HRESULT Expected, BOOL FirstLeavesFirst)
{
    CALLER First = { Path, 0 }, Second = { Path, SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX };

    HostProcessModeChanges = 0;
    Start(&First);
    Start(&Second);
    Finish(FirstLeavesFirst ? &First : &Second);
    Finish(FirstLeavesFirst ? &Second : &First);
    HOST_CHECK(!HostProcessModeChanges);
    HOST_CHECK(First.Inside == SEM_FAILCRITICALERRORS && First.After == First.Before);
    HOST_CHECK(Second.Inside == (Second.Before | SEM_FAILCRITICALERRORS) && Second.After == Second.Before);
    HOST_CHECK(First.Result == Expected && Second.Result == Expected);
}

static void TestCheck(DWORD Before)
{
    static const struct { PCWSTR Path; DWORD Error; HRESULT Expected; } Cases[] =
    {
        { L"program.exe", ERROR_FILE_NOT_FOUND, S_OK },
        { L"\\\\server", ERROR_FILE_NOT_FOUND, S_OK },
        { L"\\\\server\\share", ERROR_FILE_NOT_FOUND, S_OK },
        { L"C:\\a\\program.exe", ERROR_SUCCESS, S_OK },
        { L"C:\\a\\program.exe", ERROR_FILE_NOT_FOUND, S_FALSE },
        { L"C:\\a\\program", ERROR_FILE_NOT_FOUND, S_FALSE },
        { L"C:\\a\\program.exe", ERROR_PATH_NOT_FOUND, S_FALSE },
        { L"C:\\a\\program.exe", ERROR_ACCESS_DENIED, E_ACCESSDENIED },
        { L"\\\\server\\share\\program.exe", ERROR_ACCESS_DENIED, S_OK },
        { L"\\\\server\\share\\program.exe", ERROR_BAD_NETPATH, S_FALSE },
        { L"D:\\program.exe", ERROR_NOT_READY, S_OK },
    };

    HostProcessModeChanges = 0;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        CALLER Caller = { Cases[i].Path, Before };

        HostAdd(Cases[i].Path, FILE_ATTRIBUTE_ARCHIVE, Cases[i].Error);
        Look(&Caller);
        HostRemove(Cases[i].Path);
        HOST_CHECK(Caller.Result == Cases[i].Expected);
        HOST_CHECK(Caller.After == Before);
        HOST_CHECK(!Caller.Probes || Caller.Inside == (Before | SEM_FAILCRITICALERRORS));
    }
    HOST_CHECK(!HostProcessModeChanges);
}

static BOOL HasPath(HOST_LINK &Link, PCWSTR Expected)
{
    return SUCCEEDED(Link.Link->GetPath(Text, MAX_PATH, NULL, 0)) && !wcscmp(Text, Expected);
}

/* A link with a list, and a block or another place for the target */
static void LoadLink(HOST_LINK &Link, PCWSTR List, PCWSTR Variables, PCWSTR Location, PCWSTR Relative, DWORD Flags = 0)
{
    HostStream *Stream = new HostStream;

    HostPutHeader(Stream, SLDF_UNICODE | Flags | (List ? SLDF_HAS_ID_LIST : 0) | (Variables ? SLDF_HAS_EXP_SZ : 0) |
                          (Location ? SLDF_HAS_LINK_INFO : 0) | (Relative ? SLDF_HAS_RELPATH : 0));
    if (List)
        HostPutList(Stream, List);
    if (Location)
        HostPutLocation(Stream, Location);
    if (Relative)
        HostPutString(Stream, Relative);
    if (Variables)
        HostPutPathBlock(Stream, EXP_SZ_LINK_SIG, Variables);
    Stream->PutLong(0);
    HostPutFile(L"C:\\links\\link.lnk", Stream);
    Stream->Release();
    HOST_CHECK(Link.File->Load(L"C:\\links\\link.lnk", STGM_READWRITE) == S_OK);
}

static void TestOrder()
{
    /* Where the target is, and what the link says about it */
    static const struct { PCWSTR List, Variables, Location, Relative, Expected; HRESULT Result; } Cases[] =
    {
        { L"C:\\data\\a.txt", NULL, NULL, NULL, L"C:\\data\\a.txt", S_OK },
        { L"C:\\data\\a.txt", NULL, L"C:\\data\\b.txt", L"..\\data\\b.txt", L"C:\\data\\a.txt", S_OK },
        { L"C:\\none.txt", NULL, L"C:\\data\\b.txt", L"..\\data\\a.txt", L"C:\\data\\b.txt", S_OK },
        { L"C:\\none.txt", NULL, L"C:\\none.txt", L"..\\data\\a.txt", L"C:\\data\\a.txt", S_OK },
        { L"C:\\none.txt", NULL, NULL, L"..\\none.txt", L"C:\\none.txt", S_FALSE },
        { L"C:\\data\\a.txt", L"%Data%\\b.txt", NULL, NULL, L"C:\\data\\b.txt", S_OK },
        { L"C:\\data\\a.txt", L"%Data%\\none.txt", L"C:\\data\\b.txt", NULL, L"C:\\data\\b.txt", S_OK },
        { NULL, L"%Data%\\b.txt", NULL, NULL, L"C:\\data\\b.txt", S_OK },
        { NULL, NULL, L"C:\\data\\b.txt", NULL, L"C:\\data\\b.txt", S_OK },
        { NULL, NULL, NULL, L"..\\data\\b.txt", L"C:\\data\\b.txt", S_OK },
        { NULL, NULL, NULL, NULL, L"", S_OK },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_LINK Link;

        LoadLink(Link, Cases[i].List, Cases[i].Variables, Cases[i].Location, Cases[i].Relative);
        HostMessages = 0;
        HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == Cases[i].Result);
        HOST_CHECK(!HostMessages);
        if (!HasPath(Link, Cases[i].Expected))
        {
            HOST_CHECK(!"the path is the expected one");
            printf("case %u\n", i);
        }
    }
}

static void TestMissing()
{
    HOST_LINK Link;

    LoadLink(Link, L"C:\\data\\gone.txt", NULL, NULL, NULL);
    HostMessages = 0;
    HOST_CHECK(Link.Link->Resolve((HWND)7, 0) == S_FALSE);
    HOST_CHECK(HostMessages == 1 && !wcscmp(HostMessage, L"C:\\data\\gone.txt\n\nNot there."));
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_FALSE && HostMessages == 1);

    /* A file that is closed to the user is there */
    HostAdd(L"C:\\data\\closed.txt", FILE_ATTRIBUTE_ARCHIVE, ERROR_ACCESS_DENIED);
    LoadLink(Link, L"C:\\data\\closed.txt", NULL, NULL, NULL);
    HOST_CHECK(Link.Link->Resolve(NULL, 0) == E_ACCESSDENIED && HostMessages == 1);
    HostRemove(L"C:\\data\\closed.txt");
}

/* The block with a path that leads nowhere goes away, and the file has the new target */
static void TestUpdate()
{
    HOST_LINK Link, Again;
    DWORD Flags;

    LoadLink(Link, L"C:\\data\\a.txt", L"%Data%\\none.txt", L"C:\\data\\b.txt", NULL);
    HOST_CHECK(Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_OK && Link.File->IsDirty() == S_OK);
    HOST_CHECK(Link.Data->GetFlags(&Flags) == S_OK && !(Flags & SLDF_HAS_EXP_SZ));
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI | SLR_UPDATE) == S_OK && Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Again.File->Load(L"C:\\links\\link.lnk", STGM_READ) == S_OK && HasPath(Again, L"C:\\data\\b.txt"));
}

static void TestInstaller()
{
    HostStream *Stream = new HostStream;
    HOST_LINK Link;

    HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_DARWINID | SLDF_HAS_ID_LIST);
    HostPutList(Stream, L"C:\\data\\b.txt");
    HostPutPathBlock(Stream, EXP_DARWIN_ID_SIG, L"descriptor");
    Stream->PutLong(0);
    Stream->Position = 0;
    HOST_CHECK(Link.Stream->Load(Stream) == S_OK);
    Stream->Release();

    HostInstallerError = ERROR_INSTALL_FAILURE;
    HOST_CHECK(FAILED(Link.Link->Resolve(NULL, SLR_NO_UI)));
    HostInstallerError = 0;
    wcscpy(HostInstaller, L"\"C:\\data\\a.txt\"");
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_OK && HasPath(Link, L"C:\\data\\a.txt"));
}

static void TestTracker()
{
    EXP_TRACKER Block = {};
    DOMAIN_RELATIVE_OBJECTID Now, Then;
    CComPtr<ISLTracker> Tracker;
    MACHINE_ID Machine;
    HOST_LINK Link;

    HOST_CHECK(Link.Link->QueryInterface(IID_PPV_ARG(ISLTracker, &Tracker)) == S_OK);
    HOST_CHECK(Tracker->GetIDs(&Now, &Then, &Machine) == E_UNEXPECTED);
    Block.dbh.cbSize = sizeof(Block);
    Block.dbh.dwSignature = EXP_TRACKER_SIG;
    Block.nLength = sizeof(Block) - sizeof(Block.dbh);
    Block.guidDroidObject.Data1 = 1;
    Block.guidDroidBirthObject.Data1 = 2;
    strcpy(Block.szMachineID, "machine");
    Link.Data->AddDataBlock(&Block);
    HOST_CHECK(Tracker->GetIDs(&Now, &Then, &Machine) == S_OK);
    HOST_CHECK(Now.guidObject.Data1 == 1 && Then.guidObject.Data1 == 2 && !strcmp(Machine.szMachine, "machine"));
    HOST_CHECK(Tracker->CancelSearch() == S_OK);
}

int main()
{
    PCWSTR Program = L"C:\\a\\program.exe";

    HostReset();
    HostProbeHook = Probe;
    TestOverlap(Program, S_FALSE, TRUE);
    TestOverlap(Program, S_FALSE, FALSE);
    TestOverlap(L"C:\\a\\program", S_FALSE, TRUE);
    TestOverlap(L"C:\\a\\program", S_FALSE, FALSE);
    HostAdd(Program);
    TestOverlap(Program, S_OK, TRUE);
    TestOverlap(L"C:\\a\\program", S_OK, FALSE);
    HostRemove(Program);
    TestCheck(0);
    TestCheck(SEM_FAILCRITICALERRORS);
    TestCheck(SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

    HostReset();
    TestOrder();
    TestMissing();
    TestUpdate();
    TestInstaller();
    TestTracker();
    HOST_CHECK(!HostStreams && !HostObjects && !HostThreadMode);
    return HOST_CHECK_DONE();
}
