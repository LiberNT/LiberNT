/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks the arguments and the lifetime of COM calls between apartments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <docobj.h>
#include <stdio.h>

static const GUID IidUnknown = {0x00000000, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID IidPersist = {0x0000010c, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID IidPersistFile = {0x0000010b, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID IidCommandTarget = {0xb722bccb, 0x4e68, 0x101b, {0xa2, 0xbc, 0x00, 0xaa, 0x00, 0x40, 0x47, 0x70}};
static const GUID TestClass = {0x5b1c3a77, 0x2f0d, 0x4e1b, {0x9a, 0x41, 0x6c, 0x0e, 0x7d, 0x52, 0x18, 0xc3}};

static LONG Checks, Failures;
static LONG References = 1, Calls;
static WCHAR SeenName[64];
static DWORD SeenMode, SeenThread;
static ULONG SeenCount, SeenId;
static BOOL SeenGroup;
static HANDLE Ready, Done;
static IStream *Stream;
static HRESULT ServerResult;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static IPersistFile FileObject;
static IOleCommandTarget CommandObject;

static HRESULT Query(REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IidUnknown) || IsEqualGUID(Iid, &IidPersist) || IsEqualGUID(Iid, &IidPersistFile))
        *Out = &FileObject;
    else if (IsEqualGUID(Iid, &IidCommandTarget))
        *Out = &CommandObject;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&References);
    return S_OK;
}

static void Called(void)
{
    InterlockedIncrement(&Calls);
    SeenThread = GetCurrentThreadId();
}

static HRESULT STDMETHODCALLTYPE FileQueryInterface(IPersistFile *This, REFIID Iid, void **Out) { return Query(Iid, Out); }
static ULONG STDMETHODCALLTYPE FileAddRef(IPersistFile *This) { return InterlockedIncrement(&References); }
static ULONG STDMETHODCALLTYPE FileRelease(IPersistFile *This) { return InterlockedDecrement(&References); }
static HRESULT STDMETHODCALLTYPE FileGetClassID(IPersistFile *This, CLSID *Class) { Called(); *Class = TestClass; return S_OK; }
static HRESULT STDMETHODCALLTYPE FileIsDirty(IPersistFile *This) { Called(); return S_FALSE; }

static HRESULT STDMETHODCALLTYPE FileLoad(IPersistFile *This, LPCOLESTR Name, DWORD Mode)
{
    Called();
    lstrcpynW(SeenName, Name, ARRAYSIZE(SeenName));
    SeenMode = Mode;
    return 0x20001;
}

static HRESULT STDMETHODCALLTYPE FileSave(IPersistFile *This, LPCOLESTR Name, BOOL Remember)
{
    Called();
    lstrcpynW(SeenName, Name ? Name : L"(null)", ARRAYSIZE(SeenName));
    SeenMode = Remember;
    return E_ABORT;
}

static HRESULT STDMETHODCALLTYPE FileSaveCompleted(IPersistFile *This, LPCOLESTR Name) { Called(); return S_OK; }

static HRESULT STDMETHODCALLTYPE FileGetCurFile(IPersistFile *This, LPOLESTR *Name)
{
    Called();
    *Name = CoTaskMemAlloc(sizeof(L"current.txt"));
    if (!*Name)
        return E_OUTOFMEMORY;
    memcpy(*Name, L"current.txt", sizeof(L"current.txt"));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE CommandQueryInterface(IOleCommandTarget *This, REFIID Iid, void **Out) { return Query(Iid, Out); }
static ULONG STDMETHODCALLTYPE CommandAddRef(IOleCommandTarget *This) { return InterlockedIncrement(&References); }
static ULONG STDMETHODCALLTYPE CommandRelease(IOleCommandTarget *This) { return InterlockedDecrement(&References); }

static HRESULT STDMETHODCALLTYPE CommandQueryStatus(IOleCommandTarget *This, const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text)
{
    Called();
    SeenGroup = Group && IsEqualGUID(Group, &TestClass);
    SeenCount = Count;
    if (Count == 2)
    {
        SeenId = Commands[1].cmdID;
        Commands[0].cmdf = OLECMDF_SUPPORTED;
        Commands[1].cmdf = OLECMDF_LATCHED;
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE CommandExec(IOleCommandTarget *This, const GUID *Group, DWORD Id, DWORD Option, VARIANT *In, VARIANT *Out)
{
    Called();
    SeenGroup = Group && IsEqualGUID(Group, &TestClass);
    SeenId = Id;
    SeenCount = Option;
    return !In && !Out ? S_OK : E_INVALIDARG;
}

static const IPersistFileVtbl FileVtbl =
{
    FileQueryInterface, FileAddRef, FileRelease, FileGetClassID, FileIsDirty, FileLoad, FileSave, FileSaveCompleted, FileGetCurFile
};

static const IOleCommandTargetVtbl CommandVtbl =
{
    CommandQueryInterface, CommandAddRef, CommandRelease, CommandQueryStatus, CommandExec
};

static IPersistFile FileObject = {(IPersistFileVtbl *)&FileVtbl};
static IOleCommandTarget CommandObject = {(IOleCommandTargetVtbl *)&CommandVtbl};

static DWORD WINAPI Server(void *Context)
{
    ServerResult = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(ServerResult))
        ServerResult = CoMarshalInterThreadInterfaceInStream(&IidPersistFile, (IUnknown *)&FileObject, &Stream);
    SetEvent(Ready);
    WaitForSingleObject(Done, INFINITE);
    CoUninitialize();
    return 0;
}

static void TestRound(IPersistFile *File)
{
    IOleCommandTarget *Commands = NULL;
    OLECMD List[2] = {{11, 0}, {22, 0}};
    LPOLESTR Name = NULL;
    CLSID Class = {0};
    HRESULT Result;
    LONG Before = Calls;

    Result = IPersistFile_GetClassID(File, &Class);
    ok(Result == S_OK, "GetClassID 0x%lx\n", Result);
    ok(IsEqualGUID(&Class, &TestClass), "wrong class\n");

    Result = IPersistFile_IsDirty(File);
    ok(Result == S_FALSE, "IsDirty 0x%lx\n", Result);

    SeenMode = 0;
    SeenName[0] = 0;
    Result = IPersistFile_Load(File, L"first name.txt", 0x12345678);
    ok(Result == 0x20001, "Load 0x%lx\n", Result);
    ok(!lstrcmpW(SeenName, L"first name.txt") && SeenMode == 0x12345678, "Load got %ls 0x%lx\n", SeenName, SeenMode);

    SeenMode = 0;
    Result = IPersistFile_Save(File, NULL, TRUE);
    ok(Result == E_ABORT, "Save 0x%lx\n", Result);
    ok(!lstrcmpW(SeenName, L"(null)") && SeenMode == TRUE, "Save got %ls 0x%lx\n", SeenName, SeenMode);

    Result = IPersistFile_GetCurFile(File, &Name);
    ok(Result == S_OK && Name && !lstrcmpW(Name, L"current.txt"), "GetCurFile 0x%lx\n", Result);
    if (Result == S_OK)
        CoTaskMemFree(Name);
    ok(Calls == Before + 5, "%ld calls\n", Calls - Before);
    ok(SeenThread != GetCurrentThreadId(), "not called through a proxy\n");

    Result = IPersistFile_QueryInterface(File, &IidCommandTarget, (void **)&Commands);
    ok(Result == S_OK && Commands, "QueryInterface 0x%lx\n", Result);
    if (Result != S_OK || !Commands)
        return;

    SeenGroup = FALSE;
    Result = IOleCommandTarget_QueryStatus(Commands, &TestClass, 2, List, NULL);
    ok(Result == S_OK, "QueryStatus 0x%lx\n", Result);
    ok(SeenGroup && SeenCount == 2 && SeenId == 22, "QueryStatus got group %d count %lu id %lu\n", SeenGroup, SeenCount, SeenId);
    ok(List[0].cmdf == OLECMDF_SUPPORTED && List[1].cmdf == OLECMDF_LATCHED, "flags 0x%lx 0x%lx\n", List[0].cmdf, List[1].cmdf);

    SeenGroup = FALSE;
    Result = IOleCommandTarget_Exec(Commands, &TestClass, 77, 5, NULL, NULL);
    ok(Result == S_OK, "Exec 0x%lx\n", Result);
    ok(SeenGroup && SeenId == 77 && SeenCount == 5, "Exec got group %d id %lu option %lu\n", SeenGroup, SeenId, SeenCount);
    IOleCommandTarget_Release(Commands);
}

int main(void)
{
    IPersistFile *File = NULL;
    HANDLE Thread;
    HRESULT Result;
    int i;

    Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(Result == S_OK, "CoInitializeEx 0x%lx\n", Result);
    Thread = CreateThread(NULL, 0, Server, NULL, 0, NULL);
    WaitForSingleObject(Ready, INFINITE);
    ok(ServerResult == S_OK, "marshal 0x%lx\n", ServerResult);

    if (ServerResult == S_OK)
    {
        Result = CoGetInterfaceAndReleaseStream(Stream, &IidPersistFile, (void **)&File);
        ok(Result == S_OK, "unmarshal 0x%lx\n", Result);
        if (Result == S_OK)
        {
            ok(File != &FileObject, "no proxy\n");
            ok(References > 1, "the proxy holds no reference\n");
            for (i = 0; i < 4; i++)
                TestRound(File);
            Result = IPersistFile_Release(File);
            ok(Result == 0, "%ld references on the proxy\n", Result);
            ok(References == 1, "the object still has %ld references\n", References);
        }
    }

    SetEvent(Done);
    WaitForSingleObject(Thread, INFINITE);
    CoUninitialize();
    ok(References == 1, "the object ends with %ld references\n", References);
    printf("com_proxy_parity: %ld tests executed, %ld failures\n", Checks, Failures);
    return Failures != 0;
}
