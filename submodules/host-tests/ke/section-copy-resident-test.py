# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that copying the resident pages of a section leaves out a page that is reclaimed meanwhile
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define _In_
#define _Inout_
#define _Out_
#define TRUE 1
#define FALSE 0
#define PAGE_SHIFT 12
#define PAGE_SIZE 4096
#define PAGES 3
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING_PAGE_IN ((NTSTATUS)0x40000FF2)
#define RtlCopyMemory memcpy
typedef void VOID, *PVOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef uint64_t ULONG64, MI_PTE, *PMI_PTE;
typedef uintptr_t ULONG_PTR;
typedef enum { MiSoftNone, MiSoftDemandZero, MiSoftTransition, MiSoftPageFile, MiSoftPrototype, MiSoftSubsection, MiSoftDecommitted, MiSoftResident } MI_SOFT_KIND;
typedef enum { MiSegmentDataFile, MiSegmentImage } MI_SEGMENT_KIND;
typedef struct { int Pfn; } MI_SYSTEM, *PMI_SYSTEM;
typedef struct { PMI_SYSTEM System; MI_SEGMENT_KIND Kind; int Lock; ULONG64 Size; MI_PTE Proto[PAGES]; } MI_SEGMENT, *PMI_SEGMENT;
#define MiSoftMake(Kind, Protection, Value) (((ULONG64)(Value) << 12) | (Kind))
#define MiSoftKind(p) ((MI_SOFT_KIND)((p) & 7))
#define MiSoftValue(p) ((p) >> 12)
#define MiSoftProtection(p) 0
#define MiSegmentSize(s) ((s)->Size)
#define MI_MUTEX_ACQUIRE(m) (++*(m))
#define MI_MUTEX_RELEASE(m) (--*(m))

/* Frame n + 1 backs page n; frame 0 is never handed out */
static UCHAR Frames[PAGES + 1][PAGE_SIZE];
static int References[PAGES + 1], Bad, LosePage = -1, LoseAtAcquire, LoseAtReactivate;
static MI_PTE FilePte;
static PMI_PTE MiSegmentProtoPresent(PMI_SEGMENT s, ULONG64 Page) { return &s->Proto[Page]; }
static MI_PTE MiSegmentProtoRead(PMI_SEGMENT s, ULONG64 Page) { return s->Proto[Page]; }
static int PageOf(PMI_PTE Proto, MI_SEGMENT *s) { return (int)(Proto - s->Proto); }
static MI_SEGMENT Segment;
/* The frame of an idle page is taken under the lock of the page only */
static void Reclaim(PMI_PTE Proto) { memset(Frames[MiSoftValue(*Proto)], 0xCC, PAGE_SIZE); *Proto = FilePte; LosePage = -1; }
static MI_PTE MiArchPteRead(PMI_PTE Proto)
{
    if (LoseAtAcquire && PageOf(Proto, &Segment) == LosePage) Reclaim(Proto);
    return *Proto;
}
static void Reference(ULONG Frame) { References[Frame]++; }
static BOOLEAN MiPfnShareIncrementIfMapped(int *Db, ULONG Frame, PMI_PTE Proto, MI_PTE Pte) { Reference(Frame); return TRUE; }
static BOOLEAN MiPfnReactivateEx(int *Db, ULONG Frame, ULONG64 Address, PMI_PTE Proto, MI_PTE Old, MI_PTE New)
{
    if (LoseAtReactivate && PageOf(Proto, &Segment) == LosePage) Reclaim(Proto);
    if (*Proto != Old) return FALSE;
    *Proto = New;
    Reference(Frame);
    return TRUE;
}
static NTSTATUS MiSegmentMaterialize(PMI_SEGMENT s, ULONG64 Page, PMI_PTE Proto, ULONG64 x, PULONG Frame) { _exit(4); }
static PVOID MiPfnMapFrame(int *Db, ULONG Frame)
{
    if (Frame == 0 || Frame > PAGES || References[Frame] <= 0) _exit(5);
    return Frames[Frame];
}
static void MiPfnUnmapFrame(int *Db, PVOID Mapping) { }
static void MiSegmentReleasePage(PMI_SEGMENT s, PMI_PTE Proto, ULONG Frame) { if (MiSoftValue(*Proto) != Frame) Bad = 1; References[Frame]--; }
'''

MAIN = r'''
static UCHAR Buffer[PAGES * PAGE_SIZE];
static void Dirty(void) { char Junk[512]; memset(Junk, 0x7F, sizeof(Junk)); __asm__ volatile("" : : "r"(Junk) : "memory"); }
static BOOLEAN Copy(MI_SOFT_KIND a, MI_SOFT_KIND b, MI_SOFT_KIND c, ULONG Length)
{
    static MI_SYSTEM System;
    MI_SOFT_KIND Kind[PAGES] = {a, b, c};
    BOOLEAN Changed;
    ULONG i;
    FilePte = MiSoftMake(MiSoftSubsection, 0, 9);
    Segment.System = &System; Segment.Kind = MiSegmentDataFile; Segment.Size = sizeof(Buffer);
    for (i = 0; i < PAGES; i++)
    {
        Segment.Proto[i] = Kind[i] == MiSoftSubsection ? FilePte : MiSoftMake(Kind[i], 0, i + 1);
        memset(Frames[i + 1], 'a' + i, PAGE_SIZE);
    }
    memset(Buffer, '.', sizeof(Buffer));
    Dirty();
    Changed = MiSegmentCopyResident(&Segment, Buffer, Length);
    for (i = 0; i <= PAGES; i++) if (References[i]) Bad = 1;
    if (Segment.Lock) Bad = 1;
    return Changed;
}
static int Is(ULONG Page, UCHAR Byte)
{
    for (ULONG i = 0; i < PAGE_SIZE; i++) if (Buffer[Page * PAGE_SIZE + i] != Byte) return 0;
    return 1;
}
static int Resident(void) { return Copy(MiSoftResident, MiSoftResident, MiSoftResident, sizeof(Buffer)) && Is(0, 'a') && Is(1, 'b') && Is(2, 'c') && !Bad; }
static int Standby(void) { return Copy(MiSoftResident, MiSoftTransition, MiSoftTransition, sizeof(Buffer)) && Is(0, 'a') && Is(1, 'b') && Is(2, 'c') && !Bad; }
static int NotThere(void) { return Copy(MiSoftResident, MiSoftSubsection, MiSoftResident, sizeof(Buffer)) && Is(0, 'a') && Is(1, '.') && Is(2, 'c') && !Bad; }
static int Short(void) { return Copy(MiSoftResident, MiSoftResident, MiSoftResident, PAGE_SIZE) && Is(0, 'a') && Is(1, '.') && Is(2, '.') && !Bad; }
static int Lost(int Page, int First)
{
    MI_SOFT_KIND Other = First ? MiSoftTransition : MiSoftResident;
    LosePage = Page;
    if (!Copy(Page == 0 ? MiSoftTransition : Other, Page == 1 ? MiSoftTransition : Other, Page == 2 ? MiSoftTransition : Other, sizeof(Buffer))) return 0;
    for (int i = 0; i < PAGES; i++) if (!Is(i, i == Page ? '.' : 'a' + i)) return 0;
    return LosePage == -1 && !Bad;
}
static int LostFirst(void) { LoseAtAcquire = 1; return Lost(0, 0); }
static int LostNext(void) { LoseAtAcquire = 1; return Lost(1, 0); }
static int LostLast(void) { LoseAtAcquire = 1; return Lost(2, 1); }
static int LostTwice(void) { LoseAtReactivate = 1; return Lost(1, 0); }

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
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) _exit(Test() ? 0 : 1);
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFEXITED(Result) && WEXITSTATUS(Result) == 5 ? " (maps a page that it does not hold)" : "");
}
int main(void)
{
    Case("pages in use", Resident);
    Case("idle pages", Standby);
    Case("a page that is not in memory", NotThere);
    Case("fewer bytes than the section has", Short);
    Case("first page reclaimed before it is taken", LostFirst);
    Case("second page reclaimed before it is taken", LostNext);
    Case("last of three idle pages reclaimed before it is taken", LostLast);
    Case("page reclaimed while it is taken", LostTwice);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

section = (options.root / 'ntos/mm/section/section.c').read_text(errors='replace').replace('\r\n', '\n')


def function(result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', section, re.S).group(0)


code = [PREFIX, function('NTSTATUS', 'MiSegmentAcquirePage'), function('BOOLEAN', 'MiSegmentCopyResident'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
