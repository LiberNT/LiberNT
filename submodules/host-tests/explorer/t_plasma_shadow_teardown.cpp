/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tearing down a window shadow never writes to the shadow after its final message freed it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"
#define ShellThemeEngine PlasmaStyleThemeEngine
#include "base/shell/explorer/plasmastyle.cpp"
#undef ShellThemeEngine

#define QUARANTINE_FILL 0xA5

static HWND OwnerWindow = (HWND)0x100;
static HWND ShadowWindow = (HWND)0x200;
static CPlasmaShadow *Shadow;
static SUBCLASSPROC OwnerSubclass;
static UINT_PTR OwnerSubclassId;
static DWORD_PTR OwnerRefData;
static BOOL OwnerSubclassed;
static BOOL RejectSubclass;
static UINT DestroyCalls;
static void *FreedBlock;
static size_t FreedSize;

void operator delete(void *Block, size_t Size) noexcept
{
    if (Block != NULL && Block == (void *)Shadow)
    {
        memset(Block, QUARANTINE_FILL, Size);
        FreedBlock = Block;
        FreedSize = Size;
        return;
    }
    free(Block);
}

void operator delete(void *Block) noexcept
{
    if (Block != NULL && Block == (void *)Shadow)
    {
        memset(Block, QUARANTINE_FILL, sizeof(CPlasmaShadow));
        FreedBlock = Block;
        FreedSize = sizeof(CPlasmaShadow);
        return;
    }
    free(Block);
}

extern "C" BOOL WINAPI IsWindow(HWND Window)
{
    return Window == ShadowWindow && Shadow != NULL && FreedBlock == NULL;
}

extern "C" BOOL WINAPI DestroyWindow(HWND Window)
{
    DestroyCalls++;
    if (Window != ShadowWindow || Shadow == NULL || FreedBlock != NULL)
        return FALSE;
    Shadow->OnFinalMessage(Window);
    return TRUE;
}

extern "C" BOOL WINAPI SetWindowSubclass(HWND Window, SUBCLASSPROC Procedure, UINT_PTR Id, DWORD_PTR RefData)
{
    if (Window != OwnerWindow)
        return FALSE;
    if (RejectSubclass)
    {
        CHECK(Procedure == ShellPlasmaShadowOwnerProc);
        CHECK(Id == SHELL_PLASMA_SHADOW_SUBCLASS);
        CHECK(RefData == (DWORD_PTR)Shadow);
        CHECK(IsWindow(Shadow->m_hWnd));
        RejectSubclass = FALSE;
        return FALSE;
    }
    OwnerSubclass = Procedure;
    OwnerSubclassId = Id;
    OwnerRefData = RefData;
    OwnerSubclassed = TRUE;
    return TRUE;
}

extern "C" BOOL WINAPI GetWindowSubclass(HWND Window, SUBCLASSPROC Procedure, UINT_PTR Id, DWORD_PTR *RefData)
{
    if (Window != OwnerWindow || !OwnerSubclassed || Procedure != OwnerSubclass || Id != OwnerSubclassId)
        return FALSE;
    if (RefData)
        *RefData = OwnerRefData;
    return TRUE;
}

extern "C" BOOL WINAPI RemoveWindowSubclass(HWND Window, SUBCLASSPROC Procedure, UINT_PTR Id)
{
    if (Window != OwnerWindow || !OwnerSubclassed || Procedure != OwnerSubclass || Id != OwnerSubclassId)
        return FALSE;
    OwnerSubclassed = FALSE;
    return TRUE;
}

extern "C" LRESULT WINAPI DefSubclassProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    (void)Window;
    (void)Message;
    (void)wParam;
    (void)lParam;
    return 0;
}

static void AttachShadow(BOOL Reject)
{
    CPlasmaShadow *Attached;

    Shadow = new CPlasmaShadow();
    Shadow->m_hWnd = ShadowWindow;
    FreedBlock = NULL;
    FreedSize = 0;
    DestroyCalls = 0;
    RejectSubclass = Reject;
    Attached = ShellPlasmaShadowAttach(OwnerWindow, Shadow);
    CHECK(Attached == (Reject ? NULL : Shadow));
    CHECK(!RejectSubclass);
}

static void CheckFreedUntouched(const char *Path)
{
    size_t Index;
    size_t Written = 0;

    CHECK(DestroyCalls == 1);
    CHECK(!OwnerSubclassed);
    CHECK(FreedBlock == (void *)Shadow);
    CHECK(FreedSize >= sizeof(CPlasmaShadow));
    if (FreedBlock == NULL)
        return;
    for (Index = 0; Index < FreedSize; Index++)
    {
        if (((unsigned char *)FreedBlock)[Index] != QUARANTINE_FILL)
            Written++;
    }
    CHECK(Written == 0);
    if (Written != 0)
        fprintf(stderr, "%s: %zu bytes of the freed shadow were written after its final message\n", Path, Written);
}

static void ReleaseShadow(void)
{
    if (FreedBlock != NULL)
        free(FreedBlock);
    Shadow = NULL;
    FreedBlock = NULL;
}

static void TestRemove(void)
{
    AttachShadow(FALSE);
    ShellPlasmaShadowRemove(OwnerWindow);
    CheckFreedUntouched("remove");
    ReleaseShadow();
}

static void TestOwnerDestroyed(void)
{
    AttachShadow(FALSE);
    OwnerSubclass(OwnerWindow, WM_NCDESTROY, 0, 0, OwnerSubclassId, OwnerRefData);
    CheckFreedUntouched("owner destroyed");
    ReleaseShadow();
}

static void TestRegistrationFailure(void)
{
    AttachShadow(TRUE);
    CheckFreedUntouched("registration failed");
    ReleaseShadow();
}

int main()
{
    TestRegistrationFailure();
    TestRemove();
    TestOwnerDestroyed();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
