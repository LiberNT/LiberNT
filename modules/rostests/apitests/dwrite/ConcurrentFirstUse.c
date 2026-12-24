/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests fonts and font faces that two threads use for the first time at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>
#include <math.h>

#define MAX_FRAGMENTS 4096
#define MAX_STOPS 64

typedef struct _TRACKED_LOADER
{
    IDWriteFontFileLoader Loader;
    IDWriteFontFileStream Stream;
    const BYTE *Data;
    UINT32 Size;
    LONG Streams;
    LONG NextFragment;
    LONG Unknown;
    LONG Fragments[MAX_FRAGMENTS];
    DWORD StopThread;
    LONG StopAfter;
    HANDLE Stopped;
    HANDLE Continue;
} TRACKED_LOADER;

typedef struct _FIRST_USE
{
    IDWriteFontFace1 *Face;
    IDWriteFont1 *Font;
} FIRST_USE;

typedef ULONG (*FIRST_USE_ROUTINE)(const FIRST_USE *Use);

typedef struct _FIRST_USE_THREAD
{
    TRACKED_LOADER *Loader;
    FIRST_USE_ROUTINE Routine;
    const FIRST_USE *Use;
    LONG StopAfter;
    ULONG Result;
} FIRST_USE_THREAD;

static void
StopHere(TRACKED_LOADER *Loader)
{
    if (Loader->StopThread != GetCurrentThreadId() || Loader->StopAfter-- != 0)
        return;
    SetEvent(Loader->Stopped);
    WaitForSingleObject(Loader->Continue, INFINITE);
}

static TRACKED_LOADER *
LoaderFromStream(IDWriteFontFileStream *Stream)
{
    return CONTAINING_RECORD(Stream, TRACKED_LOADER, Stream);
}

static HRESULT WINAPI
Stream_QueryInterface(IDWriteFontFileStream *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IDWriteFontFileStream) || IsEqualIID(Iid, &IID_IUnknown))
    {
        InterlockedIncrement(&LoaderFromStream(This)->Streams);
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Stream_AddRef(IDWriteFontFileStream *This)
{
    return InterlockedIncrement(&LoaderFromStream(This)->Streams);
}

static ULONG WINAPI
Stream_Release(IDWriteFontFileStream *This)
{
    return InterlockedDecrement(&LoaderFromStream(This)->Streams);
}

static HRESULT WINAPI
Stream_ReadFileFragment(IDWriteFontFileStream *This, const void **Start, UINT64 Offset, UINT64 Size, void **Context)
{
    TRACKED_LOADER *Loader = LoaderFromStream(This);
    LONG Fragment;

    *Start = NULL;
    *Context = NULL;
    if (Offset > Loader->Size || Size > Loader->Size - Offset)
        return E_FAIL;

    StopHere(Loader);
    Fragment = InterlockedIncrement(&Loader->NextFragment);
    if (Fragment >= MAX_FRAGMENTS)
        return E_OUTOFMEMORY;
    InterlockedIncrement(&Loader->Fragments[Fragment]);
    *Start = Loader->Data + Offset;
    *Context = LongToPtr(Fragment);
    return S_OK;
}

static void WINAPI
Stream_ReleaseFileFragment(IDWriteFontFileStream *This, void *Context)
{
    TRACKED_LOADER *Loader = LoaderFromStream(This);
    LONG Fragment = PtrToLong(Context);

    if (Fragment <= 0)
        return;
    if (Fragment >= MAX_FRAGMENTS || InterlockedDecrement(&Loader->Fragments[Fragment]) < 0)
        InterlockedIncrement(&Loader->Unknown);
}

static HRESULT WINAPI
Stream_GetFileSize(IDWriteFontFileStream *This, UINT64 *Size)
{
    *Size = LoaderFromStream(This)->Size;
    return S_OK;
}

static HRESULT WINAPI
Stream_GetLastWriteTime(IDWriteFontFileStream *This, UINT64 *Time)
{
    *Time = 0;
    return E_NOTIMPL;
}

static const IDWriteFontFileStreamVtbl StreamVtbl =
{
    Stream_QueryInterface,
    Stream_AddRef,
    Stream_Release,
    Stream_ReadFileFragment,
    Stream_ReleaseFileFragment,
    Stream_GetFileSize,
    Stream_GetLastWriteTime,
};

static HRESULT WINAPI
Loader_QueryInterface(IDWriteFontFileLoader *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IDWriteFontFileLoader) || IsEqualIID(Iid, &IID_IUnknown))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Loader_AddRef(IDWriteFontFileLoader *This)
{
    return 2;
}

static ULONG WINAPI
Loader_Release(IDWriteFontFileLoader *This)
{
    return 1;
}

static HRESULT WINAPI
Loader_CreateStreamFromKey(IDWriteFontFileLoader *This, const void *Key, UINT32 KeySize,
                           IDWriteFontFileStream **Stream)
{
    TRACKED_LOADER *Loader = CONTAINING_RECORD(This, TRACKED_LOADER, Loader);

    StopHere(Loader);
    InterlockedIncrement(&Loader->Streams);
    *Stream = &Loader->Stream;
    return S_OK;
}

static const IDWriteFontFileLoaderVtbl LoaderVtbl =
{
    Loader_QueryInterface,
    Loader_AddRef,
    Loader_Release,
    Loader_CreateStreamFromKey,
};

static ULONG
Hash(ULONG Value, const void *Data, SIZE_T Size)
{
    const BYTE *Bytes = Data;

    while (Size--)
        Value = (Value ^ *Bytes++) * 16777619;
    return Value;
}

static ULONG
HashStrings(IDWriteLocalizedStrings *Strings)
{
    ULONG Value = 2166136261u;
    UINT32 Index, Count = IDWriteLocalizedStrings_GetCount(Strings);
    WCHAR Text[256];

    for (Index = 0; Index < Count; ++Index)
    {
        memset(Text, 0, sizeof(Text));
        if (SUCCEEDED(IDWriteLocalizedStrings_GetString(Strings, Index, Text, ARRAYSIZE(Text))))
            Value = Hash(Value, Text, wcslen(Text) * sizeof(WCHAR));
    }
    return Value;
}

static ULONG
FaceGlyphs(const FIRST_USE *Use)
{
    static const UINT32 Points[] = { 'A', 'V', 'g', 0xe9, 0xffff };
    UINT16 Glyphs[ARRAYSIZE(Points)] = { 0 };

    if (FAILED(IDWriteFontFace1_GetGlyphIndices(Use->Face, Points, ARRAYSIZE(Points), Glyphs)))
        return 0;
    return Hash(2166136261u, Glyphs, sizeof(Glyphs));
}

static ULONG
FaceRanges(const FIRST_USE *Use)
{
    UINT32 Count = 0;

    IDWriteFontFace1_GetUnicodeRanges(Use->Face, 0, NULL, &Count);
    return Count;
}

static ULONG
FaceHasKerning(const FIRST_USE *Use)
{
    return !!IDWriteFontFace1_HasKerningPairs(Use->Face) + 1;
}

static ULONG
FaceKerning(const FIRST_USE *Use)
{
    static const UINT16 Glyphs[] = { 36, 57, 36, 55, 82, 36, 60 };
    INT32 Values[ARRAYSIZE(Glyphs)] = { 0 };

    if (FAILED(IDWriteFontFace1_GetKerningPairAdjustments(Use->Face, ARRAYSIZE(Glyphs), Glyphs, Values)))
        return 0;
    return Hash(2166136261u, Values, sizeof(Values));
}

static ULONG
FaceVertical(const FIRST_USE *Use)
{
    return !!IDWriteFontFace1_HasVerticalGlyphVariants(Use->Face) + 1;
}

static ULONG
FaceGdiMetrics(const FIRST_USE *Use)
{
    DWRITE_FONT_METRICS1 Metrics = { 0 };

    if (FAILED(IDWriteFontFace1_GetGdiCompatibleMetrics(Use->Face, 13.0f, 1.0f, NULL, &Metrics)))
        return 0;
    return Hash(2166136261u, &Metrics, sizeof(Metrics));
}

static ULONG
FaceRenderingMode(const FIRST_USE *Use)
{
    DWRITE_RENDERING_MODE Mode = DWRITE_RENDERING_MODE_DEFAULT;

    if (FAILED(IDWriteFontFace1_GetRecommendedRenderingMode(Use->Face, 13.0f, 96.0f, 96.0f, NULL, FALSE,
                                                            DWRITE_OUTLINE_THRESHOLD_ANTIALIASED,
                                                            DWRITE_MEASURING_MODE_GDI_CLASSIC, &Mode)))
        return 0;
    return Mode + 1;
}

static ULONG
FontCharacters(const FIRST_USE *Use)
{
    BOOL First = FALSE, Second = FALSE;

    IDWriteFont1_HasCharacter(Use->Font, 'A', &First);
    IDWriteFont1_HasCharacter(Use->Font, 0xffff, &Second);
    return 1 + !!First + 2 * !!Second;
}

static ULONG
FontRanges(const FIRST_USE *Use)
{
    UINT32 Count = 0;

    IDWriteFont1_GetUnicodeRanges(Use->Font, 0, NULL, &Count);
    return Count;
}

static ULONG
FontStrings(const FIRST_USE *Use)
{
    IDWriteLocalizedStrings *Strings = NULL;
    BOOL Exists = FALSE;
    ULONG Value;

    if (FAILED(IDWriteFont1_GetInformationalStrings(Use->Font, DWRITE_INFORMATIONAL_STRING_VERSION_STRINGS,
                                                    &Strings, &Exists)) || !Exists)
        return 0;
    Value = HashStrings(Strings);
    IDWriteLocalizedStrings_Release(Strings);
    return Value;
}

static DWORD WINAPI
FirstUseThread(void *Parameter)
{
    FIRST_USE_THREAD *Thread = Parameter;

    Thread->Loader->StopAfter = Thread->StopAfter;
    Thread->Loader->StopThread = GetCurrentThreadId();
    Thread->Result = Thread->Routine(Thread->Use);
    Thread->Loader->StopThread = 0;
    return 0;
}

static BOOL
OpenFont(IDWriteFactory3 *Factory, TRACKED_LOADER *Loader, FIRST_USE *Use)
{
    static LONG NextKey;
    LONG Key = InterlockedIncrement(&NextKey);
    IDWriteFontFaceReference *Reference = NULL;
    IDWriteFontCollection1 *Collection = NULL;
    IDWriteFontSetBuilder *Builder = NULL;
    IDWriteFontFamily1 *Family = NULL;
    IDWriteFontFace *Face = NULL;
    IDWriteFontFile *File = NULL;
    IDWriteFontSet *Set = NULL;
    IDWriteFont *Font = NULL;
    HRESULT hr;

    memset(Use, 0, sizeof(*Use));
    hr = IDWriteFactory3_CreateCustomFontFileReference(Factory, &Key, sizeof(Key), &Loader->Loader, &File);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory3_CreateFontFace(Factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &File, 0,
                                            DWRITE_FONT_SIMULATIONS_NONE, &Face);
    if (SUCCEEDED(hr))
        hr = IDWriteFontFace_QueryInterface(Face, &IID_IDWriteFontFace1, (void **)&Use->Face);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory3_CreateFontFaceReference_(Factory, File, 0, DWRITE_FONT_SIMULATIONS_NONE, &Reference);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory3_CreateFontSetBuilder(Factory, &Builder);
    if (SUCCEEDED(hr))
        hr = IDWriteFontSetBuilder_AddFontFaceReference(Builder, Reference);
    if (SUCCEEDED(hr))
        hr = IDWriteFontSetBuilder_CreateFontSet(Builder, &Set);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory3_CreateFontCollectionFromFontSet(Factory, Set, &Collection);
    if (SUCCEEDED(hr))
        hr = IDWriteFontCollection1_GetFontFamily(Collection, 0, &Family);
    if (SUCCEEDED(hr))
        hr = IDWriteFontFamily_GetFont((IDWriteFontFamily *)Family, 0, &Font);
    if (SUCCEEDED(hr))
        hr = IDWriteFont_QueryInterface(Font, &IID_IDWriteFont1, (void **)&Use->Font);
    ok(hr == S_OK, "Opening the font failed, hr %#lx\n", hr);

    if (Font) IDWriteFont_Release(Font);
    if (Family) IDWriteFontFamily1_Release(Family);
    if (Collection) IDWriteFontCollection1_Release(Collection);
    if (Set) IDWriteFontSet_Release(Set);
    if (Builder) IDWriteFontSetBuilder_Release(Builder);
    if (Reference) IDWriteFontFaceReference_Release(Reference);
    if (Face) IDWriteFontFace_Release(Face);
    if (File) IDWriteFontFile_Release(File);
    return hr == S_OK;
}

static void
CloseFont(FIRST_USE *Use)
{
    if (Use->Font) IDWriteFont1_Release(Use->Font);
    if (Use->Face) IDWriteFontFace1_Release(Use->Face);
}

static void
InitializeLoader(TRACKED_LOADER *Loader, const BYTE *Data, UINT32 Size)
{
    memset(Loader, 0, sizeof(*Loader));
    Loader->Loader.lpVtbl = (IDWriteFontFileLoaderVtbl *)&LoaderVtbl;
    Loader->Stream.lpVtbl = (IDWriteFontFileStreamVtbl *)&StreamVtbl;
    Loader->Data = Data;
    Loader->Size = Size;
    Loader->Stopped = CreateEventW(NULL, FALSE, FALSE, NULL);
    Loader->Continue = CreateEventW(NULL, FALSE, FALSE, NULL);
}

static void
TestRoutine(const char *Name, FIRST_USE_ROUTINE Routine, const BYTE *Data, UINT32 Size)
{
    static TRACKED_LOADER Loader;
    IDWriteFactory3 *Factory;
    FIRST_USE_THREAD Thread;
    ULONG Expected = 0, Second, Again;
    LONG Stop, Fragment, Held;
    HANDLE Handles[2];
    FIRST_USE Use;
    BOOL Reached;
    HRESULT hr;

    for (Stop = -1; Stop < MAX_STOPS; ++Stop)
    {
        InitializeLoader(&Loader, Data, Size);
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory3, (IUnknown **)&Factory);
        ok(hr == S_OK, "%s: DWriteCreateFactory failed, hr %#lx\n", Name, hr);
        if (FAILED(hr))
            return;
        hr = IDWriteFactory3_RegisterFontFileLoader(Factory, &Loader.Loader);
        ok(hr == S_OK, "%s: RegisterFontFileLoader failed, hr %#lx\n", Name, hr);

        Reached = FALSE;
        if (OpenFont(Factory, &Loader, &Use))
        {
            if (Stop < 0)
            {
                Expected = Routine(&Use);
                Again = Routine(&Use);
                ok(Again == Expected, "%s: got %#lx, then %#lx\n", Name, Expected, Again);
                Reached = TRUE;
            }
            else
            {
                Thread.Loader = &Loader;
                Thread.Routine = Routine;
                Thread.Use = &Use;
                Thread.StopAfter = Stop;
                Thread.Result = 0;
                Handles[0] = Loader.Stopped;
                Handles[1] = CreateThread(NULL, 0, FirstUseThread, &Thread, 0, NULL);
                Reached = WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0;
                Second = Routine(&Use);
                SetEvent(Loader.Continue);
                WaitForSingleObject(Handles[1], INFINITE);
                CloseHandle(Handles[1]);
                Again = Routine(&Use);
                ok(Second == Expected, "%s, read %ld: the second thread got %#lx, expected %#lx\n",
                   Name, Stop, Second, Expected);
                ok(Thread.Result == Expected, "%s, read %ld: the first thread got %#lx, expected %#lx\n",
                   Name, Stop, Thread.Result, Expected);
                ok(Again == Expected, "%s, read %ld: a later call got %#lx, expected %#lx\n",
                   Name, Stop, Again, Expected);
            }
        }
        CloseFont(&Use);
        hr = IDWriteFactory3_UnregisterFontFileLoader(Factory, &Loader.Loader);
        ok(hr == S_OK, "%s: UnregisterFontFileLoader failed, hr %#lx\n", Name, hr);
        IDWriteFactory3_Release(Factory);

        for (Fragment = 0, Held = 0; Fragment < MAX_FRAGMENTS; ++Fragment)
            Held += Loader.Fragments[Fragment] > 0;
        ok(Loader.NextFragment < MAX_FRAGMENTS, "%s, read %ld: %ld fragments\n", Name, Stop, Loader.NextFragment);
        ok(Loader.Streams == 0, "%s, read %ld: %ld stream references are left\n", Name, Stop, Loader.Streams);
        ok(Held == 0, "%s, read %ld: %ld fragments are left\n", Name, Stop, Held);
        ok(Loader.Unknown == 0, "%s, read %ld: %ld fragments were released twice\n", Name, Stop, Loader.Unknown);
        CloseHandle(Loader.Stopped);
        CloseHandle(Loader.Continue);
        if (!Reached)
            break;
    }
    trace("%s: %ld reads\n", Name, Stop);
}

static BYTE *
ReadFontFile(const WCHAR *Name, UINT32 *Size)
{
    WCHAR Path[MAX_PATH];
    DWORD Read = 0;
    HANDLE File;
    BYTE *Data;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    wcscat(Path, L"\\Fonts\\");
    wcscat(Path, Name);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    *Size = GetFileSize(File, NULL);
    Data = HeapAlloc(GetProcessHeap(), 0, *Size);
    if (Data && (!ReadFile(File, Data, *Size, &Read, NULL) || Read != *Size))
    {
        HeapFree(GetProcessHeap(), 0, Data);
        Data = NULL;
    }
    CloseHandle(File);
    return Data;
}

static BOOL
HasTable(const BYTE *Data, UINT32 Size, const char *Tag)
{
    UINT32 Index, Count = Size >= 12 ? Data[4] << 8 | Data[5] : 0;

    for (Index = 0; Index < Count && 12 + 16 * (Index + 1) <= Size; ++Index)
    {
        if (!memcmp(Data + 12 + 16 * Index, Tag, 4))
            return TRUE;
    }
    return FALSE;
}

START_TEST(ConcurrentFirstUse)
{
    static const WCHAR *const Names[] = { L"tahoma.ttf", L"arial.ttf", L"times.ttf", L"verdana.ttf" };
    static const struct
    {
        const char *Name;
        FIRST_USE_ROUTINE Routine;
    }
    Routines[] =
    {
        { "Face glyphs", FaceGlyphs },
        { "Face ranges", FaceRanges },
        { "Face has kerning", FaceHasKerning },
        { "Face kerning", FaceKerning },
        { "Face vertical variants", FaceVertical },
        { "Face GDI metrics", FaceGdiMetrics },
        { "Face rendering mode", FaceRenderingMode },
        { "Font characters", FontCharacters },
        { "Font ranges", FontRanges },
        { "Font strings", FontStrings },
    };
    UINT Name, Index, Tested = 0;
    UINT32 Size = 0;
    BYTE *Data;

    for (Name = 0; Name < ARRAYSIZE(Names); ++Name)
    {
        if (!(Data = ReadFontFile(Names[Name], &Size)))
            continue;
        trace("%S: kern %d, VDMX %d, gasp %d\n", Names[Name], HasTable(Data, Size, "kern"),
              HasTable(Data, Size, "VDMX"), HasTable(Data, Size, "gasp"));
        for (Index = 0; Index < ARRAYSIZE(Routines); ++Index)
            TestRoutine(Routines[Index].Name, Routines[Index].Routine, Data, Size);
        HeapFree(GetProcessHeap(), 0, Data);
        ++Tested;
    }
    ok(Tested != 0, "No font file was tested\n");
}
