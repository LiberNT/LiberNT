# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The I/O manager's own answers survive a caller buffer that faults after the probe and leave the status block alone on an error
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--source', help='iofileinfo.c to test instead of the one under --root')
args = parser.parse_args()
source_path = pathlib.Path(args.source) if args.source else pathlib.Path(args.root) / 'ntos/io/iomgr/iofileinfo.c'
source = source_path.read_text()


def definition(name):
    head = source.find('\n' + name + '(\n')
    if head < 0:
        return ''
    start = source.rindex('\n\n', 0, head) + 2
    brace = source.index('\n{', head) + 1
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


def answered_path():
    start = source.index('    Status = IopAnswerFromFileObject(FileObject,\n')
    start = source.index('    if (Answered)\n', start)
    end = source.index('\n    }\n', start) + len('\n    }\n')
    begin = source.rindex('    Status = IopAnswerFromFileObject(FileObject,\n', 0, start)
    return source[begin:end]


fixture = r'''
#define _GNU_SOURCE
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#define _In_
#define _Out_
#define _Out_opt_
#define TRUE 1
#define FALSE 0
#define C_ASSERT(e) _Static_assert(e, #e)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NT_ERROR(s) ((ULONG)(s) >> 30 == 3)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define EXCEPTION_EXECUTE_HANDLER 1
#define FO_SYNCHRONOUS_IO 0x2
#define FO_ALERTABLE_IO 0x4
#define FO_NO_INTERMEDIATE_BUFFERING 0x8
#define FO_WRITE_THROUGH 0x10
#define FO_SEQUENTIAL_ONLY 0x20
#define FO_SKIP_COMPLETION_PORT 0x02000000
#define FO_SKIP_SET_EVENT 0x04000000
#define FO_SKIP_SET_FAST_IO 0x08000000
#define FILE_WRITE_THROUGH 0x2
#define FILE_SEQUENTIAL_ONLY 0x4
#define FILE_NO_INTERMEDIATE_BUFFERING 0x8
#define FILE_SYNCHRONOUS_IO_ALERT 0x10
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define FILE_SKIP_COMPLETION_PORT_ON_SUCCESS 0x1
#define FILE_SKIP_SET_EVENT_ON_HANDLE 0x2
#define FILE_SKIP_SET_USER_EVENT_ON_FAST_IO 0x4
#define CHECK(x) do { if (!(x)) { printf("%s: %s:%d: %s failed\n", Scenario, __FILE__, __LINE__, #x); exit(1); } } while (0)
typedef int32_t NTSTATUS;
typedef uint32_t ULONG, *PULONG, ACCESS_MASK;
typedef uint16_t USHORT, *PUSHORT;
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef void VOID, *PVOID;
typedef uintptr_t ULONG_PTR;
typedef enum { FileAccessInformation = 8, FileModeInformation = 16, FileAlignmentInformation = 17,
               FileIoCompletionNotificationInformation = 41, FileNumaNodeInformation = 53 } FILE_INFORMATION_CLASS;
typedef struct { ULONG AlignmentRequirement; int HasNode; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { ULONG Flags; PDEVICE_OBJECT DeviceObject; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct { ACCESS_MASK AccessFlags; } FILE_ACCESS_INFORMATION, *PFILE_ACCESS_INFORMATION;
typedef struct { ULONG Mode; } FILE_MODE_INFORMATION, *PFILE_MODE_INFORMATION;
typedef struct { ULONG AlignmentRequirement; } FILE_ALIGNMENT_INFORMATION, *PFILE_ALIGNMENT_INFORMATION;
typedef struct { USHORT NodeNumber; } FILE_NUMA_NODE_INFORMATION, *PFILE_NUMA_NODE_INFORMATION;
typedef struct { ULONG Flags; } FILE_IO_COMPLETION_NOTIFICATION_INFORMATION, *PFILE_IO_COMPLETION_NOTIFICATION_INFORMATION;

static const char *Scenario;
static sigjmp_buf *SehTop;
static NTSTATUS SehCode;
static int References;
static void Fault(int Signal, siginfo_t *Info, void *Context)
{
    (void)Signal; (void)Info; (void)Context;
    if (!SehTop) {
        static const char Text[] = "unhandled fault writing the caller's buffer\n";
        if (write(1, Scenario, strlen(Scenario)) < 0 || write(1, ": ", 2) < 0 || write(1, Text, sizeof(Text) - 1) < 0) {}
        _exit(1);
    }
    SehCode = STATUS_ACCESS_VIOLATION;
    siglongjmp(*SehTop, 1);
}
#define _SEH2_TRY { sigjmp_buf *SehPrev = SehTop; sigjmp_buf SehFrame; SehTop = &SehFrame; if (sigsetjmp(SehFrame, 1) == 0) {
#define _SEH2_EXCEPT(x) SehTop = SehPrev; } else { SehTop = SehPrev;
#define _SEH2_END } }
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() SehCode

static PDEVICE_OBJECT IoGetDeviceAttachmentBaseRef(PDEVICE_OBJECT DeviceObject) { References++; return DeviceObject; }
static PVOID IopGetDeviceNode(PDEVICE_OBJECT DeviceObject) { return DeviceObject->HasNode ? DeviceObject : NULL; }
static NTSTATUS IoGetDeviceNumaNode(PDEVICE_OBJECT DeviceObject, PUSHORT Node) { (void)DeviceObject; *Node = 0; return STATUS_SUCCESS; }
static void ObDereferenceObject(PVOID Object) { (void)Object; References--; }

@DEFINITIONS@

static NTSTATUS Query(PFILE_OBJECT FileObject, PDEVICE_OBJECT DeviceObject, FILE_INFORMATION_CLASS FileInformationClass,
                      ACCESS_MASK GrantedAccess, PVOID FileInformation, PIO_STATUS_BLOCK IoStatusBlock)
{
    NTSTATUS Status;
    ULONG ReturnedLength = 0;
    BOOLEAN Answered = FALSE;
    struct { ACCESS_MASK GrantedAccess; } HandleInfo = { GrantedAccess };

    References++;
@ANSWERED@
    CHECK(!"the class was answered by the I/O manager");
    return Status;
}

int main(void)
{
    static const FILE_INFORMATION_CLASS Classes[] = { FileAccessInformation, FileModeInformation,
                                                      FileAlignmentInformation, FileIoCompletionNotificationInformation };
    struct sigaction Action;
    DEVICE_OBJECT Device = { 0x1ff, 0 };
    FILE_OBJECT File = { FO_SYNCHRONOUS_IO | FO_SKIP_SET_EVENT, &Device };
    IO_STATUS_BLOCK Iosb;
    unsigned char *Page;
    size_t PageSize = (size_t)sysconf(_SC_PAGESIZE);
    NTSTATUS Status;
    unsigned i;

    memset(&Action, 0, sizeof(Action));
    Action.sa_sigaction = Fault;
    Action.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &Action, NULL);
    sigaction(SIGBUS, &Action, NULL);
    Page = mmap(NULL, PageSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Page == MAP_FAILED) return 2;

    for (i = 0; i < sizeof(Classes) / sizeof(Classes[0]); i++) {
        static char Name[64];
        snprintf(Name, sizeof(Name), "class %d into a writable buffer", Classes[i]);
        Scenario = Name;
        memset(Page, 0xcc, PageSize);
        Iosb.Status = 0x12345678;
        Iosb.Information = 0x87654321;
        Status = Query(&File, &Device, Classes[i], 0x120089, Page, &Iosb);
        CHECK(Status == STATUS_SUCCESS);
        CHECK(Iosb.Status == STATUS_SUCCESS && Iosb.Information == sizeof(ULONG));
        CHECK(*(ULONG *)Page != 0xccccccccu && Page[sizeof(ULONG)] == 0xcc);
        CHECK(References == 0);

        snprintf(Name, sizeof(Name), "class %d into a buffer made read-only after the probe", Classes[i]);
        memset(Page, 0xcc, PageSize);
        CHECK(mprotect(Page, PageSize, PROT_READ) == 0);
        Iosb.Status = 0x12345678;
        Iosb.Information = 0x87654321;
        Status = Query(&File, &Device, Classes[i], 0x120089, Page, &Iosb);
        CHECK(Status == STATUS_ACCESS_VIOLATION);
        CHECK(Iosb.Status == 0x12345678 && Iosb.Information == 0x87654321);
        CHECK(*(ULONG *)Page == 0xccccccccu);
        CHECK(References == 0);
        CHECK(SehTop == NULL);
        CHECK(mprotect(Page, PageSize, PROT_READ | PROT_WRITE) == 0);
    }

    Scenario = "the node of a device outside the device tree";
    memset(Page, 0xcc, PageSize);
    Iosb.Status = 0x12345678;
    Iosb.Information = 0x87654321;
    Status = Query(&File, &Device, FileNumaNodeInformation, 0x120089, Page, &Iosb);
    CHECK(Status == STATUS_NO_SUCH_DEVICE);
    CHECK(Iosb.Status == 0x12345678 && Iosb.Information == 0x87654321);
    CHECK(Page[0] == 0xcc && Page[1] == 0xcc);
    CHECK(References == 0);

    Scenario = "the node of a device in the device tree";
    Device.HasNode = 1;
    Status = Query(&File, &Device, FileNumaNodeInformation, 0x120089, Page, &Iosb);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Iosb.Status == STATUS_SUCCESS && Iosb.Information == sizeof(USHORT));
    CHECK(Page[0] == 0 && Page[1] == 0 && Page[2] == 0xcc);
    CHECK(References == 0);
    return 0;
}
'''
fixture = fixture.replace('@DEFINITIONS@', definition('IopWriteAnswerUlong') + definition('IopAnswerFromFileObject'))
fixture = fixture.replace('@ANSWERED@', answered_path())
with tempfile.TemporaryDirectory(prefix='io-answer-seh-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True, timeout=10)
