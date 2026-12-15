#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check the sizes and pointers that the drawing services get from their caller
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
folder = pathlib.Path(args.root) / 'subsystems/win/win32k/gdi/ntgdi'

PREFIX = r'''
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define IN
#define OUT
#define VOID void
#define FASTCALL
#define APIENTRY
#define MAXULONG 0xFFFFFFFFU
#define CONST const
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _In_reads_(n)
#define _In_reads_bytes_(n)
#define _Out_writes_bytes_(n)
#define _Out_writes_bytes_opt_(n)
#define DBG_UNREFERENCED_PARAMETER(x) ((void)(x))
#define DPRINT(...) ((void)0)
#define STATUS_SUCCESS 0
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define ERROR_INVALID_HANDLE 6
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_INVALID_PARAMETER 87
#define ERROR_NOACCESS 998
#define EXCEPTION_EXECUTE_HANDLER 1
#define UNICODE_NULL 0
#define UNICODE_STRING_MAX_CHARS 32767
#define PagedPool 1
#define KernelMode 0
#define UserMode 1
#define ExGetPreviousMode() UserMode
#define GRADIENT_FILL_RECT_H 0
#define GRADIENT_FILL_RECT_V 1
#define GRADIENT_FILL_TRIANGLE 2
#define GdiDpToLp 0
#define GdiLpToDp 1
#define XFORM_IDENTITY_ACCEL 4
#define GDITAG_TYPE_EMF 0x5447
#define GDITAG_TYPE_MFP 0x5446
#define GDILoObjType_LO_META_TYPE 0
#define GDI_OBJ_HMGR_PUBLIC 0
#define DEFAULT_CHARSET 1
#define GDI_ERROR 0xFFFFFFFFU
#define HIWORD(x) (((ULONG)(x) >> 16) & 0xFFFF)
#define ObjToGDI(o, t) ((PFONTGDI)(o))
#define OBJ_INHERIT 2
#define OBJ_EXCLUSIVE 0x20
#define OBJ_CASE_INSENSITIVE 0x40
#define OBJ_OPENIF 0x80
#define D3DKMT_MAX_OBJECTS_PER_HANDLE 3
#define RXGK_SHAREOBJECTS_PACKET_V3_SIZE sizeof(RXGK_SHAREOBJECTS_PACKET)
#define RXGK_SHAREOBJECTS_PACKET_VERSION_3 3
#define IOCTL_D3DKMT_SHAREOBJECTS 1
#define TAG_STRING 1
#define TAG_USTR 2
#define TAG_FINF 3
#define TAG_SHAPE 4
#define GDITAG_TEXT 5
#define GDITAG_TEMP 6
#define min(a, b) ((a) < (b) ? (a) : (b))
typedef void *PVOID, *LPVOID, *HANDLE, *HDC, *HFONT, *PSECURITY_DESCRIPTOR;
typedef unsigned char BYTE, *PBYTE;
typedef unsigned short USHORT, WORD, WCHAR, *PWSTR;
typedef const WCHAR *PCWCH, *PCWSTR;
typedef int INT, LONG, BOOL, NTSTATUS;
typedef unsigned int ULONG, DWORD, UINT, FLONG, D3DKMT_HANDLE, *PDWORD;
typedef unsigned long long ULONGLONG;
typedef uintptr_t ULONG_PTR, SIZE_T;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct { LONG x, y; } POINT, *PPOINT, *LPPOINT;
typedef struct { LONG x, y; USHORT Red, Green, Blue, Alpha; } TRIVERTEX, *PTRIVERTEX;
typedef struct { ULONG UpperLeft, LowerRight; } GRADIENT_RECT;
typedef struct { ULONG Vertex1, Vertex2, Vertex3; } GRADIENT_TRIANGLE;
typedef struct { ULONG fsUsb[4], fsCsb[2]; } FONTSIGNATURE, *PFONTSIGNATURE, *LPFONTSIGNATURE;
typedef struct { WORD fract; short value; } FIXED;
typedef struct { FIXED eM11, eM12, eM21, eM22; } MAT2;
typedef struct { UINT X, Y; POINT Origin; short cx, cy; } GLYPHMETRICS, *LPGLYPHMETRICS;
typedef struct { DWORD cbThis, flAccel, cGlyphsSupported, cRanges, Ranges[4]; } GLYPHSET, *PGLYPHSET, *LPGLYPHSET;
typedef struct { int Unused; } DESIGNVECTOR, FONTGDI, *PFONTGDI;
typedef struct { PVOID Font; } TEXTOBJ, *PTEXTOBJ;
typedef struct { struct { ULONG flAccel; } mxWorldToPage; HFONT hlfntNew; } DC_ATTR, *PDC_ATTR;
typedef struct { PDC_ATTR pdcattr; } DC, *PDC;
typedef struct { HANDLE hHmgr; } BASEOBJECT;
typedef struct { ULONG Length; HANDLE RootDirectory; PUNICODE_STRING ObjectName; ULONG Attributes; PVOID SecurityDescriptor, Quality; } OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;
typedef struct
{
    ULONG Size, Version, ObjectCount, ObjectHandles[3], DesiredAccess, ObjectAttributesPresent, Attributes;
    ULONGLONG SecurityDescriptor, RootDirectory, ObjectName, SharedNtHandle;
} RXGK_SHAREOBJECTS_PACKET;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s: %s\n", Title, #c); fflush(stdout); _exit(1); } } while (0)
static const char *Title = "";
static unsigned char *User, *Kernel;
static size_t Page;
static sigjmp_buf Frames[4];
static volatile int Depth;
static void (*Other)(void);
static ULONG LastError;
static int Locks, Texts, NoFont, Cases, Failures;

static void Fault(int Signal)
{
    if (Depth)
        siglongjmp(Frames[--Depth], 1);
    static const char Text[] = "FAIL memory is used that cannot be touched here\n";
    (void)!write(1, Text, sizeof(Text) - 1);
    _exit(1);
}
#define _SEH2_TRY if (!sigsetjmp(Frames[Depth++], 1)) { do
#define _SEH2_EXCEPT(x) while (0); Depth--; } else
#define _SEH2_END
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION
static void ProbeForRead(const void *Address, size_t Length, ULONG Alignment)
{
    if (Length && ((const unsigned char *)Address < User || (const unsigned char *)Address >= Kernel ||
                   Length > (size_t)(Kernel - (const unsigned char *)Address)))
        Fault(0);
}
#define ProbeForWrite(a, l, n) ProbeForRead((a), (l), (n))
static ULONG ReadULongNoFence(const void *Address) { return *(const volatile ULONG *)Address; }
static size_t Room(const void *Address);
static void RtlCopyMemory(void *Target, const void *Source, size_t Length)
{
    void (*Run)(void) = Other;

    if (Room(Target))
        CHECK(Length <= Room(Target));
    Other = NULL;
    if (Run)
        Run();
    for (size_t n = 0; n < Length; n++)
        ((volatile unsigned char *)Target)[n] = ((const volatile unsigned char *)Source)[n];
}
static void RtlZeroMemory(void *Target, size_t Length)
{
    for (size_t n = 0; n < Length; n++)
        ((volatile unsigned char *)Target)[n] = 0;
}

static struct { unsigned char *Start; size_t Length; } Blocks[16];
static int Live, Refuse;
static PVOID ExAllocatePoolWithTag(int Type, SIZE_T Length, ULONG Tag)
{
    if (Refuse || Length > 64 * Page)
        return NULL;
    size_t Room = (Length + Page - 1) / Page * Page;
    unsigned char *Area = mmap(NULL, Room + Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    CHECK(Area != MAP_FAILED);
    CHECK(!mprotect(Area + Room, Page, PROT_NONE));
    memset(Area, 0xA5, Room);
    for (int n = 0; n < 16; n++)
        if (!Blocks[n].Start)
        {
            Blocks[n].Start = Area + ((Room - Length) & ~(size_t)7);
            Blocks[n].Length = Length;
            Live++;
            return Blocks[n].Start;
        }
    _exit(1);
}
static PVOID ExAllocatePoolZero(int Type, SIZE_T Length, ULONG Tag)
{
    PVOID Block = ExAllocatePoolWithTag(Type, Length, Tag);
    if (Block)
        memset(Block, 0, Length);
    return Block;
}
static void ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    for (int n = 0; n < 16; n++)
        if (Block && Blocks[n].Start == Block)
        {
            Blocks[n].Start = NULL;
            Live--;
            return;
        }
    CHECK(!"a block is freed that was not allocated");
}
static size_t Room(const void *Address)
{
    for (int n = 0; n < 16; n++)
        if (Blocks[n].Start && (const unsigned char *)Address >= Blocks[n].Start && (const unsigned char *)Address <= Blocks[n].Start + Blocks[n].Length)
            return Blocks[n].Start + Blocks[n].Length - (const unsigned char *)Address;
    return 0;
}
static void EngSetLastError(ULONG Error) { LastError = Error; }
static void SetLastNtError(NTSTATUS Status) { LastError = Status == STATUS_ACCESS_VIOLATION ? ERROR_NOACCESS : ERROR_NOT_ENOUGH_MEMORY; }
static DC_ATTR Attributes;
static DC Device = { &Attributes };
static PDC DC_LockDc(HDC Handle)
{
    void (*Run)(void) = Other;
    Other = NULL;
    if (Run)
        Run();
    if (Handle)
        Locks++;
    return Handle ? &Device : NULL;
}
static void DC_UnlockDc(PDC Object) { Locks--; }
static TEXTOBJ Text;
static PTEXTOBJ RealizeFontInit(HFONT Font) { if (NoFont) return NULL; Texts++; return &Text; }
static void TEXTOBJ_UnlockText(PTEXTOBJ Object) { CHECK(Object == &Text); Texts--; }

static int Called;
static BOOL GreGradientFill(HDC Handle, PTRIVERTEX Vertex, ULONG Vertices, PVOID Mesh, ULONG Meshes, ULONG Mode)
{
    Called++;
    CHECK((ULONGLONG)Vertices * sizeof(TRIVERTEX) <= Room(Vertex));
    CHECK((ULONGLONG)Meshes * (Mode == GRADIENT_FILL_TRIANGLE ? sizeof(GRADIENT_TRIANGLE) : sizeof(GRADIENT_RECT)) <= Room(Mesh));
    CHECK((PVOID)(Vertex + Vertices) <= Mesh);
    return TRUE;
}
static BOOL Transform(PDC Object, PPOINT Points, UINT Count)
{
    Called++;
    CHECK((ULONGLONG)Count * sizeof(POINT) <= Room(Points));
    for (UINT n = 0; n < Count; n++)
        Points[n].x++;
    return TRUE;
}
#define IntTransformPointsCompatible(d, p, c, b) FALSE
#define DC_pmxDeviceToWorld(d) (d)
#define DC_pmxWorldToDevice(d) (d)
#define DC_vUpdateWorldToDevice(d) ((void)0)
#define INTERNAL_APPLY_MATRIX_EX(m, p, c, b) Transform((m), (p), (c))
#define INTERNAL_APPLY_MATRIX(m, p, c) Transform((m), (p), (c))
#define INTERNAL_LPTODP(d, p, c) Transform((d), (p), (c))
static PVOID GDIOBJ_AllocObjWithHandle(ULONG Type, ULONG Length) { return ExAllocatePoolZero(PagedPool, Length, 0); }
static void GDIOBJ_vSetObjectOwner(BASEOBJECT *Object, ULONG Owner) { Object->hHmgr = (HANDLE)77; }
static void GDIOBJ_vUnlockObject(BASEOBJECT *Object) { }
static void GDIOBJ_vDeleteObject(BASEOBJECT *Object) { ExFreePoolWithTag(Object, 0); }
static ULONG ftGdiGetTextCharsetInfo(PDC Object, PFONTSIGNATURE Signature, DWORD Flags) { if (Signature) memset(Signature, 7, sizeof(*Signature)); return 5 << 16; }
static DWORD ftGetFontUnicodeRanges(PFONTGDI Font, PGLYPHSET Set) { if (Set) memset(Set, 3, sizeof(*Set)); return sizeof(GLYPHSET); }
static MAT2 Matrix;
static ULONG ftGdiGetGlyphOutline(PDC Object, WCHAR Char, UINT Format, LPGLYPHMETRICS Metrics, ULONG Length, PVOID Buffer, const MAT2 *pmat2, BOOL Ignore)
{
    Called++;
    if (pmat2)
        Matrix = *pmat2;
    if (Metrics)
        memset(Metrics, 2, sizeof(*Metrics));
    return 1;
}
static PVOID PsGetCurrentProcess(void) { return NULL; }
static ULONG PsGetProcessMitigationPolicyFlags(PVOID Process, ULONG Policy) { return 0; }
static BOOL IntIsSystemFontPath(PCUNICODE_STRING Name) { return TRUE; }
static INT CountNames(PCUNICODE_STRING Name, DWORD Files)
{
    size_t At = 0, Last = Name->MaximumLength / sizeof(WCHAR);
    Called++;
    CHECK(Name->MaximumLength <= Room(Name->Buffer));
    for (DWORD n = 0; n < Files; n++)
    {
        CHECK(At < Last);
        while (At < Last && Name->Buffer[At])
            At++;
        CHECK(At < Last);
        At++;
    }
    return Files;
}
static INT IntGdiAddFontResourceEx(PCUNICODE_STRING Name, DWORD Files, DWORD Characteristics, DWORD Flags) { return CountNames(Name, Files); }
static BOOL IntGdiRemoveFontResource(PCUNICODE_STRING Name, DWORD Files, DWORD Flags) { return CountNames(Name, Files); }
static BOOL IntGdiGetFontResourceInfo(PUNICODE_STRING Name, PVOID Buffer, DWORD *Bytes, DWORD Type)
{
    Called++;
    CHECK(Name->Length <= Room(Name->Buffer));
    if (Buffer)
        CHECK(*Bytes <= Room(Buffer));
    if (Buffer && *Bytes >= 12)
        memset(Buffer, 0x11, 12);
    *Bytes = 12;
    return TRUE;
}
static NTSTATUS ProbeAndCaptureUnicodeString(PUNICODE_STRING Target, int Mode, PUNICODE_STRING Source) { *Target = *Source; return STATUS_SUCCESS; }
static void ReleaseCapturedUnicodeString(PUNICODE_STRING String, int Mode) { }
static NTSTATUS SeCaptureSecurityDescriptor(PVOID Source, int Mode, int Pool, BOOL Capture, PSECURITY_DESCRIPTOR *Target) { return STATUS_SUCCESS; }
static void SeReleaseSecurityDescriptor(PVOID Descriptor, int Mode, BOOL Captured) { }
static void ZwClose(HANDLE Handle) { }
static NTSTATUS WddmBridgeSendIoctlWithInformation(ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, ULONG_PTR *Information)
{
    RXGK_SHAREOBJECTS_PACKET *Packet = Output;
    Called++;
    CHECK(Packet->ObjectCount == 2 && Packet->ObjectHandles[0] == 10 && Packet->ObjectHandles[1] == 11);
    Packet->SharedNtHandle = 0x55;
    *Information = sizeof(*Packet);
    return STATUS_SUCCESS;
}
'''

DRIVER = r'''
#define HDC_GOOD ((HDC)1)
static void Protect(void) { CHECK(!mprotect(User, Page, PROT_NONE)); }
static void CheckKernel(void) { for (size_t n = 0; n < Page; n++) CHECK(Kernel[n] == 0xEE); }

static BOOL Gradient(ULONG Vertices, ULONG Meshes, ULONG Mode) { return NtGdiGradientFill(HDC_GOOD, (PTRIVERTEX)User, Vertices, User + 2000, Meshes, Mode); }
static void GradientGood(void) { CHECK(Gradient(4, 2, GRADIENT_FILL_RECT_H) && Gradient(3, 1, GRADIENT_FILL_TRIANGLE) && Called == 2); }
static void GradientVertices(void) { CHECK(!Gradient(0x10000001, 1, GRADIENT_FILL_RECT_H) && !Called); }
static void GradientRectangles(void) { CHECK(!Gradient(2, 0x20000001, GRADIENT_FILL_RECT_V) && !Called); }
static void GradientTriangles(void) { CHECK(!Gradient(3, 0x15555556, GRADIENT_FILL_TRIANGLE) && !Called); }
static void GradientFreed(void) { Protect(); CHECK(!Gradient(4, 2, GRADIENT_FILL_RECT_H) && !Called); }

static void PointsGood(void) { PPOINT Point = (PPOINT)User; memset(User, 0, Page); CHECK(NtGdiTransformPoints(HDC_GOOD, Point, Point + 10, 5, GdiLpToDp)); CHECK(Point[10].x == 1 && Point[14].x == 1 && Point[15].x == 0); }
static void PointsMany(void) { CHECK(!NtGdiTransformPoints(HDC_GOOD, (PPOINT)User, (PPOINT)User, 0x20000001, GdiLpToDp) && !Called); }
static void PointsManyBack(void) { CHECK(!NtGdiTransformPoints(HDC_GOOD, (PPOINT)User, (PPOINT)User, 0x60000001, GdiDpToLp) && !Called); }
static void PointsFreed(void) { Protect(); NtGdiTransformPoints(HDC_GOOD, (PPOINT)User, (PPOINT)User, 5, GdiLpToDp); CHECK(!Called); }

static void MetaGood(void) { PMETATYPEOBJ Object; memset(User, 4, 100); CHECK(NtGdiCreateServerMetaFile(GDITAG_TYPE_EMF, 100, User, 1, 2, 3) == (HANDLE)77 && Live == 1); Object = (PMETATYPEOBJ)Blocks[0].Start; CHECK(Object->cjData == 100 && ((BYTE *)Object->pjData)[99] == 4); ExFreePoolWithTag(Object, 0); }
static void MetaMany(void)
{
    Kernel = (unsigned char *)UINTPTR_MAX;
    NtGdiCreateServerMetaFile(GDITAG_TYPE_EMF, MAXULONG, User, 1, 2, 3);
}

static void CharsetGood(void) { PFONTSIGNATURE Data = (PFONTSIGNATURE)User; CHECK(NtGdiGetTextCharsetInfo(HDC_GOOD, Data, 0) == 5); CHECK(Data->fsUsb[0] == 0x07070707); }
static void CharsetNone(void) { CHECK(NtGdiGetTextCharsetInfo(HDC_GOOD, NULL, 0) == 5); }
static void CharsetFreed(void) { Protect(); CHECK(NtGdiGetTextCharsetInfo(HDC_GOOD, (PFONTSIGNATURE)User, 0) == DEFAULT_CHARSET); CHECK(LastError == ERROR_NOACCESS); }

static const WCHAR Two[] = { 'a', 0, 'b', 0 }, One[] = { 'a', 'b', 'c', 0 }, Open[] = { 'a', 0, 'b', 'c' };
static void JoinNames(void) { ((PWSTR)User)[1] = 'x'; }
static INT Fonts(int Remove, const WCHAR *Names, ULONG Files) { memcpy(User, Names, 8); return Remove ? NtGdiRemoveFontResourceW((PCWCH)User, 4, Files, 0, 0, NULL) : NtGdiAddFontResourceW((PCWCH)User, 4, Files, 0, 0, NULL); }
#define FONTS(Name, Remove) \
static void Name##Good(void) { CHECK(Fonts(Remove, Two, 2) == 2 && Fonts(Remove, One, 1) == 1); } \
static void Name##Few(void) { CHECK(!Fonts(Remove, One, 2) && !Called); } \
static void Name##Open(void) { CHECK(!Fonts(Remove, Open, 1) && !Called); } \
static void Name##Change(void) { Other = JoinNames; Fonts(Remove, Two, 2); } \
static void Name##Freed(void) { Protect(); CHECK(!(Remove ? NtGdiRemoveFontResourceW((PCWCH)User, 4, 1, 0, 0, NULL) : NtGdiAddFontResourceW((PCWCH)User, 4, 1, 0, 0, NULL)) && !Called); }
FONTS(Add, 0)
FONTS(Remove, 1)

static void RangesGood(void) { CHECK(NtGdiGetFontUnicodeRanges(HDC_GOOD, (LPGLYPHSET)User) == sizeof(GLYPHSET)); CHECK(User[0] == 3); }
static void RangesNoFont(void) { NoFont = 1; CHECK(NtGdiGetFontUnicodeRanges(HDC_GOOD, (LPGLYPHSET)User) == 0); CHECK(LastError == ERROR_INVALID_HANDLE); }
static void RangesNoMemory(void) { Refuse = 1; CHECK(NtGdiGetFontUnicodeRanges(HDC_GOOD, (LPGLYPHSET)User) == 0); }

static ULONG Outline(const MAT2 *Mat) { return NtGdiGetGlyphOutline(HDC_GOOD, 'a', 0, (LPGLYPHMETRICS)(Kernel - 64), 0, NULL, Mat, FALSE); }
static void OutlineGood(void) { memset(User, 6, sizeof(MAT2)); CHECK(Outline((MAT2 *)User) == 1 && Called && !memcmp(&Matrix, User, sizeof(Matrix))); }
static void OutlineNone(void) { CHECK(Outline(NULL) == 1 && Called); }
static void OutlineFreed(void) { Protect(); CHECK(Outline((MAT2 *)User) == GDI_ERROR && !Called && LastError == ERROR_NOACCESS); }
static void OutlineFreedLater(void) { memset(User, 6, sizeof(MAT2)); Other = Protect; Outline((MAT2 *)User); CHECK(Called && Matrix.eM11.fract == 0x0606); }
static void OutlineKernel(void) { CHECK(Outline((MAT2 *)Kernel) == GDI_ERROR && !Called && LastError == ERROR_NOACCESS); }

static BOOL Info(ULONG Chars, UINT Given, ULONG Bytes, PVOID Buffer) { *(ULONG *)User = Bytes; return NtGdiGetFontResourceInfoInternalW((PCWCH)(User + 100), Chars, 1, Given, (PDWORD)User, Buffer, 0); }
static void InfoGood(void) { memset(User, 0x77, Page); CHECK(Info(5, 20, 20, User + 500)); CHECK(*(ULONG *)User == 12 && User[500] == 0x11 && User[511] == 0x11 && User[512] == 0x77); }
static void InfoSize(void) { CHECK(Info(5, 0, 0, NULL) && *(ULONG *)User == 12); }
static void InfoNoName(void) { CHECK(!Info(0, 20, 20, User + 500) && !Called); }
static void InfoLongName(void) { CHECK(!Info(0x80000000, 20, 20, User + 500) && !Called); }
static void InfoKernel(void) { Info(5, 0, 20, Kernel + 100); CheckKernel(); }
static void InfoShort(void) { memset(User, 0x77, Page); Info(5, 8, 8, User + 500); for (int n = 500; n < 508; n++) CHECK(User[n] != 0xA5); }
static void InfoNoMemory(void) { CHECK(!Info(5, 0x7FFFFFFF, 0x7FFFFFFF, NULL)); }

static NTSTATUS Share(PVOID Handles, PVOID Data, PVOID Result) { return NtGdiDdDDIShareObjects(2, Handles, Data, 1, Result); }
static void NewShare(void) { ULONG *Handle = (ULONG *)User; POBJECT_ATTRIBUTES Data = (POBJECT_ATTRIBUTES)(User + 64); Handle[0] = 10; Handle[1] = 11; memset(Data, 0, sizeof(*Data)); Data->Length = sizeof(*Data); }
static void ShareGood(void) { NewShare(); CHECK(Share(User, User + 64, User + 256) == STATUS_SUCCESS); CHECK(*(HANDLE *)(User + 256) == (HANDLE)0x55); }
static void ShareResult(void) { NewShare(); NTSTATUS Status = Share(User, User + 64, Kernel + 64); CheckKernel(); CHECK(Status == STATUS_ACCESS_VIOLATION && !Called); }
static void ShareHandles(void) { NewShare(); CHECK(Share(Kernel, User + 64, User + 256) == STATUS_ACCESS_VIOLATION && !Called); }
static void ShareData(void) { NewShare(); CHECK(Share(User, Kernel, User + 256) == STATUS_ACCESS_VIOLATION && !Called); }
static void ShareFreed(void) { Protect(); CHECK(Share(User, User + 64, User + 256) == STATUS_ACCESS_VIOLATION && !Called); }

static void Run(const char *Name, void (*Case)(void))
{
    pid_t Child = fork();
    int Status;

    Cases++;
    if (!Child)
    {
        Title = Name;
        Case();
        CHECK(!Locks && !Texts);
        CHECK(!Live);
        _exit(0);
    }
    if (Child < 0 || waitpid(Child, &Status, 0) != Child)
    {
        printf("the case %s could not run\n", Name);
        exit(2);
    }
    if (!WIFEXITED(Status) || WEXITSTATUS(Status))
    {
        printf("FAIL %s\n", Name);
        Failures++;
    }
}

int main(void)
{
    Page = sysconf(_SC_PAGESIZE);
    User = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (User == MAP_FAILED)
        return 2;
    Kernel = User + Page;
    memset(Kernel, 0xEE, Page);
    signal(SIGSEGV, Fault);
    signal(SIGBUS, Fault);
    setvbuf(stdout, NULL, _IONBF, 0);
CASES
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

CASES = '''gradient fill: good|GradientGood
gradient fill: too many vertices|GradientVertices
gradient fill: too many rectangles|GradientRectangles
gradient fill: too many triangles|GradientTriangles
gradient fill: freed|GradientFreed
points: good|PointsGood
points: too many|PointsMany
points: too many, back|PointsManyBack
points: freed|PointsFreed
metafile: good|MetaGood
metafile: too large|MetaMany
charset: good|CharsetGood
charset: no signature|CharsetNone
charset: freed|CharsetFreed
add font: good|AddGood
add font: too few names|AddFew
add font: no end|AddOpen
add font: names change|AddChange
add font: freed|AddFreed
remove font: good|RemoveGood
remove font: too few names|RemoveFew
remove font: no end|RemoveOpen
remove font: names change|RemoveChange
remove font: freed|RemoveFreed
ranges: good|RangesGood
ranges: no font|RangesNoFont
ranges: no memory|RangesNoMemory
outline: good|OutlineGood
outline: no matrix|OutlineNone
outline: matrix freed|OutlineFreed
outline: matrix freed during the call|OutlineFreedLater
outline: matrix in the kernel|OutlineKernel
font info: good|InfoGood
font info: size only|InfoSize
font info: empty name|InfoNoName
font info: name too long|InfoLongName
font info: buffer in the kernel|InfoKernel
font info: short buffer|InfoShort
font info: no memory|InfoNoMemory
share: good|ShareGood
share: result in the kernel|ShareResult
share: handles in the kernel|ShareHandles
share: attributes in the kernel|ShareData
share: freed|ShareFreed'''

ROUTINES = (('metafile.c', 'NtGdiCreateServerMetaFile'), ('fillshap.c', 'NtGdiGradientFill'), ('coord.c', 'NtGdiTransformPoints'),
            ('text.c', 'NtGdiGetTextCharsetInfo'), ('font.c', 'IntCheckFontPathNames'), ('font.c', 'NtGdiAddFontResourceW'),
            ('font.c', 'NtGdiRemoveFontResourceW'), ('font.c', 'NtGdiGetFontUnicodeRanges'), ('font.c', 'NtGdiGetGlyphOutline'),
            ('font.c', 'NtGdiGetFontResourceInfoInternalW'), ('d3dkmt.c', 'NtGdiDdDDIShareObjects'))


def extract(name, pattern):
    found = re.search(pattern, (folder / name).read_text(encoding='latin-1'))
    if found is None:
        raise SystemExit(f'{name}: {pattern} not found')
    return found.group(0)


text = PREFIX + extract('metafile.c', r'(?ms)^typedef struct _METATYPEOBJ.*?;\s*\n(?=\s*\n)')
for source, name in ROUTINES:
    text += extract(source, r'(?ms)^(?:static )?\w+\n(?:\w+\n)?' + name + r'\(.*?^\}\n')
cases = ''.join('    Run("%s", %s);\n' % tuple(line.split('|')) for line in CASES.split('\n'))
text += DRIVER.replace('CASES\n', cases, 1)

with tempfile.TemporaryDirectory(prefix='gdi-caller-data-') as work:
    work = pathlib.Path(work)
    (work / 'test.c').write_text(text, encoding='latin-1')
    subprocess.run([args.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    str(work / 'test.c'), '-o', str(work / 'test')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
