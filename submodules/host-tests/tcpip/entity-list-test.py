# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that the TDI entity list holds MAX_TDI_ENTITIES entries and rejects entries beyond it
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
info = (args.root / "drivers/network/tcpip/tcpip/info.c").read_text()
first = info.index("VOID AddEntity(")
entities = info[first:info.index("PVOID GetContext(", first)]
main = (args.root / "drivers/network/tcpip/tcpip/main.c").read_text()
allocation = re.search(r"EntityList = ExAllocatePoolWithTag\(.*?\);", main, re.S).group(0)

fixture = r"""
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t ULONG, UINT;
typedef unsigned char BOOLEAN, KIRQL;
typedef void VOID, *PVOID;
typedef struct { ULONG Lock; } KSPIN_LOCK;
#define TRUE 1
#define FALSE 0
#define NonPagedPool 0
#define TDI_ENTITY_TAG 0
#define MAX_TDI_ENTITIES 4096
#define CL_TL_ENTITY 0x401
#define IF_ENTITY 0x200
typedef struct { ULONG tei_entity, tei_instance; } TDIEntityID;
typedef struct { UINT tei_entity, tei_instance; PVOID context; UINT flags; } TDIEntityInfo;
static TDIEntityInfo *EntityList;
static ULONG EntityCount, EntityMax;
static KSPIN_LOCK EntityListLock;
static int Held;
static void TcpipAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Irql)
{
    (void)Lock;
    assert(!Held);
    Held = 1;
    *Irql = 0;
}
static void TcpipReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Irql)
{
    (void)Lock; (void)Irql;
    assert(Held);
    Held = 0;
}
#define ExAllocatePoolWithTag(t, n, g) malloc(n)
#define MIN_TRACE 0
#define TI_DbgPrint(level, args) ((void)0)
""" + entities + r"""
int main(void)
{
    static int Contexts[MAX_TDI_ENTITIES + 2];
    ULONG Index;

    """ + allocation + r"""
    assert(EntityList != NULL);
    EntityMax = MAX_TDI_ENTITIES;

    for (Index = 0; Index < MAX_TDI_ENTITIES + 2; Index++)
        AddEntity(Index % 2 ? CL_TL_ENTITY : IF_ENTITY, &Contexts[Index], 0);
    assert(EntityCount == MAX_TDI_ENTITIES && !Held);
    assert(EntityList[MAX_TDI_ENTITIES - 1].context == &Contexts[MAX_TDI_ENTITIES - 1]);
    assert(EntityList[MAX_TDI_ENTITIES - 1].tei_instance == MAX_TDI_ENTITIES / 2 - 1);

    RemoveEntityByContext(&Contexts[0]);
    assert(EntityCount == MAX_TDI_ENTITIES - 1);
    AddEntity(IF_ENTITY, &Contexts[MAX_TDI_ENTITIES], 0);
    assert(EntityCount == MAX_TDI_ENTITIES);
    assert(EntityList[MAX_TDI_ENTITIES - 1].context == &Contexts[MAX_TDI_ENTITIES]);
    assert(EntityList[MAX_TDI_ENTITIES - 1].tei_instance == 0);

    free(EntityList);
    puts("entity list holds MAX_TDI_ENTITIES entries and rejects the rest");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "entity-list"
    subprocess.run([args.cc, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-x", "c", "-", "-o", str(exe)], input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
