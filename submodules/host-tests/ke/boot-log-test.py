# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run boot log creation, rotation and short writes on an isolated volume
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'ntos/kd64/kdlog.c').read_text()
fixture = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <stddef.h>
#include <assert.h>
#include <string.h>
#include <wchar.h>
#include <sys/stat.h>
typedef void VOID;
typedef unsigned char UCHAR,BOOLEAN;
typedef char CHAR,*PCHAR;
typedef uint32_t ULONG;
typedef int NTSTATUS;
typedef wchar_t WCHAR;
typedef FILE *HANDLE;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef struct { ULONG Information; } IO_STATUS_BLOCK;
typedef struct { CHAR *Buffer; } ANSI_STRING;
typedef struct { ULONG Length,MaximumLength; WCHAR *Buffer; } UNICODE_STRING,*PUNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct { PUNICODE_STRING Name; } OBJECT_ATTRIBUTES;
typedef struct { BOOLEAN ReplaceIfExists; HANDLE RootDirectory; ULONG FileNameLength; WCHAR FileName[1]; } FILE_RENAME_INFORMATION,*PFILE_RENAME_INFORMATION;
typedef struct { CHAR *NtBootPathName,*ArcBootDeviceName,*ArcHalDeviceName; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
#define _In_
#define _In_reads_bytes_(n)
#define TRUE 1
#define FALSE 0
#define ASSERT assert
#define KeGetCurrentIrql() 0
#define PASSIVE_LEVEL 0
#define NT_SUCCESS(s) ((s)>=0)
#define DPRINT1(...) ((void)0)
#define ANSI_NULL 0
#define PAGED_CODE() ((void)0)
#define FIELD_OFFSET offsetof
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof(*(a)))
#define InitializeObjectAttributes(o,n,f,r,s) ((o)->Name=(n))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlInitAnsiString(a,b) ((a)->Buffer=b)
#define RtlFreeUnicodeString(n) free((n)->Buffer)
#define _strnicmp strncasecmp
#define KdpBootLogResolveGpt() FALSE
#define KdpBootLogQueryDevice() STATUS_SUCCESS
#define RtlStringCbLengthA(p,n,l) ((*(l)=strlen(p)),0)
#define RtlStringCbCopyA(d,n,s) snprintf(d,n,"%s",s)
#define RtlStringCbPrintfA(d,n,...) ((size_t)snprintf(d,n,__VA_ARGS__)<(n)?0:-1)
#define ZwClose fclose
enum { STATUS_SUCCESS=0, STATUS_OBJECT_NAME_NOT_FOUND=-1,STATUS_OBJECT_PATH_NOT_FOUND=-2,
       STATUS_UNSUCCESSFUL=-3, STATUS_IO_DEVICE_ERROR=-4,STATUS_INVALID_PARAMETER=-5,
       STATUS_NAME_TOO_LONG=-6,STATUS_MEDIA_WRITE_PROTECTED=-8,FILE_CREATE=1,FILE_OVERWRITE_IF=2,FILE_OPEN_IF=3,
       FILE_DIRECTORY_FILE=4,FILE_NON_DIRECTORY_FILE=8,FILE_SYNCHRONOUS_IO_NONALERT=16,
       FILE_WRITE_THROUGH=32,FILE_SEQUENTIAL_ONLY=64,FileRenameInformation=128,
       FILE_SHARE_READ=1,FILE_SHARE_WRITE=2,DELETE=4,SYNCHRONIZE=8,FILE_READ_DATA=16,
       FILE_WRITE_DATA=32,FILE_ATTRIBUTE_NORMAL=64,FILE_LIST_DIRECTORY=128 };
static char KdpBootLogName[128],KdpBootLogPath[128],KdpBootLogFallbackName[128];
static BOOLEAN KdpBootLogSystemPartition,KdpBootLogOpenedOnce;
static int volume;
#define KdpBootLogCheckVolume(n) volume
#define IoSetThreadHardErrorMode(m) (m)
static int KdpBootLogLastStatus,failrename,shortwrite,zero,creates,inject,offline;
static void *KdpBootLogDevice;
static HANDLE KdpBootLogHandle;
static uint64_t KdpBootLogWritten;
static ULONG KdpBootLogSectorSize=4;
static char KdpBootLogTail[4];
typedef uint64_t ULONG64;
typedef struct { LARGE_INTEGER StartingVcn; } STARTING_VCN_INPUT_BUFFER;
typedef struct { ULONG ExtentCount; LARGE_INTEGER StartingVcn; } *PRETRIEVAL_POINTERS_BUFFER;
typedef struct { PRETRIEVAL_POINTERS_BUFFER Extents; } *PKDP_BOOT_LOG_STATE;
static PKDP_BOOT_LOG_STATE KdpBootLogPublished;
static PRETRIEVAL_POINTERS_BUFFER KdpBootLogExtents;
static ULONG64 KdpBootLogReserveEnd,KdpBootLogExtentBuffers[2][8];
static ULONG KdpBootLogClusterSize=4;
static char KdpBootLogZeroes[8];
#define min(a,b) ((a)<(b)?(a):(b))
#define KDP_BOOT_LOG_RESERVE_SIZE 8
#define STATUS_BUFFER_OVERFLOW -7
#define ZwFsControlFile(h,e,a,c,s,ctl,in,n,out,m) ((out)->ExtentCount=1,0)

static int RtlAnsiStringToUnicodeString(UNICODE_STRING *n, ANSI_STRING *a,int allocate)
{
    n->Length=strlen(a->Buffer)*sizeof(WCHAR);
    n->MaximumLength=n->Length+sizeof(WCHAR);
    n->Buffer=malloc(n->MaximumLength);
    mbstowcs(n->Buffer,a->Buffer,128);
    return 0;
}
static const char *path(const WCHAR *name,size_t bytes)
{
    static char file[256];
    size_t n=bytes/sizeof(WCHAR);
    assert(n<sizeof(file));
    for(size_t i=0;i<n;i++) file[i]=name[i]=='\\'?'/':(char)name[i];
    file[n]=0;
    if (!strncmp(file,"/SystemRoot/",12)) {
        memmove(file+22,file+12,strlen(file+12)+1);
        memcpy(file,"/ArcName/disk/Windows/",22);
    }
    assert(!strncmp(file,"/ArcName/disk/",14));
    return file+1;
}
static char opened[256];
static int ZwOpenFile(HANDLE *h,int access,OBJECT_ATTRIBUTES *o,IO_STATUS_BLOCK *s,int share,int flags)
{
    if (offline) return STATUS_IO_DEVICE_ERROR;
    snprintf(opened,sizeof(opened),"%s",path(o->Name->Buffer,o->Name->Length));
    *h=fopen(opened,"rb");
    return *h?0:STATUS_OBJECT_NAME_NOT_FOUND;
}
static int ZwSetInformationFile(HANDLE h,IO_STATUS_BLOCK *s,PFILE_RENAME_INFORMATION r,ULONG n,int type)
{
    assert(r->ReplaceIfExists && !r->RootDirectory && type==FileRenameInformation);
    if(failrename) return STATUS_UNSUCCESSFUL;
    return rename(opened,path(r->FileName,r->FileNameLength));
}
static int ZwCreateFile(HANDLE *h,int access,OBJECT_ATTRIBUTES *o,IO_STATUS_BLOCK *s,void *z,
                        int attr,int share,int disp,int flags,void *ea,int len)
{
    const char *file=path(o->Name->Buffer,o->Name->Length);
    if (offline) return STATUS_IO_DEVICE_ERROR;
    if(flags & FILE_DIRECTORY_FILE) {
        mkdir(file,0700);
        *h=fopen(file,"r");
    } else {
        ++creates;
        if(inject) { FILE *r=fopen(file,"wb");assert(r);fputs("other",r);fclose(r);inject=0; }
        *h=fopen(file,disp==FILE_CREATE?"wbx":"rb+");
        if(!*h && disp==FILE_OPEN_IF) *h=fopen(file,"wb");
    }
    return *h?0:errno==ENOENT?STATUS_OBJECT_PATH_NOT_FOUND:STATUS_UNSUCCESSFUL;
}
static int ZwWriteFile(HANDLE h,void *e,void *a,void *c,IO_STATUS_BLOCK *s,char *data,ULONG n,LARGE_INTEGER *pos,void *key)
{
    if(zero) { s->Information=0; return 0; }
    if(shortwrite && n>3) n=3;
    assert(fseek(h,pos->QuadPart,SEEK_SET)==0);
    s->Information=fwrite(data,1,n,h);
    return 0;
}
"""
for name in ('Append','ExtendReserve','UseFallback','KeepPrevious','TryOpen','Open','UseSystemPartition'):
    fixture += re.search(r'(?ms)^static \w+ KdpBootLog' + name + r'\([^;]*?^\{.*?^\}', source)[0] + '\n'
fixture += r"""
#define NTAPI
#define PVOID void *
#define KPRIORITY int
#define NotificationEvent 0
#define SynchronizationEvent 1
#define KeInitializeEvent(...) ((void)0)
typedef struct { int Id; } KEVENT;
static KEVENT KdpBootLogWake,KdpBootLogStopped,KdpBootLogVolumeReleased;
static int KdpBootLogVolumeHeld,released;
static BOOLEAN KdpBootLogWatchTried=1;
#define KdpBootLogWatchVolume() ((void)0)
#define ReadAcquire(p) (*(p))
#define InterlockedExchangePointer(p,v) (*(p)=(v))
#define KeClearEvent(e) ((void)0)
#define KdpGrowPrintLog() ((void)0)
#define KeSetEvent(e,...) ((e)==&KdpBootLogStopped?(stopped=1):(e)==&KdpBootLogVolumeReleased?(released=1):0)
#define PsCreateSystemThread(p,a,b,c,d,fn,g) (*(p)=tmpfile(),writer=fn,0)
#define ZwSetInformationThread(...) ((void)0)
#define KDP_BOOT_LOG_POLL_MS 250
#define KDP_BOOT_LOG_REPORT_POLLS 40
#define KDP_BOOT_LOG_FALLBACK_POLLS 120
#define KDP_BOOT_LOG_STAGING_SIZE 256
#define ExAllocatePoolWithTag(t,n,g) malloc(n)
#define ExFreePoolWithTag(p,t) free(p)
#define KdpBootLogTrim() ((void)0)
#define KdpBootLogPublish() ((void)0)
#define ZwFlushBuffersFile(h,s) fflush(h)
#define KeWaitForSingleObject(...) release_volume()
#define LOW_REALTIME_PRIORITY 1
#define PsTerminateSystemThread(s) return
#define UNREFERENCED_PARAMETER(p) ((void)(p))
static char KdpBootLogBuffer[128], *KdpBootLogStaging;
static ULONG KdpBootLogWaitPolls,KdpBootLogStaged;
static ULONG64 KdpBootLogStagingLost,KdpBootLogPosition;
static int KdpBootLogStopping,KdpBootLogThreadStarted,stopped,waits,stop_offline;
static void (*writer)(void *);
static ULONG KdpCopyPrintBufferFrom(ULONG64 *pos,char *data,ULONG capacity,ULONG64 *lost)
{
    const char *msg = offline ? "early" : "late";
    *lost=0;
    if (*pos == 9 || (offline && *pos == 5)) return 0;
    assert(capacity >= strlen(msg));
    *pos+=strlen(msg);
    memcpy(data,msg,strlen(msg));
    return strlen(msg);
}
static int failures;
#define CHECK(e) do { if (!(e)) { printf("FAIL %s\n",#e); ++failures; } } while(0)
static void close_held(void)
{
    CHECK(released && !KdpBootLogHandle);
    KdpBootLogVolumeHeld=0;
}
static void release_volume(void)
{
    if (KdpBootLogVolumeHeld) { close_held(); return; }
    assert(++waits <= 2);
    if (waits == 1) {
        assert(KdpBootLogStaged==5);
        if (stop_offline) KdpBootLogStopping=1;
        else offline=0;
    } else KdpBootLogStopping=1;
}
"""
for name in ('KdpBootLogStage','KdpBootLogFlushStaging','KdpBootLogThread','KdInitializeBootLog'):
    fixture += re.search(r'(?ms)^(?:static )?VOID (?:NTAPI )?' + name + r'\([^;]*?^\{.*?^\}', source)[0].replace('%I64u', '%lu') + '\n'
fixture += r"""
static int content(const char *name,const char *value)
{
    char data[64]={0}; FILE *f=fopen(name,"rb");
    if (!f) return 0;
    size_t got=fread(data,1,sizeof(data),f);
    fclose(f);
    return got==strlen(value) && !memcmp(data,value,got);
}
static void close_log(void)
{
    if(KdpBootLogHandle) fclose(KdpBootLogHandle);
    KdpBootLogHandle=NULL;
    KdpBootLogWritten=0;
    KdpBootLogOpenedOnce=0;
}
int main(void)
{
    const char *last="ArcName/disk/lastboot.log",*prev="ArcName/disk/prevboot.log";
    LOADER_PARAMETER_BLOCK loader={"\\Windows\\","disk"};
    mkdir("ArcName",0700);mkdir("ArcName/disk",0700);mkdir("ArcName/disk/Windows",0700);
    strcpy(KdpBootLogFallbackName,"\\ArcName\\disk\\lastboot.log");
    strcpy(KdpBootLogName,KdpBootLogFallbackName);
    CHECK(!KdpBootLogOpen());
    CHECK(!KdpBootLogAppend("boot1",5));close_log();
    CHECK(content(last,"boot1"));
    CHECK(!KdpBootLogOpen());
    CHECK(!KdpBootLogAppend("boot2",5));close_log();
    CHECK(content(last,"boot2") && content(prev,"boot1"));
    CHECK(!KdpBootLogOpen());
    shortwrite=1;
    CHECK(!KdpBootLogAppend("boot3xy",7));
    CHECK(KdpBootLogWritten==7 && !memcmp(KdpBootLogTail,"3xy",3));
    zero=1;
    CHECK(!NT_SUCCESS(KdpBootLogAppend("bad",3)) && KdpBootLogWritten==7);
    close_log();
    CHECK(content(last,"boot3xy") && content(prev,"boot2"));
    failrename=1;
    CHECK(!NT_SUCCESS(KdpBootLogOpen()));
    close_log();
    CHECK(content(last,"boot3xy") && content(prev,"boot2"));
    failrename=0;inject=1;
    CHECK(!NT_SUCCESS(KdpBootLogOpen()) && !KdpBootLogHandle);
    CHECK(content(last,"other") && content(prev,"boot3xy"));
    CHECK(!KdpBootLogOpen());
    CHECK(content(prev,"other"));
    zero=0;
    KdpBootLogExtendReserve();
    CHECK(KdpBootLogReserveEnd==16 && KdpBootLogExtents && ftell(KdpBootLogHandle)==16);
    KdpBootLogWritten=16;
    zero=1;
    KdpBootLogExtendReserve();
    CHECK(KdpBootLogReserveEnd==16 && !KdpBootLogExtents);
    close_log();
    zero=0;
    offline=1;
    KdInitializeBootLog(&loader);
    CHECK(KdpBootLogThreadStarted && writer && !KdpBootLogHandle);
    if (writer) {
        writer(NULL);
        CHECK(stopped && !KdpBootLogStaging && !KdpBootLogHandle);
        CHECK(content(last,"earlylate"));
    }
    close_log();
    writer=NULL;
    KdpBootLogPosition=KdpBootLogThreadStarted=KdpBootLogStopping=stopped=waits=0;
    offline=stop_offline=1;
    KdInitializeBootLog(&loader);
    CHECK(writer && !KdpBootLogHandle);
    if (writer) {
        writer(NULL);
        CHECK(stopped && !KdpBootLogStaging && !KdpBootLogHandle && waits==1);
        CHECK(content(last,"earlylate"));
    }
    writer=NULL;
    KdpBootLogThreadStarted=KdpBootLogStopping=stopped=waits=released=0;
    KdpBootLogPosition=5;
    offline=stop_offline=0;
    KdInitializeBootLog(&loader);
    CHECK(writer && KdpBootLogHandle);
    if (writer) {
        KdpBootLogVolumeHeld=1;
        waits=1;
        writer(NULL);
        CHECK(stopped && released && content(last,"late") && content(prev,"earlylate"));
    }
    close_log();
    loader.ArcBootDeviceName="ramdisk(0)";
    loader.ArcHalDeviceName="disk";
    KdpBootLogStopping=KdpBootLogThreadStarted=0;
    KdInitializeBootLog(&loader);
    CHECK(KdpBootLogSystemPartition && !strcmp(KdpBootLogName,"\\ArcName\\disk\\lastboot.log"));
    CHECK(KdpBootLogHandle && !KdpBootLogAppend("early",5));
    close_log();
    CHECK(content(last,"early") && content(prev,"late"));
    KdpBootLogSystemPartition=0;
    KdpBootLogPath[0]=0;
    mkdir("ArcName/disk/Windows",0700);
    char long_device[160];
    memset(long_device,'a',sizeof(long_device)-1);
    long_device[sizeof(long_device)-1]=0;
    loader.ArcBootDeviceName=long_device;
    writer=NULL;
    offline=KdpBootLogThreadStarted=KdpBootLogStopping=0;
    KdInitializeBootLog(&loader);
    CHECK(writer && KdpBootLogHandle && !strcmp(KdpBootLogName,"\\SystemRoot\\lastboot.log"));
    if (KdpBootLogHandle) {
        CHECK(!KdpBootLogAppend("long",4));
        close_log();
        CHECK(content("ArcName/disk/Windows/lastboot.log","long") && content(last,"early"));
    }
    loader.ArcBootDeviceName="disk";
    strcpy(KdpBootLogPath,"lastboot.log");
    writer=NULL;
    KdpBootLogThreadStarted=0;
    KdInitializeBootLog(&loader);
    CHECK(!strcmp(KdpBootLogName,"\\ArcName\\disk\\lastboot.log"));
    CHECK(KdpBootLogHandle != NULL);
    if (KdpBootLogHandle) {
        CHECK(!KdpBootLogAppend("root",4));
        close_log();
        CHECK(content(last,"root") && content(prev,"early"));
    }
    return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'rotation'
    subprocess.run([args.cc, '-std=gnu11', '-x', 'c', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary], cwd=tmp).returncode)
