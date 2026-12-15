# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Drive paging write completion and failure paths with the actual NTFS stream election
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cxx', default='c++')
args = parser.parse_args()
writer = (args.root / 'drivers/filesystems/ntfs_new/write.c').read_text()
library = (args.root / 'sdk/lib/fslib/ntfslib_new/src/filerecord/write/filedata.cpp').read_text()


def function(source, name):
    start = source.index('\n' + name + '(') + 1
    return 'NTSTATUS\n' + source[start:source.index('\n}', start) + 2]


fixture = r'''
#include <cassert>
#include <algorithm>
#include <cstdint>
#include <cstddef>
using std::min;
using ULONGLONG = uint64_t;
using ULONG = uint32_t;
using PULONGLONG = ULONGLONG *;
using PUCHAR = unsigned char *;
using NTSTATUS = int;
using BOOLEAN = bool;
using PBOOLEAN = bool *;
#define ASSERT assert
#define TRUE true
#define FALSE false
#define NT_SUCCESS(s) ((s) >= 0)
#define _In_
#define _In_opt_
#define _Out_
#define _In_reads_bytes_(n)
enum {STATUS_SUCCESS=0, STATUS_FILE_CORRUPT_ERROR=-1, TypeData=1, TypeReparsePoint=2, IO_NO_INCREMENT=0};
struct DataRun { bool owned; };
using PDataRun = DataRun *;
struct NtfsVolume {};
using PVolume = NtfsVolume *;
struct Attr {bool IsNonResident,Flags; struct {ULONGLONG InitalizedDataSize,DataSize;} NonResident;};
using PAttribute = Attr *;
struct Vol {bool MetadataResource; NtfsVolume *DiskVolume;};
using PVolumeContextBlock = Vol *;
struct Stream {bool DirectExtending, PagingIoResource, Deleted, DirectExtendDone;};
using PStreamContextBlock = Stream *;
struct File {Stream *StreamCB; void *FileRec,*RequestedStream; int RequestedType;};
using PFileContextBlock = File *;
static NtfsVolume disk;
static Vol vol{true,&disk};
static Stream stream{};
static File file{&stream,nullptr,nullptr,TypeData};
static Attr attr{};
static DataRun runs{};
enum Failure {none, noRuns, zero, writeData, refresh, publish, removed, advanced};
static Failure failure;
static int writes, publications, wakes;
static ULONGLONG startOffset;
static unsigned char payload[512];
static bool ExIsResourceAcquiredExclusiveLite(bool *r) {return *r;}
static bool ExIsResourceAcquiredSharedLite(bool *r) {return *r;}
static void NtfsAcquireMetadata(Vol *v) {assert(!v->MetadataResource); v->MetadataResource=true;}
static void NtfsReleaseMetadata(Vol *v) {assert(v->MetadataResource); v->MetadataResource=false;}
static PAttribute NtfsFileRecordGetAttribute(void*,int type,void*) {assert(vol.MetadataResource);return type==TypeData?&attr:nullptr;}
static PDataRun NtfsFileRecordSnapshotRuns(void*,Attr*) {
    assert(vol.MetadataResource && !runs.owned);
    if (failure==noRuns) return nullptr;
    runs.owned=true; return &runs;
}
static void KeClearEvent(bool *e) {assert(vol.MetadataResource && stream.DirectExtending); *e=false;}
static void KeSetEvent(bool *e,int,bool) {assert(vol.MetadataResource && !stream.DirectExtending); *e=true; ++wakes;}
static NTSTATUS ZeroRunBytes(PVolume,PDataRun r,ULONGLONG offset,ULONGLONG length) {
    assert(!vol.MetadataResource && stream.PagingIoResource && stream.DirectExtending && !stream.DirectExtendDone);
    assert(r->owned && offset==min(startOffset,attr.NonResident.InitalizedDataSize) && offset+length==startOffset);
    return failure==zero?-2:0;
}
using NTFS_WRITE_VOLUME_ROUTINE = void();
static void NtfsWriteVolumeContext() {}
static NTSTATUS WriteRunBytes(PVolume,PDataRun r,ULONGLONG offset,PUCHAR data,ULONG length,NTFS_WRITE_VOLUME_ROUTINE *writeRoutine) {
    assert(writeRoutine == NtfsWriteVolumeContext);
    assert(!vol.MetadataResource && r->owned && data==payload && length==sizeof(payload) && offset==startOffset);
    ++writes; return failure==writeData?-3:0;
}
static void FreeDataRun(PDataRun r) {assert(r->owned && !vol.MetadataResource); r->owned=false;}
static NTSTATUS NtfsGetAttributeRecordRange(void*,PAttribute a,ULONGLONG *offset,ULONG *size) {
    assert(vol.MetadataResource && a==&attr); *offset=4096; *size=1024; return 0;
}
static bool NtfsReadAheadMetadata(Vol *v,ULONGLONG,ULONG) {
    NtfsReleaseMetadata(v);
    assert(stream.DirectExtending && stream.PagingIoResource);
    if (failure==removed) stream.Deleted=true;
    if (failure==advanced) attr.NonResident.InitalizedDataSize=32768;
    NtfsAcquireMetadata(v); return true;
}
static NTSTATUS NtfsRefreshDirectoryRecord(Vol*,File*) {assert(vol.MetadataResource);return failure==refresh?-4:0;}
static NTSTATUS NtfsFileRecordSetFileValidDataLength(void*,int,void*,ULONGLONG end) {
    assert(vol.MetadataResource && stream.DirectExtending && writes==1 && !stream.Deleted);
    ++publications; if(failure==publish) return -5;
    attr.NonResident.InitalizedDataSize=end; return 0;
}
'''
fixture += '\n' + function(library, 'NtfsWriteAndFreeRunSnapshot')
fixture += '\n' + function(writer, 'NtfsEndDirectExtendLocked')
fixture += '\n' + function(writer, 'NtfsWritePagingRuns')
fixture += r'''
int main() {
    for (Failure test : {none,noRuns,zero,writeData,refresh,publish,removed,advanced}) {
        failure=test; startOffset=8192; writes=publications=wakes=0;
        stream={false,true,false,true}; attr={true,false,{4099,65536}};
        bool handled; NTSTATUS status=NtfsWritePagingRuns(&vol,&file,startOffset,payload,sizeof(payload),&handled);
        assert(handled==(test!=noRuns) && wakes==handled && !stream.DirectExtending && stream.DirectExtendDone);
        assert(!runs.owned && vol.MetadataResource);
        assert((status<0)==(test==zero || test==writeData || test==refresh || test==publish));
        assert(publications==(test==none || test==publish));
        assert(writes==(test!=noRuns && test!=zero));
        assert(attr.NonResident.InitalizedDataSize==(test==none?8704u:test==advanced?32768u:4099u));
    }
    failure=none; stream={false,true,false,true}; attr={true,false,{4099,65536}};
    startOffset=0; writes=publications=wakes=0; bool handled;
    assert(NtfsWritePagingRuns(&vol,&file,0,payload,sizeof(payload),&handled)==0 && handled);
    assert(publications==0 && writes==1 && wakes==1 && attr.NonResident.InitalizedDataSize==4099);
    assert(NtfsWritePagingRuns(&vol,&file,65535,payload,sizeof(payload),&handled)==0 && !handled);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / 'test.cpp'
    path.write_text(fixture)
    executable = Path(tmp) / 'test'
    subprocess.run([args.cxx, '-std=c++17', '-O2', '-Wall', '-Werror', str(path), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
