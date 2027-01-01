/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for CreateRandomAccessStreamOnFile and the streams around random access streams
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <roapi.h>
#include <winstring.h>

/* The header of windows.storage.streams would fix the implementation's vtables: the tests use the documented order */
typedef struct _RANDOM_STREAM RANDOM_STREAM;

typedef struct _RANDOM_STREAM_VTABLE
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(RANDOM_STREAM *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(RANDOM_STREAM *);
    ULONG (STDMETHODCALLTYPE *Release)(RANDOM_STREAM *);
    HRESULT (STDMETHODCALLTYPE *GetIids)(RANDOM_STREAM *, ULONG *, IID **);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(RANDOM_STREAM *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(RANDOM_STREAM *, int *);
    HRESULT (STDMETHODCALLTYPE *get_Size)(RANDOM_STREAM *, UINT64 *);
    HRESULT (STDMETHODCALLTYPE *put_Size)(RANDOM_STREAM *, UINT64);
    HRESULT (STDMETHODCALLTYPE *GetInputStreamAt)(RANDOM_STREAM *, UINT64, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *GetOutputStreamAt)(RANDOM_STREAM *, UINT64, IUnknown **);
    HRESULT (STDMETHODCALLTYPE *get_Position)(RANDOM_STREAM *, UINT64 *);
    HRESULT (STDMETHODCALLTYPE *Seek)(RANDOM_STREAM *, UINT64);
    HRESULT (STDMETHODCALLTYPE *CloneStream)(RANDOM_STREAM *, RANDOM_STREAM **);
    HRESULT (STDMETHODCALLTYPE *get_CanRead)(RANDOM_STREAM *, BOOLEAN *);
    HRESULT (STDMETHODCALLTYPE *get_CanWrite)(RANDOM_STREAM *, BOOLEAN *);
} RANDOM_STREAM_VTABLE;

struct _RANDOM_STREAM
{
    const RANDOM_STREAM_VTABLE *Vtable;
};

DEFINE_GUID(IID_RandomAccessStream, 0x905a0fe1, 0xbc53, 0x11df, 0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda);
DEFINE_GUID(IID_WithContentType, 0xcc254827, 0x4b3d, 0x438f, 0x92, 0x32, 0x10, 0xc7, 0x6b, 0xc7, 0xe0, 0x38);
DEFINE_GUID(IID_InputStream, 0x905a0fe2, 0xbc53, 0x11df, 0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda);
DEFINE_GUID(IID_OutputStream, 0x905a0fe6, 0xbc53, 0x11df, 0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda);
DEFINE_GUID(IID_Closable, 0x30d5a829, 0x7fa4, 0x4026, 0x83, 0xbb, 0xd7, 0x5b, 0xae, 0x4e, 0xa9, 0x9e);
DEFINE_GUID(IID_Inspectable, 0xaf86e2e0, 0xb12d, 0x4c6a, 0x9c, 0x5a, 0xd7, 0xaa, 0x65, 0x10, 0x1e, 0x90);

#define HAS_RANDOM     0x01
#define HAS_CONTENT    0x02
#define HAS_INPUT      0x04
#define HAS_OUTPUT     0x08
#define HAS_CLOSABLE   0x10
#define HAS_INSPECT    0x20
#define HAS_STREAM     0x40
#define HAS_MARSHAL    0x80

static HRESULT (WINAPI *pCreateRandomAccessStreamOnFile)(PCWSTR, DWORD, REFIID, void **);
static HRESULT (WINAPI *pCreateStreamOverRandomAccessStream)(IUnknown *, REFIID, void **);
static HRESULT (WINAPI *pCreateRandomAccessStreamOverStream)(IStream *, DWORD, REFIID, void **);

static WCHAR FileName[MAX_PATH];

static void WriteTestFile(void)
{
    HANDLE File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written;

    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(WriteFile(File, "0123456789", 10, &Written, NULL) && Written == 10, "error %lu\n", GetLastError());
    CloseHandle(File);
}

static void CheckInterfaces(const char *Name, IUnknown *Object, ULONG Wanted)
{
    static const struct
    {
        const GUID *Id;
        ULONG Bit;
        const char *Name;
    } Interfaces[] =
    {
        { &IID_RandomAccessStream, HAS_RANDOM, "IRandomAccessStream" }, { &IID_WithContentType, HAS_CONTENT, "with content type" },
        { &IID_InputStream, HAS_INPUT, "IInputStream" }, { &IID_OutputStream, HAS_OUTPUT, "IOutputStream" },
        { &IID_Closable, HAS_CLOSABLE, "IClosable" }, { &IID_Inspectable, HAS_INSPECT, "IInspectable" },
        { &IID_IStream, HAS_STREAM, "IStream" }, { &IID_IMarshal, HAS_MARSHAL, "IMarshal" },
        { &IID_ISequentialStream, 0, "ISequentialStream" }, { &IID_IPersist, 0, "IPersist" }
    };
    UINT i;

    for (i = 0; i < _countof(Interfaces); i++)
    {
        const BOOL Has = (Wanted & Interfaces[i].Bit) != 0;
        IUnknown *Found = (IUnknown *)1;
        HRESULT Result = IUnknown_QueryInterface(Object, Interfaces[i].Id, (void **)&Found);

        ok(Result == (Has ? S_OK : E_NOINTERFACE), "%s: %s 0x%08lx\n", Name, Interfaces[i].Name, Result);
        if (Result == S_OK && Found)
            IUnknown_Release(Found);
        else
            ok(!Found, "%s: %s left %p\n", Name, Interfaces[i].Name, Found);
    }
}

#define CheckStream(Name, Stream, Size, Position, Writable, Class) \
    CheckStream_(__LINE__, Name, Stream, Size, Position, Writable, Class)
static void CheckStream_(int Line, const char *Name, RANDOM_STREAM *Stream, UINT64 Size, UINT64 Position, BOOLEAN Writable,
                         LPCWSTR Class)
{
    UINT64 GotSize = 77, GotPosition = 77;
    BOOLEAN CanRead = 7, CanWrite = 7;
    HSTRING Text = NULL;
    int Level = 7;

    ok_(__FILE__, Line)(Stream->Vtable->get_Size(Stream, &GotSize) == S_OK && GotSize == Size, "%s: size %I64u\n", Name, GotSize);
    ok_(__FILE__, Line)(Stream->Vtable->get_Position(Stream, &GotPosition) == S_OK && GotPosition == Position,
                        "%s: position %I64u\n", Name, GotPosition);
    ok_(__FILE__, Line)(Stream->Vtable->get_CanRead(Stream, &CanRead) == S_OK && CanRead == TRUE, "%s: readable %d\n", Name, CanRead);
    ok_(__FILE__, Line)(Stream->Vtable->get_CanWrite(Stream, &CanWrite) == S_OK && CanWrite == Writable, "%s: writable %d\n",
                        Name, CanWrite);
    ok_(__FILE__, Line)(Stream->Vtable->GetRuntimeClassName(Stream, &Text) == S_OK &&
                        !lstrcmpW(WindowsGetStringRawBuffer(Text, NULL), Class), "%s: class %S\n", Name,
                        WindowsGetStringRawBuffer(Text, NULL));
    WindowsDeleteString(Text);
    ok_(__FILE__, Line)(Stream->Vtable->GetTrustLevel(Stream, &Level) == S_OK && Level == 0, "%s: trust level %d\n", Name, Level);
}

static BOOL CanOpen(DWORD Access)
{
    HANDLE File = CreateFileW(FileName, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                              0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static void TestFileErrors(void)
{
    WCHAR Missing[MAX_PATH], Directory[MAX_PATH];
    void *Stream;

    GetTempPathW(_countof(Directory), Directory);
    _snwprintf(Missing, _countof(Missing), L"%sRandomAccessStreamsMissing.txt", Directory);
    DeleteFileW(Missing);

#define CHECK_REFUSED(Path, Access, Id, Expected) \
    Stream = (void *)1; \
    ok_hex(pCreateRandomAccessStreamOnFile(Path, Access, Id, &Stream), Expected); \
    ok(!Stream, "a refused call left %p\n", Stream);

    CHECK_REFUSED(Missing, 0, &IID_RandomAccessStream, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    CHECK_REFUSED(Missing, 1, &IID_RandomAccessStream, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    ok(GetFileAttributesW(Missing) == INVALID_FILE_ATTRIBUTES, "the file was created\n");
    CHECK_REFUSED(Directory, 0, &IID_RandomAccessStream, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
    CHECK_REFUSED(L"", 0, &IID_RandomAccessStream, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
    CHECK_REFUSED(FileName, 0, &IID_IStream, E_NOINTERFACE);
}

static void TestFileStreams(void)
{
    static const WCHAR Class[] = L"Windows.Storage.Streams.FileRandomAccessStream";
    static const DWORD Accesses[] = { 0, 1, 2, 3, GENERIC_READ, GENERIC_WRITE, GENERIC_READ | GENERIC_WRITE, 0xffffffff };
    UINT i;

    for (i = 0; i < _countof(Accesses); i++)
    {
        const BOOLEAN Writable = Accesses[i] != 0;
        RANDOM_STREAM *Stream = NULL, *Clone = NULL;
        IUnknown *Part;
        HRESULT Result;

        WriteTestFile();
        Result = pCreateRandomAccessStreamOnFile(FileName, Accesses[i], &IID_RandomAccessStream, (void **)&Stream);
        ok(Result == S_OK && Stream, "access 0x%lx: 0x%08lx\n", Accesses[i], Result);
        if (Result != S_OK || !Stream)
            continue;

        winetest_push_context("access 0x%lx", Accesses[i]);
        CheckStream("new", Stream, 10, 0, Writable, Class);
        ok(CanOpen(GENERIC_READ), "others cannot read\n");
        ok(CanOpen(GENERIC_WRITE) == !Writable, "others can write: %d\n", Writable);
        ok(CanOpen(DELETE), "others cannot delete\n");
        CheckInterfaces("file stream", (IUnknown *)Stream, HAS_RANDOM | HAS_CONTENT | HAS_INPUT | HAS_OUTPUT | HAS_CLOSABLE |
                        HAS_INSPECT | HAS_MARSHAL);

        ok_hex(Stream->Vtable->Seek(Stream, 400), S_OK);
        CheckStream("beyond the end", Stream, 10, 400, Writable, Class);
        ok_hex(Stream->Vtable->CloneStream(Stream, &Clone), S_OK);
        if (Clone)
        {
            CheckStream("clone", Clone, 10, 0, Writable, Class);
            ok_hex(Clone->Vtable->Seek(Clone, 3), S_OK);
            CheckStream("after the clone moved", Stream, 10, 400, Writable, Class);
            Clone->Vtable->Release(Clone);
        }
        ok_hex(Stream->Vtable->Seek(Stream, 0), S_OK);
        ok_hex(Stream->Vtable->put_Size(Stream, 8), S_OK);
        CheckStream("cut", Stream, Writable ? 8 : 10, 0, Writable, Class);
        ok_hex(Stream->Vtable->put_Size(Stream, 10), S_OK);

        Part = NULL;
        ok_hex(Stream->Vtable->GetInputStreamAt(Stream, 2, &Part), S_OK);
        if (Part)
        {
            CheckInterfaces("input part", Part, HAS_INPUT | HAS_CLOSABLE | HAS_INSPECT | HAS_MARSHAL);
            IUnknown_Release(Part);
        }
        Part = NULL;
        ok_hex(Stream->Vtable->GetOutputStreamAt(Stream, 2, &Part), Writable ? S_OK : E_ACCESSDENIED);
        if (Part)
            IUnknown_Release(Part);
        ok_int(Stream->Vtable->Release(Stream), 0);
        winetest_pop_context();
        ok(CanOpen(GENERIC_READ | GENERIC_WRITE | DELETE), "access 0x%lx: the file stays open\n", Accesses[i]);
    }
}

static void CheckRead(const char *Name, IStream *Stream, ULONG Count, const char *Wanted, HRESULT Expected)
{
    const ULONG Length = (ULONG)strlen(Wanted);
    char Data[64] = { 0 };
    ULONG Read = 77;
    HRESULT Result = IStream_Read(Stream, Data, Count, &Read);

    ok(Result == Expected, "%s: 0x%08lx\n", Name, Result);
    ok(Read == Length && !memcmp(Data, Wanted, Length), "%s: %lu bytes \"%s\"\n", Name, Read, Data);
}

static void TestStreamOverFile(void)
{
    RANDOM_STREAM *Source = NULL;
    IStream *Stream = NULL;
    LARGE_INTEGER Move;
    ULARGE_INTEGER Where;
    STATSTG Status;
    ULONG Written;

    WriteTestFile();
    ok_hex(pCreateRandomAccessStreamOnFile(FileName, 0, &IID_RandomAccessStream, (void **)&Source), S_OK);
    if (!Source)
        return;
    ok_hex(pCreateStreamOverRandomAccessStream((IUnknown *)Source, &IID_IStream, (void **)&Stream), S_OK);
    if (Stream)
    {
        CheckInterfaces("read-only file", (IUnknown *)Stream, HAS_STREAM | HAS_INSPECT | HAS_MARSHAL);
        ok_hex(IStream_Stat(Stream, &Status, STATFLAG_NONAME), S_OK);
        ok(Status.type == STGTY_STREAM && Status.cbSize.QuadPart == 10 && !Status.grfMode, "type %lu size %I64u mode 0x%lx\n",
           Status.type, Status.cbSize.QuadPart, Status.grfMode);
        CheckRead("first half", Stream, 5, "01234", S_OK);
        CheckRead("second half", Stream, 60, "56789", S_OK);
        CheckRead("end", Stream, 1, "", S_FALSE);
        Move.QuadPart = -3;
        ok_hex(IStream_Seek(Stream, Move, STREAM_SEEK_END, &Where), S_OK);
        ok(Where.QuadPart == 7, "position %I64u\n", Where.QuadPart);
        CheckRead("near the end", Stream, 2, "78", S_OK);
        ok_hex(IStream_Seek(Stream, Move, 3, NULL), STG_E_INVALIDPARAMETER);
        Move.QuadPart = 11;
        ok_hex(IStream_Seek(Stream, Move, STREAM_SEEK_SET, NULL), STG_E_INVALIDFUNCTION);
        Move.QuadPart = -11;
        ok_hex(IStream_Seek(Stream, Move, STREAM_SEEK_END, NULL), STG_E_INVALIDFUNCTION);
        ok_hex(IStream_Write(Stream, "ab", 2, &Written), STG_E_ACCESSDENIED);
        Where.QuadPart = 4;
        ok_hex(IStream_SetSize(Stream, Where), STG_E_ACCESSDENIED);
        ok_hex(IStream_Commit(Stream, 0), E_NOTIMPL);
        ok_hex(IStream_Revert(Stream), E_NOTIMPL);
        ok_hex(IStream_LockRegion(Stream, Where, Where, 1), E_NOTIMPL);
        ok_hex(IStream_UnlockRegion(Stream, Where, Where, 1), E_NOTIMPL);
        CheckStream("the source keeps its place", Source, 10, 0, FALSE, L"Windows.Storage.Streams.FileRandomAccessStream");
        IStream_Release(Stream);
    }
    Source->Vtable->Release(Source);
}

static void TestStreamOverMemory(void)
{
    IStream *Memory = NULL, *Stream = NULL;
    RANDOM_STREAM *Source = NULL;
    ULARGE_INTEGER Zero = { { 0 } };
    void *Other = (void *)1;

    ok_hex(CreateStreamOnHGlobal(NULL, TRUE, &Memory), S_OK);
    ok_hex(IStream_LockRegion(Memory, Zero, Zero, LOCK_WRITE), STG_E_INVALIDFUNCTION);
    ok_hex(IStream_UnlockRegion(Memory, Zero, Zero, LOCK_WRITE), STG_E_INVALIDFUNCTION);
    ok_hex(pCreateStreamOverRandomAccessStream((IUnknown *)Memory, &IID_IStream, &Other), E_NOINTERFACE);
    ok(!Other, "a refused call left %p\n", Other);

    ok_hex(IStream_Write(Memory, "abcdefghij", 10, NULL), S_OK);
    ok_hex(pCreateRandomAccessStreamOverStream(Memory, 0, &IID_RandomAccessStream, (void **)&Source), S_OK);
    if (Source)
    {
        CheckStream("over memory", Source, 10, 0, FALSE, L"Windows.Storage.Streams.RandomAccessStreamOverStream");
        ok_hex(pCreateStreamOverRandomAccessStream((IUnknown *)Source, &IID_IStream, (void **)&Stream), S_OK);
        ok(Stream == Memory, "%p is not the source %p\n", Stream, Memory);
        if (Stream)
        {
            CheckRead("from memory", Stream, 5, "abcde", S_OK);
            CheckRead("rest of the memory", Stream, 60, "fghij", S_OK);
            IStream_Release(Stream);
        }
        Source->Vtable->Release(Source);
    }
    IStream_Release(Memory);
}

/* Random reads and seeks have to agree with the bytes of the file */
static void TestRandomReads(void)
{
    RANDOM_STREAM *Source = NULL;
    IStream *Stream = NULL;
    static BYTE Contents[70000], Data[8192];
    ULONG Seed = 1, Position = 0, Bad = 0, i, j, Read;
    HANDLE File;

    for (i = 0; i < sizeof(Contents); i++)
        Contents[i] = (BYTE)(i * 7 + i / 251);
    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(WriteFile(File, Contents, sizeof(Contents), &Read, NULL) && Read == sizeof(Contents), "error %lu\n", GetLastError());
    CloseHandle(File);

    ok_hex(pCreateRandomAccessStreamOnFile(FileName, 0, &IID_RandomAccessStream, (void **)&Source), S_OK);
    if (!Source)
        return;
    ok_hex(pCreateStreamOverRandomAccessStream((IUnknown *)Source, &IID_IStream, (void **)&Stream), S_OK);
    for (i = 0; Stream && i < 2000 && Bad < 5; i++)
    {
        LARGE_INTEGER Move;
        ULONG Count, Wanted;

        Seed = Seed * 1103515245u + 12345u;
        if (!((Seed >> 16) % 3))
        {
            Seed = Seed * 1103515245u + 12345u;
            Position = (Seed >> 8) % (sizeof(Contents) + 1);
            Move.QuadPart = Position;
            if (IStream_Seek(Stream, Move, STREAM_SEEK_SET, NULL) != S_OK)
                Bad++;
        }
        Seed = Seed * 1103515245u + 12345u;
        Count = (Seed >> 16) % sizeof(Data);
        Wanted = Position >= sizeof(Contents) ? 0 : min(Count, sizeof(Contents) - Position);
        FillMemory(Data, sizeof(Data), 0xcc);
        Read = 77;
        IStream_Read(Stream, Data, Count, &Read);
        for (j = 0; j < Wanted && Data[j] == Contents[Position + j]; j++)
            ;
        if (Read != Wanted || j != Wanted)
        {
            Bad++;
            ok(FALSE, "read %lu: %lu of %lu bytes at %lu, wrong after %lu\n", i, Read, Wanted, Position, j);
        }
        Position += Read;
    }
    ok(!Bad, "%lu wrong reads\n", Bad);
    if (Stream)
        IStream_Release(Stream);
    Source->Vtable->Release(Source);
}

START_TEST(RandomAccessStreams)
{
    HMODULE Module = LoadLibraryW(L"shcore.dll");

    pCreateRandomAccessStreamOnFile = (void *)GetProcAddress(Module, "CreateRandomAccessStreamOnFile");
    pCreateStreamOverRandomAccessStream = (void *)GetProcAddress(Module, "CreateStreamOverRandomAccessStream");
    pCreateRandomAccessStreamOverStream = (void *)GetProcAddress(Module, "CreateRandomAccessStreamOverStream");
    ok(pCreateRandomAccessStreamOnFile && pCreateStreamOverRandomAccessStream && pCreateRandomAccessStreamOverStream,
       "an export is missing\n");
    if (!pCreateRandomAccessStreamOnFile || !pCreateStreamOverRandomAccessStream || !pCreateRandomAccessStreamOverStream)
        return;

    ok_hex(RoInitialize(RO_INIT_MULTITHREADED), S_OK);
    GetTempPathW(_countof(FileName) - 30, FileName);
    lstrcatW(FileName, L"RandomAccessStreams.txt");
    WriteTestFile();
    TestFileErrors();
    TestFileStreams();
    TestStreamOverFile();
    TestStreamOverMemory();
    TestRandomReads();
    DeleteFileW(FileName);
    RoUninitialize();
}
