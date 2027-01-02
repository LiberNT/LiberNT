/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The font engine realizes and measures a font through the DC lock it already holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/dc.c"
#include "subsystems/win/win32k/win32kfull/font/fontp.h"
#include "subsystems/win/win32k/win32kfull/font/font.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "session.h"

W32K_DECLARE_SESSION_PART(W32kFontKeySession);
W32K_DECLARE_SESSION_PART(W32kFontRenderSession);
W32K_DECLARE_SESSION_PART(W32kFontDefaultSession);
W32K_DECLARE_SESSION_PART(W32kFontSubstSession);
W32K_DECLARE_SESSION_PART(W32kFontFamilySession);
W32K_DECLARE_SESSION_PART(W32kFontLinkSession);
W32K_DECLARE_SESSION_PART(W32kFontHandleSession);
W32K_DECLARE_SESSION_PART(W32kFontCacheSession);
W32K_DECLARE_SESSION_PART(W32kFontCookieSession);
W32K_DECLARE_SESSION_PART(W32kFontLoadSession);
W32K_DECLARE_SESSION_PART(W32kUmfdSession);

static const PCW32K_SESSION_PART HostFullParts[] =
{
    &W32kFontKeySessionPart,
    &W32kFontRenderSessionPart,
    &W32kFontDefaultSessionPart,
    &W32kFontSubstSessionPart,
    &W32kFontFamilySessionPart,
    &W32kFontLinkSessionPart,
    &W32kFontHandleSessionPart,
    &W32kFontCacheSessionPart,
    &W32kFontCookieSessionPart,
    &W32kFontLoadSessionPart,
    &W32kUmfdSessionPart,
};

#define FAKE_DC_HANDLE ((HANDLE)(ULONG_PTR)0x00010040)
#define FAKE_FONT_HANDLE ((HANDLE)(ULONG_PTR)0x000A0050)

NTSTATUS W32kFontInitialize(VOID);
int add_gdi_face( const WCHAR *family_name, const WCHAR *second_name,
                  const WCHAR *style, const WCHAR *fullname, const WCHAR *file,
                  void *data_ptr, SIZE_T data_size, UINT index, FONTSIGNATURE fs,
                  DWORD ntmflags, DWORD weight, DWORD version, DWORD flags,
                  const struct bitmap_font_size *size );

static PW32K_GDI_OBJECT FakeObject;
static W32K_GDI_OBJECT StockObjects[STOCK_LAST + 2];
static ULONG NestedLocks;
static ULONG Locks;

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    PW32K_GDI_OBJECT Object = calloc(1, Size);

    (VOID)Flags;
    HOST_CHECK(FakeObject == NULL);
    Object->Handle = (HANDLE)((ULONG_PTR)FAKE_DC_HANDLE | ((ULONG_PTR)Type << 16));
    Object->References = 1;
    FakeObject = Object;
    *Handle = Object->Handle;
    return Object;
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    (VOID)Type;
    if (FakeObject == NULL || Handle != FakeObject->Handle)
        return NULL;
    FakeObject->References++;
    return FakeObject;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;

    if (Header >= &StockObjects[0] && Header < &StockObjects[RTL_NUMBER_OF(StockObjects)])
        return;
    HOST_CHECK(Header == FakeObject);
    HOST_CHECK(Header->References > 0);
    Header->References--;
}

VOID NTAPI W32kSelectGdiObject(PVOID Object)
{
    HOST_CHECK(InterlockedIncrement(&((PW32K_GDI_OBJECT)Object)->Selections) > 0);
}

VOID NTAPI W32kUnselectGdiObject(PVOID Object)
{
    HOST_CHECK(InterlockedDecrement(&((PW32K_GDI_OBJECT)Object)->Selections) >= 0);
    W32kDereferenceGdiObject(Object);
}

PVOID NTAPI W32kGetStockGdiObject(ULONG Index)
{
    return Index < RTL_NUMBER_OF(StockObjects) ? &StockObjects[Index] : NULL;
}

VOID FASTCALL ExAcquirePushLockExclusiveEx(PULONG_PTR Lock, ULONG Flags)
{
    (VOID)Flags;
    if (*Lock != 0)
        NestedLocks++;
    *Lock = *Lock + 1;
    Locks++;
}

VOID FASTCALL ExReleasePushLockExclusiveEx(PULONG_PTR Lock, ULONG Flags)
{
    (VOID)Flags;
    HOST_CHECK(*Lock != 0);
    *Lock = *Lock - 1;
}

PVOID W32kReferenceStock(ULONG Index)
{
    HOST_CHECK(Index < RTL_NUMBER_OF(StockObjects));
    return &StockObjects[Index];
}

VOID NTAPI W32kRgnInitialize(PW32K_RGN Rgn)
{
    memset(Rgn, 0, sizeof(*Rgn));
    Rgn->Capacity = 1;
    Rgn->Rects = &Rgn->Inline;
}

VOID NTAPI W32kRgnFree(PW32K_RGN Rgn) { (VOID)Rgn; }

VOID NTAPI W32kRgnSetRect(PW32K_RGN Rgn, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    W32kRgnInitialize(Rgn);
    if (Left >= Right || Top >= Bottom)
        return;
    Rgn->Count = 1;
    Rgn->Extents.left = Left;
    Rgn->Extents.top = Top;
    Rgn->Extents.right = Right;
    Rgn->Extents.bottom = Bottom;
    Rgn->Inline = Rgn->Extents;
}

PW32K_GDI_FONT W32kReferenceFont(HFONT Handle)
{
    (VOID)Handle;
    return NULL;
}

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return KernelMode; }

NTSTATUS NTAPI ZwQueryFullAttributesFile(POBJECT_ATTRIBUTES Attributes,
                                         FILE_NETWORK_OPEN_INFORMATION *Information)
{
    (VOID)Attributes;
    memset(Information, 0, sizeof(*Information));
    Information->EndOfFile.QuadPart = 1;
    return STATUS_SUCCESS;
}
VOID NTAPI W32kSetLastError(ULONG Error) { (VOID)Error; }
VOID W32kCompositionSurfaceDrawn(SURFOBJ *Surface, const RECTL *Drawn) { (VOID)Surface; (VOID)Drawn; }
VOID W32kResetDcBounds(PRECT Bounds) { RtlZeroMemory(Bounds, sizeof(*Bounds)); }

static PW32K_DC CreateDisplayDc(HDC *Handle)
{
    PW32K_DC Dc;

    FakeObject = NULL;
    Dc = W32kCreateDc(W32kDcDisplay, NULL, 0, TRUE, Handle);
    HOST_CHECK(Dc != NULL);
    return Dc;
}

static VOID TestRealizeHoldsOneLock(VOID)
{
    PW32K_DC Object;
    HDC Handle;
    PVOID Dc;

    StockObjects[SYSTEM_FONT].Handle = FAKE_FONT_HANDLE;
    Object = CreateDisplayDc(&Handle);
    HOST_CHECK(Object->Font == (PW32K_GDI_FONT)&StockObjects[SYSTEM_FONT]);
    HOST_CHECK(Object->FontState.RealizedFor == NULL);
    NestedLocks = 0;
    Locks = 0;
    Dc = get_dc_ptr(Handle);
    HOST_CHECK(Dc != NULL);
    HOST_CHECK_MSG(NestedLocks == 0, "realizing the DC font locked the DC %lu more times while holding it",
                   (unsigned long)NestedLocks);
    HOST_CHECK(Object->Lock == 1);
    release_dc_ptr(Dc);
    HOST_CHECK(Object->Lock == 0);
    HOST_CHECK(FakeObject->References == 1);
}

static VOID TestNestedEntryReusesDc(VOID)
{
    PW32K_DC Object;
    HDC Handle;
    PVOID Outer, Inner;

    free(FakeObject);
    Object = CreateDisplayDc(&Handle);
    NestedLocks = 0;
    Locks = 0;
    Outer = get_dc_ptr(Handle);
    HOST_CHECK(Outer != NULL);
    HOST_CHECK(Object->FontState.Owner == KeGetCurrentThread());
    Inner = get_dc_ptr(Handle);
    HOST_CHECK_MSG(Inner == Outer, "a nested engine entry on the thread holding the DC got another engine DC");
    HOST_CHECK_MSG(NestedLocks == 0, "a nested engine entry locked the DC %lu more times while holding it",
                   (unsigned long)NestedLocks);
    HOST_CHECK(Locks == 1);
    HOST_CHECK(Object->Lock == 1);
    release_dc_ptr(Inner);
    HOST_CHECK(Object->Lock == 1);
    HOST_CHECK(Object->FontState.Owner == KeGetCurrentThread());
    release_dc_ptr(Outer);
    HOST_CHECK(Object->Lock == 0);
    HOST_CHECK(Object->FontState.Owner == NULL);
    HOST_CHECK(Object->FontState.Engine == NULL);
    HOST_CHECK(Object->FontState.Nesting == 0);
    HOST_CHECK(FakeObject->References == 1);
}


static LONG AddFaceFailAfter;
static BOOL AddFaceUseUncPath;

static int AddFaceForTest(void)
{
    static const WCHAR Family[] = {'O','o','m','T','e','s','t',0};
    static const WCHAR Style[] = {'R','e','g','u','l','a','r',0};
    static const WCHAR FullName[] = {'O','o','m','T','e','s','t',' ','R','e','g','u','l','a','r',0};
    static const WCHAR DriveFile[] = {'C',':','\\','o','o','m','.','t','t','f',0};
    static const WCHAR UncFile[] = {'\\','o','o','m','.','t','t','f',0};
    const WCHAR *File = AddFaceUseUncPath ? UncFile : DriveFile;
    FONTSIGNATURE fs;
    int Result;

    memset(&fs, 0, sizeof(fs));
    W32kFontLock(&font_lock);
    Result = add_gdi_face(Family, NULL, Style, FullName, File, NULL, 0, 0, fs,
                          0, FW_REGULAR, 0, ADDFONT_ADD_RESOURCE, NULL);
    W32kFontUnlock(&font_lock);
    return Result;
}

static int ExerciseAddFaceFailure(void)
{
    HostPoolFailAfter = AddFaceFailAfter;
    return AddFaceForTest() == 0 ? 0 : 2;
}

static int ExerciseAddFaceSuccess(void)
{
    HostPoolFailAfter = -1;
    return AddFaceForTest() == 1 ? 0 : 2;
}

static int RunFontChild(int (*Func)(void))
{
    pid_t Pid = fork();
    int Status;

    if (Pid == 0)
        _exit(Func());
    if (Pid < 0 || waitpid(Pid, &Status, 0) != Pid)
        return -1;
    if (WIFEXITED(Status) && WEXITSTATUS(Status) == 0)
        return 0;
    return 1;
}

static char FontDataByte;
static LONG FontAllocFailure;
static LONG CreateFontFailure;
static LONG SelectFontFailure;

static int ExerciseAllocGdiFontFailure(void)
{
    HostPoolFailAfter = FontAllocFailure;
    return alloc_gdi_font(NULL, &FontDataByte, 1, NULL) == NULL ? 0 : 2;
}

static int ExerciseAllocGdiFontSuccess(void)
{
    struct gdi_font *font;

    HostPoolFailAfter = -1;
    font = alloc_gdi_font(NULL, &FontDataByte, 1, NULL);
    if (font == NULL)
        return 2;
    free_gdi_font(font);
    return 0;
}

static VOID InitFontFaceForCreate(struct gdi_font_family *Family, struct gdi_font_face *Face,
                                  WCHAR *FamilyName, WCHAR *StyleName, WCHAR *FullName, LOGFONTW *Lf)
{
    static const WCHAR FamilyText[] = {'O','o','m','T','e','s','t',0};
    static const WCHAR StyleText[] = {'R','e','g','u','l','a','r',0};
    static const WCHAR FullText[] = {'O','o','m','T','e','s','t',' ','R','e','g','u','l','a','r',0};

    memcpy(FamilyName, FamilyText, sizeof(FamilyText));
    memcpy(StyleName, StyleText, sizeof(StyleText));
    memcpy(FullName, FullText, sizeof(FullText));
    memset(Family, 0, sizeof(*Family));
    memset(Face, 0, sizeof(*Face));
    memset(Lf, 0, sizeof(*Lf));
    memcpy(Family->family_name, FamilyText, sizeof(FamilyText));
    Face->family = Family;
    Face->style_name = StyleName;
    Face->full_name = FullName;
    Face->data_ptr = &FontDataByte;
    Face->data_size = 1;
    memcpy(Lf->lfFaceName, FamilyText, sizeof(FamilyText));
    Lf->lfHeight = 12;
    Lf->lfCharSet = DEFAULT_CHARSET;
}

static int ExerciseCreateGdiFontFailure(void)
{
    struct gdi_font_family family;
    struct gdi_font_face face;
    WCHAR family_name[LF_FACESIZE], style_name[LF_FACESIZE], full_name[LF_FACESIZE];
    LOGFONTW lf;
    struct gdi_font *font;

    InitFontFaceForCreate(&family, &face, family_name, style_name, full_name, &lf);
    HostPoolFailAfter = CreateFontFailure;
    font = create_gdi_font(&face, NULL, &lf);
    return font == NULL ? 0 : 2;
}

static int ExerciseCreateGdiFontSuccess(void)
{
    struct gdi_font_family family;
    struct gdi_font_face face;
    WCHAR family_name[LF_FACESIZE], style_name[LF_FACESIZE], full_name[LF_FACESIZE];
    LOGFONTW lf;
    struct gdi_font *font;

    InitFontFaceForCreate(&family, &face, family_name, style_name, full_name, &lf);
    HostPoolFailAfter = -1;
    font = create_gdi_font(&face, NULL, &lf);
    if (font == NULL)
        return 2;
    if (font->otm.otmpFamilyName == NULL || font->otm.otmpStyleName == NULL || font->otm.otmpFaceName == NULL)
        return 3;
    free_gdi_font(font);
    return 0;
}

static int ExerciseSelectFontFailure(void)
{
    static const WCHAR FamilyText[] = {'O','o','m','T','e','s','t',0};
    LOGFONTW lf;
    FMAT2 matrix;
    struct gdi_font *font;

    if (AddFaceForTest() != 1)
        return 3;
    memset(&lf, 0, sizeof(lf));
    memset(&matrix, 0, sizeof(matrix));
    memcpy(lf.lfFaceName, FamilyText, sizeof(FamilyText));
    lf.lfHeight = 12;
    lf.lfCharSet = DEFAULT_CHARSET;
    matrix.eM11 = matrix.eM22 = 1.0f;
    HostPoolFailAfter = SelectFontFailure;
    W32kFontLock(&font_lock);
    font = select_font(&lf, matrix, FALSE);
    W32kFontUnlock(&font_lock);
    return font == NULL ? 0 : 2;
}

static int ExerciseFontHandleExhaustion(void)
{
    struct gdi_font *font;

    next_free = NULL;
    next_unused = font_handles + MAX_FONT_HANDLES;
    HostPoolFailAfter = -1;
    font = alloc_gdi_font(NULL, &FontDataByte, 1, NULL);
    return font == NULL ? 0 : 2;
}

static int ExerciseFontLinkEntryFailure(void)
{
    static const WCHAR FamilyText[] = {'O','o','m','T','e','s','t',0};
    struct gdi_font_link link;
    FONTSIGNATURE fs;

    memset(&link, 0, sizeof(link));
    memset(&fs, 0, sizeof(fs));
    list_init(&link.links);
    HostPoolFailAfter = 0;
    add_gdi_font_link_entry(&link, FamilyText, fs);
    return list_empty(&link.links) ? 0 : 2;
}

static UINT OutlineTestCalls;

static UINT TestGetOutlineTextMetrics(PHYSDEV dev, UINT size, OUTLINETEXTMETRICW *output)
{
    (void)dev;
    OutlineTestCalls++;
    if (output != NULL && size >= sizeof(*output))
        memset(output, 0, sizeof(*output));
    return sizeof(*output) + 1;
}

static int ExerciseOutlineMetricsAllocationFailure(void)
{
    static struct gdi_dc_funcs funcs;
    PW32K_DC object;
    HDC handle;
    DC *dc;
    OUTLINETEXTMETRICW otm;
    UINT result;

    object = CreateDisplayDc(&handle);
    if (object == NULL)
        return 3;
    dc = get_dc_ptr(handle);
    if (dc == NULL)
        return 4;
    funcs = font_driver;
    funcs.pGetOutlineTextMetrics = TestGetOutlineTextMetrics;
    dc->font_dev.dev.funcs = &funcs;
    OutlineTestCalls = 0;
    HostPoolFailAfter = 0;
    result = GreGetOutlineTextMetricsInternalW(handle, sizeof(otm), &otm, 0);
    release_dc_ptr(dc);
    return result == 0 && OutlineTestCalls == 1 ? 0 : 2;
}

static int ExerciseOutlineMetricsSuccess(void)
{
    static struct gdi_dc_funcs funcs;
    PW32K_DC object;
    HDC handle;
    DC *dc;
    OUTLINETEXTMETRICW otm;
    UINT result;

    object = CreateDisplayDc(&handle);
    if (object == NULL)
        return 3;
    dc = get_dc_ptr(handle);
    if (dc == NULL)
        return 4;
    funcs = font_driver;
    funcs.pGetOutlineTextMetrics = TestGetOutlineTextMetrics;
    dc->font_dev.dev.funcs = &funcs;
    OutlineTestCalls = 0;
    HostPoolFailAfter = -1;
    memset(&otm, 0x5a, sizeof(otm));
    result = GreGetOutlineTextMetricsInternalW(handle, sizeof(otm), &otm, 0);
    release_dc_ptr(dc);
    return result == sizeof(otm) && OutlineTestCalls == 2 ? 0 : 2;
}

static VOID TestRealizedFontAllocationFailures(VOID)
{
    LONG failure;

    for (failure = 0; failure <= 0; failure++)
    {
        FontAllocFailure = failure;
        HOST_CHECK_MSG(RunFontChild(ExerciseAllocGdiFontFailure) == 0,
                       "realized font allocation failure %ld was not handled", (long)failure);
    }
    HOST_CHECK(RunFontChild(ExerciseAllocGdiFontSuccess) == 0);

    for (failure = 0; failure <= 3; failure++)
    {
        CreateFontFailure = failure;
        HOST_CHECK_MSG(RunFontChild(ExerciseCreateGdiFontFailure) == 0,
                       "realized font creation failure %ld was not handled", (long)failure);
    }
    HOST_CHECK(RunFontChild(ExerciseCreateGdiFontSuccess) == 0);

    for (failure = 0; failure <= 3; failure++)
    {
        SelectFontFailure = failure;
        HOST_CHECK_MSG(RunFontChild(ExerciseSelectFontFailure) == 0,
                       "font selection allocation failure %ld was not handled", (long)failure);
    }

    HOST_CHECK(RunFontChild(ExerciseFontHandleExhaustion) == 0);
    HOST_CHECK(RunFontChild(ExerciseFontLinkEntryFailure) == 0);
    HOST_CHECK(RunFontChild(ExerciseOutlineMetricsAllocationFailure) == 0);
    HOST_CHECK(RunFontChild(ExerciseOutlineMetricsSuccess) == 0);
}

static VOID TestAddFaceAllocationFailure(VOID)
{
    LONG Failure;
    int PathKind;

    for (PathKind = 0; PathKind < 2; PathKind++)
    {
        AddFaceUseUncPath = PathKind != 0;
        for (Failure = 0; Failure <= 4; Failure++)
        {
            AddFaceFailAfter = Failure;
            HOST_CHECK_MSG(RunFontChild(ExerciseAddFaceFailure) == 0,
                           "font face allocation failure %ld was not handled", (long)Failure);
        }
        HOST_CHECK(RunFontChild(ExerciseAddFaceSuccess) == 0);
    }
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    HOST_CHECK(NT_SUCCESS(W32kFontInitialize()));
    TestRealizeHoldsOneLock();
    TestNestedEntryReusesDc();
    TestAddFaceAllocationFailure();
    TestRealizedFontAllocationFailures();
    return HOST_CHECK_DONE();
}
