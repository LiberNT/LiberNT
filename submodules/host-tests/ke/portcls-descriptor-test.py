# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check what is left of an audio subdevice descriptor that cannot be completed
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define NTAPI
#define TRUE 1
#define FALSE 0
#define MAXULONG 0xffffffffu
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define RtlCopyMemory memcpy
#define RtlMoveMemory memmove
#define RtlStringFromGUID(g, s) STATUS_INSUFFICIENT_RESOURCES
#define RtlInitEmptyUnicodeString(s, b, n) ((s)->Buffer = (b))
#define RtlFreeUnicodeString(s) ((void)0)
#define IsEqualGUIDAligned(a, b) (!memcmp(&(a), &(b), sizeof(GUID)))
#define PCPROPERTY_ITEM_FLAG_GET 1
#define PCPROPERTY_ITEM_FLAG_SET 2
#define PCPROPERTY_ITEM_FLAG_BASICSUPPORT 0x200
typedef void VOID, *PVOID, *PUNKNOWN;
typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
typedef uintptr_t ULONG_PTR;
typedef unsigned short WCHAR;
typedef int KSPIN_LOCK, *PKSPIN_LOCK;
typedef struct { ULONG Data[4]; } GUID, *LPGUID;
typedef struct { WCHAR *Buffer; } UNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
enum { NonPagedPool, TAG_PORTCLASS };

typedef NTSTATUS (*HANDLER)(void);
typedef struct { GUID Set; ULONG Id, Flags; } KSIDENTIFIER, KSPROPERTY;
typedef struct { ULONG_PTR Data[3]; } KSEVENTDATA;
typedef struct { ULONG PropertyId; HANDLER GetPropertyHandler; ULONG MinProperty, MinData; HANDLER SetPropertyHandler; const KSPROPERTY *Relations; HANDLER SupportHandler; } KSPROPERTY_ITEM, *PKSPROPERTY_ITEM;
typedef struct { const GUID *Set; ULONG PropertiesCount; const KSPROPERTY_ITEM *PropertyItem; } KSPROPERTY_SET, *PKSPROPERTY_SET;
typedef struct { ULONG EventId, DataInput, ExtraEntryData; HANDLER AddHandler, RemoveHandler, SupportHandler; } KSEVENT_ITEM, *PKSEVENT_ITEM;
typedef struct { const GUID *Set; ULONG EventsCount; const KSEVENT_ITEM *EventItem; } KSEVENT_SET, *PKSEVENT_SET;
typedef struct { ULONG FromNode, FromNodePin, ToNode, ToNodePin; } KSTOPOLOGY_CONNECTION, *PKSTOPOLOGY_CONNECTION, PCCONNECTION_DESCRIPTOR;
typedef struct { ULONG TopologyNodesCount; const GUID *TopologyNodes; ULONG TopologyConnectionsCount; const KSTOPOLOGY_CONNECTION *TopologyConnections; const GUID *TopologyNodesNames; } KSTOPOLOGY, *PKSTOPOLOGY;
enum { KSPIN_COMMUNICATION_NONE, KSPIN_COMMUNICATION_SINK, KSPIN_COMMUNICATION_SOURCE, KSPIN_COMMUNICATION_BOTH };
typedef struct { ULONG InterfacesCount; const KSIDENTIFIER *Interfaces; int Communication; } KSPIN_DESCRIPTOR, *PKSPIN_DESCRIPTOR;
typedef struct { const GUID *Set; ULONG Id, Flags; HANDLER Handler; } PCPROPERTY_ITEM, *PPCPROPERTY_ITEM, PCEVENT_ITEM, *PPCEVENT_ITEM;
typedef struct { ULONG PropertyItemSize, PropertyCount; const PCPROPERTY_ITEM *Properties; ULONG EventItemSize, EventCount; const PCEVENT_ITEM *Events; } PCAUTOMATION_TABLE, *PPCAUTOMATION_TABLE;
typedef struct { ULONG MaxGlobalInstanceCount, MaxFilterInstanceCount, MinFilterInstanceCount; const PCAUTOMATION_TABLE *AutomationTable; KSPIN_DESCRIPTOR KsPinDescriptor; } PCPIN_DESCRIPTOR, *PPCPIN_DESCRIPTOR;
typedef struct { ULONG Flags; const PCAUTOMATION_TABLE *AutomationTable; const GUID *Type, *Name; } PCNODE_DESCRIPTOR, *PPCNODE_DESCRIPTOR;
typedef struct
{
    const PCAUTOMATION_TABLE *AutomationTable;
    ULONG PinSize, PinCount; const PCPIN_DESCRIPTOR *Pins;
    ULONG NodeSize, NodeCount; const PCNODE_DESCRIPTOR *Nodes;
    ULONG ConnectionCount; const PCCONNECTION_DESCRIPTOR *Connections;
    ULONG CategoryCount; const GUID *Categories;
} PCFILTER_DESCRIPTOR, *PPCFILTER_DESCRIPTOR;
typedef struct { PVOID Data[4]; } PC_EVENT_ENTRY_CONTEXT;
static NTSTATUS PcEventAddHandler(void) { return 0; }
static NTSTATUS PcEventRemoveHandler(void) { return 0; }
static NTSTATUS PcEventSupportHandler(void) { return 0; }
static NTSTATUS PropertyItemDispatch(void) { return 0; }

/* Every block is known; one that is released stays, so that its use or a second release is seen */
#define MAX_BLOCKS 64
static struct { void *p; size_t n; int Live; } Blocks[MAX_BLOCKS];
static int Asked, NoMemoryAt, Wrong;
static PVOID AllocateItem(int Type, size_t n, ULONG Tag)
{
    if (Asked + 1 == NoMemoryAt) { NoMemoryAt = -1; return NULL; }
    if (Asked == MAX_BLOCKS) abort();
    Blocks[Asked].n = n;
    Blocks[Asked].Live = 1;
    return Blocks[Asked++].p = calloc(1, n);
}
static void FreeItem(PVOID p, ULONG Tag)
{
    for (int i = 0; i < Asked; i++)
        if (Blocks[i].p == p && Blocks[i].Live) { memset(p, 0xEE, Blocks[i].n); Blocks[i].Live = 0; return; }
    Wrong = 1;
}
static int Left(void) { int n = 0; for (int i = 0; i < Asked; i++) n += Blocks[i].Live; return n; }
'''

MAIN = r'''
static GUID Guids[10];
static const KSPROPERTY_ITEM PortItems[3] = {{1}, {2}, {3}};
static KSPROPERTY_SET PortSets[3] = {{&Guids[0], 2, PortItems}, {&Guids[1], 0, PortItems}, {&Guids[2], 1, PortItems}};
static const KSEVENT_ITEM PortEvents[2] = {{1, sizeof(KSEVENTDATA)}, {2, sizeof(KSEVENTDATA)}};
static KSEVENT_SET PortEventSet = {&Guids[3], 2, PortEvents};
/* One property in a set of the port, one in its empty set, two in a new one */
static const PCPROPERTY_ITEM FilterItems[4] = {{&Guids[0], 9, 3}, {&Guids[1], 1, 1}, {&Guids[4], 1, 1}, {&Guids[4], 2, 2}};
static PCEVENT_ITEM FilterEvents[2] = {{&Guids[3], 7, 0, PcEventAddHandler}, {&Guids[5], 1, 0, PcEventAddHandler}};
static const PCPROPERTY_ITEM PinItems[1] = {{&Guids[6], 1, 1}}, NodeItems[1] = {{&Guids[7], 1, 0x200}};
#define TABLE(p, n, e, m) {sizeof(PCPROPERTY_ITEM), n, p, sizeof(PCEVENT_ITEM), m, e}
static const PCAUTOMATION_TABLE FilterTable = TABLE(FilterItems, 4, FilterEvents, 2), PinTable = TABLE(PinItems, 1, NULL, 0), NodeTable = TABLE(NodeItems, 1, NULL, 0);
static const PCPIN_DESCRIPTOR Pins[2] = {{1, 2, 3, NULL, {0, NULL, KSPIN_COMMUNICATION_SINK}}, {4, 5, 6, &PinTable}};
static const PCNODE_DESCRIPTOR Nodes[2] = {{0, NULL, &Guids[8], &Guids[9]}, {0, &NodeTable, &Guids[9]}};
static const PCCONNECTION_DESCRIPTOR Connections[2] = {{1, 2, 3, 4}, {5, 6, 7, 8}};
static const KSIDENTIFIER Interface = {{{1}}};
static PCFILTER_DESCRIPTOR Full = {&FilterTable, sizeof(PCPIN_DESCRIPTOR), 2, Pins, sizeof(PCNODE_DESCRIPTOR), 2, Nodes, 2, Connections, 0, NULL};
static PCFILTER_DESCRIPTOR Plain = {NULL, sizeof(PCPIN_DESCRIPTOR), 1, Pins, sizeof(PCNODE_DESCRIPTOR), 0, NULL, 2, Connections, 0, NULL};

static SUBDEVICE_DESCRIPTOR *Made;
static NTSTATUS Create(PCFILTER_DESCRIPTOR *Filter)
{
    Made = (SUBDEVICE_DESCRIPTOR *)&Guids;
    for (int i = 0; i < 10; i++) Guids[i].Data[0] = i + 1;
    return PcCreateSubdeviceDescriptor(&Made, 2, Guids, 1, (KSIDENTIFIER *)&Interface, 3, PortSets, 0, 0, 0, NULL, 1, &PortEventSet, Filter);
}
static int Intact(void) { return PortSets[1].PropertyItem == PortItems && PortItems[2].PropertyId == 3 && PortEvents[1].EventId == 2; }

/* The n-th allocation fails */
static PCFILTER_DESCRIPTOR *Filter;
static int Step;
static int Status(void) { NoMemoryAt = Step; return Create(Filter) == STATUS_INSUFFICIENT_RESOURCES && !Made; }
static int Memory(void)
{
    NoMemoryAt = Step;
    Create(Filter);
    if (Left()) printf("  %d blocks are left\n", Left());
    return !Left() && !Wrong && Intact();
}
static int Complete(void)
{
    if (Create(&Full) != STATUS_SUCCESS || !Made || Wrong) return 0;
    const KSPROPERTY_SET *s = Made->FilterPropertySet;
    return Made->InterfaceCount == 2 && Made->FilterPropertySetCount == 6 && s[0].PropertiesCount == 3 && s[0].PropertyItem[2].PropertyId == 9 && s[1].PropertiesCount == 1 &&
           s[3].PropertiesCount == 2 && s[3].Set->Data[0] == 5 && s[4].Set->Data[0] == 7 && s[5].Set->Data[0] == 8 && Made->EventSetCount == 2 && Made->EventSet[0].EventsCount == 3 &&
           Made->Factory.PinDescriptorCount == 2 && Made->Factory.KsPinDescriptor[0].Interfaces == &Interface && Made->Factory.Instances[1].MaxGlobalInstanceCount == 4 &&
           Made->Topology->TopologyConnectionsCount == 2 && Made->Topology->TopologyConnections[1].ToNodePin == 8 && Made->Topology->TopologyNodesCount == 2 &&
           Made->Topology->TopologyNodes[1].Data[0] == 10 && Made->Topology->TopologyNodesNames[0].Data[0] == 10 && Made->DeviceDescriptor == &Full;
}
static int WrongEvent(void) { FilterEvents[1].Handler = NULL; return Create(&Full) == STATUS_INVALID_PARAMETER && !Made; }
static int WrongEventMemory(void) { FilterEvents[1].Handler = NULL; Create(&Full); return !Left() && !Wrong && Intact(); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    fflush(stdout);
    pid_t Child = fork();
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
static int Allocations(void) { Create(Filter); return Asked; }
static void Steps(const char *What, PCFILTER_DESCRIPTOR *f)
{
    char Name[80];
    int Result = 0, Before;
    Filter = f;
    pid_t Child = fork();
    if (!Child) { Result = Allocations(); _exit(Result <= MAX_BLOCKS ? Result : 0); }
    Result = WaitForCase(Child);
    if (!WIFEXITED(Result) || !WEXITSTATUS(Result))
    {
        printf("the allocations of %s could not be counted\n", What);
        exit(2);
    }
    for (int Check = 0; Check < 2; Check++)
    {
        Before = Failures;
        for (Step = 1; Step <= WEXITSTATUS(Result); Step++)
        {
            snprintf(Name, sizeof(Name), "%s of %s without allocation %d", Check ? "memory" : "status", What, Step);
            Case(Name, Check ? Memory : Status);
        }
        printf("%s of %s: %d cases, %d failures\n", Check ? "memory" : "status", What, WEXITSTATUS(Result), Failures - Before);
    }
}
int main(void)
{
    Case("complete descriptor", Complete);
    Case("status of a descriptor with a wrong event", WrongEvent);
    Case("memory of a descriptor with a wrong event", WrongEventMemory);
    Steps("a full descriptor", &Full);
    Steps("a plain descriptor", &Plain);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

compiler = Path(options.cc)
compiler = shutil.which(str(compiler.with_name(re.sub(r'clang(?!\+)|gcc|^cc', lambda m: {'clang': 'clang++', 'gcc': 'g++', 'cc': 'c++'}[m.group(0)], compiler.name, count=1))))
if not compiler:
    print('skipped: there is no C++ compiler beside ' + options.cc)
    raise SystemExit(77)


def read(name):
    return (options.root / 'drivers/wdm/audio/backpln/portcls' / name).read_text(errors='replace').replace('\r\n', '\n')


source, header = read('undoc.cpp'), read('interfaces.hpp')
types = [re.search(r'(?m)^typedef struct\n\{(?:(?!^\}).)*^\}\s*' + name + r'\b[^;]*;\n', header, re.S).group(0) for name in ('PIN_INSTANCE_INFO', 'KSPIN_FACTORY', 'SUBDEVICE_DESCRIPTOR')]
routines = ['static ' + kind + ' ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0) for kind, name in (
    ('NTSTATUS', 'PcAddEventIdentifier'), ('NTSTATUS', 'PcAddAutomationEvents'), ('VOID', 'PcFreeEventTable'), ('NTSTATUS', 'PcAddToPropertyTable'), ('NTSTATUS', 'PcCreateSubdeviceDescriptor'))]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.cpp', Path(temp) / 'test'
    path.write_text('\n'.join([PREFIX, *types, *routines, MAIN]))
    subprocess.run([compiler, '-std=gnu++14', '-w', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
