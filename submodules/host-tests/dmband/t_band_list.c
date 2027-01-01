/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every band list gives the track one band, which the track releases, whatever the list leaves out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <initguid.h>
#include "dll/directx/wine/dmband/bandtrack.c"
#include <hostcheck.h>

#define HEADER 1
#define HEADER2 2
#define FORM 4

typedef struct _TEST_BAND
{
    IDirectMusicBand Band;
    IPersistStream Persist;
    LONG References;
    ULONG Loads;
} TEST_BAND;

static TEST_BAND Bands[4];
static ULONG Created;
static ULONG Pending;
static HRESULT LoadResult;

static HRESULT WINAPI BandQueryInterface(IDirectMusicBand *Iface, REFIID Id, void **Object)
{
    TEST_BAND *Band = CONTAINING_RECORD(Iface, TEST_BAND, Band);

    Band->References++;
    *Object = &Band->Persist;
    return S_OK;
}

static ULONG WINAPI BandAddRef(IDirectMusicBand *Iface)
{
    return ++CONTAINING_RECORD(Iface, TEST_BAND, Band)->References;
}

static ULONG WINAPI BandRelease(IDirectMusicBand *Iface)
{
    return --CONTAINING_RECORD(Iface, TEST_BAND, Band)->References;
}

static ULONG WINAPI PersistRelease(IPersistStream *Iface)
{
    return --CONTAINING_RECORD(Iface, TEST_BAND, Persist)->References;
}

static HRESULT WINAPI PersistLoad(IPersistStream *Iface, IStream *Stream)
{
    CONTAINING_RECORD(Iface, TEST_BAND, Persist)->Loads++;
    return LoadResult;
}

static const IDirectMusicBandVtbl BandTable =
{
    .QueryInterface = BandQueryInterface, .AddRef = BandAddRef, .Release = BandRelease,
};

static const IPersistStreamVtbl PersistTable =
{
    .Release = PersistRelease, .Load = PersistLoad,
};

HRESULT WINAPI CoCreateInstance(REFCLSID Class, IUnknown *Outer, DWORD Context, REFIID Id, void **Object)
{
    TEST_BAND *Band = &Bands[Created++];

    Band->Band.lpVtbl = &BandTable;
    Band->Persist.lpVtbl = &PersistTable;
    Band->References = 1;
    Band->Loads = 0;
    *Object = &Band->Band;
    return S_OK;
}

HRESULT stream_next_chunk(IStream *Stream, struct chunk_entry *Chunk)
{
    Chunk->type = 0;
    if (Pending & HEADER)
        Chunk->id = DMUS_FOURCC_BANDITEM_CHUNK;
    else if (Pending & HEADER2)
        Chunk->id = DMUS_FOURCC_BANDITEM_CHUNK2;
    else if (Pending & FORM)
    {
        Chunk->id = FOURCC_RIFF;
        Chunk->type = DMUS_FOURCC_BAND_FORM;
    }
    else
        return S_FALSE;
    Pending &= Pending - 1;
    return S_OK;
}

HRESULT stream_chunk_get_data(IStream *Stream, const struct chunk_entry *Chunk, void *Data, ULONG Size)
{
    LONG *Times = Data;

    Times[0] = 7;
    if (Size > sizeof(*Times))
        Times[1] = 9;
    return S_OK;
}

static HRESULT WINAPI StreamSeek(IStream *Iface, LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *Position)
{
    return S_OK;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

static void TestList(ULONG Chunks, HRESULT Result, LONG Logical, LONG Physical)
{
    static const IStreamVtbl StreamTable = { .Seek = StreamSeek };
    IStream Stream = { (IStreamVtbl *)&StreamTable };
    struct chunk_entry Parent = { 0 };
    struct band_track *Track;
    struct band_entry *Entry;
    HRESULT Status;

    memset(Bands, 0, sizeof(Bands));
    Created = 0;
    Pending = Chunks;
    LoadResult = Result;
    Track = calloc(1, sizeof(*Track));
    Track->ref = 1;
    Track->IDirectMusicTrack8_iface.lpVtbl = &band_track_vtbl;
    list_init(&Track->bands);

    Status = parse_lbnd_list(Track, &Stream, &Parent);
    HOST_CHECK_MSG(Status == Result, "chunks %u: result %#x", Chunks, (unsigned)Status);
    HOST_CHECK_MSG(Created == 1, "chunks %u: %u bands were created", Chunks, Created);
    if (SUCCEEDED(Result) && Created == 1)
    {
        HOST_CHECK_MSG(list_count(&Track->bands) == 1, "chunks %u: the track has %u bands", Chunks, list_count(&Track->bands));
        Entry = LIST_ENTRY(list_head(&Track->bands), struct band_entry, entry);
        HOST_CHECK_MSG(Entry->band == &Bands[0].Band, "chunks %u: the track has another band", Chunks);
        HOST_CHECK_MSG(Entry->head.lBandTimeLogical == Logical, "chunks %u: logical time %d", Chunks, (int)Entry->head.lBandTimeLogical);
        HOST_CHECK_MSG(Entry->head.lBandTimePhysical == Physical, "chunks %u: physical time %d", Chunks, (int)Entry->head.lBandTimePhysical);
        HOST_CHECK_MSG(Bands[0].Loads == !!(Chunks & FORM), "chunks %u: %u loads", Chunks, Bands[0].Loads);
    }
    if (Created == 1)
        band_track_Release(&Track->IDirectMusicTrack8_iface);
    HOST_CHECK_MSG(Bands[0].References == 0, "chunks %u: %d references are left", Chunks, (int)Bands[0].References);
}

int main(void)
{
    TestList(HEADER | FORM, S_OK, 7, 7);
    TestList(HEADER2 | FORM, S_OK, 7, 9);
    TestList(FORM, S_OK, 0, 0);
    TestList(HEADER | FORM, E_FAIL, 0, 0);
    TestList(HEADER, S_OK, 7, 7);
    TestList(0, S_OK, 0, 0);
    return HOST_CHECK_DONE();
}
