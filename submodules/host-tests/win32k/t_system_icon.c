/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The session's system window icon: loaded once through user32, owned by the session, kept against a race
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/syscursor.c"
#include <hostrt.h>

#include "session.h"

#define FIRST_ICON ((HICON)(ULONG_PTR)0x5004)
#define OTHER_ICON ((HICON)(ULONG_PTR)0x5008)

typedef struct _TEST_ICON
{
    W32K_USER_OBJECT Header;
    BOOLEAN Shared;
} TEST_ICON;

typedef VOID (*LOAD_HOOK)(VOID);

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kSystemIconSessionPart };
static LONG LockDepth;
static TEST_ICON FirstIcon, OtherIcon;
static HICON LoadAnswer;
static ULONG Loads;
static ULONG Adoptions;
static ULONG Forgotten;
static ULONG Images;
static LOAD_HOOK LoadHook;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }

HICON W32kLoadDefaultWindowIcon(VOID)
{
    HOST_CHECK(LockDepth == 1);
    Loads++;
    if (LoadHook != NULL)
        LoadHook();
    return LoadAnswer;
}

PVOID NTAPI W32kValidateUserHandle(HANDLE Handle, W32K_USER_TYPE Type)
{
    HOST_CHECK(Type == W32kUserCursor);
    if (Handle == (HANDLE)FIRST_ICON)
        return &FirstIcon;
    if (Handle == (HANDLE)OTHER_ICON)
        return &OtherIcon;
    return NULL;
}

BOOLEAN W32kAdoptSystemCursor(struct _W32K_CURSOR *Cursor)
{
    TEST_ICON *Icon = (TEST_ICON *)Cursor;

    HOST_CHECK(LockDepth == 1);
    HOST_CHECK(Icon == &FirstIcon || Icon == &OtherIcon);
    if (!Icon->Shared)
        return FALSE;
    HOST_CHECK_MSG(Icon->Header.Owner != NULL, "an icon the session owns is adopted again");
    Icon->Header.Owner = NULL;
    Adoptions++;
    return TRUE;
}

NTSTATUS W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    W32K_LOAD_IMAGE_PARAMS *Params = Arguments;

    HOST_CHECK(LockDepth == 1);
    HOST_CHECK(Callback == W32kCallbackLoadImage && Length == sizeof(*Params) && Params->Type == IMAGE_ICON);
    HOST_CHECK(W32kSystemIconSessionOf()->WindowIcon != NULL);
    Images++;
    *Result = NULL;
    *ResultLength = 0;
    return STATUS_UNSUCCESSFUL;
}

VOID W32kForgetSharedImage(struct _W32K_CURSOR *Cursor)
{
    HOST_CHECK_MSG(((TEST_ICON *)Cursor)->Header.References == 2, "a shared image is forgotten before the session holds it");
    Forgotten++;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    PW32K_USER_OBJECT Header = Object;

    HOST_CHECK(Header->References > 0);
    Header->References++;
}

static VOID ResetIcon(TEST_ICON *Icon, HICON Handle)
{
    RtlZeroMemory(Icon, sizeof(*Icon));
    Icon->Header.Handle = (HANDLE)Handle;
    Icon->Header.References = 1;
    Icon->Header.Owner = (PVOID)&LockDepth;
    Icon->Shared = TRUE;
}

static VOID Reset(VOID)
{
    W32kSystemIconSessionOf()->WindowIcon = NULL;
    ResetIcon(&FirstIcon, FIRST_ICON);
    ResetIcon(&OtherIcon, OTHER_ICON);
    LoadAnswer = FIRST_ICON;
    Loads = 0;
    Adoptions = 0;
    Forgotten = 0;
    Images = 0;
    LoadHook = NULL;
}

static VOID Load(VOID)
{
    LockDepth = 1;
    W32kLoadSystemIcons();
    HOST_CHECK(LockDepth == 1);
    LockDepth = 0;
}

static HICON Query(VOID)
{
    HICON Icon;

    LockDepth = 1;
    Icon = W32kSystemWindowIcon();
    LockDepth = 0;
    return Icon;
}

static VOID LoadedByAnotherThread(VOID)
{
    LoadHook = NULL;
    Load();
    LockDepth = 1;
}

static VOID TestLoaded(VOID)
{
    Reset();
    HOST_CHECK_MSG(Query() == NULL, "a session has a window icon before user32 loads one");
    Load();
    HOST_CHECK(Loads == 1 && Adoptions == 1 && Forgotten == 1);
    HOST_CHECK_MSG(Images == (ULONG_PTR)IDI_SHIELD - (ULONG_PTR)IDI_APPLICATION + 1, "%u stock icons are loaded", Images);
    HOST_CHECK_MSG(Query() == FIRST_ICON, "the loaded icon is not the session's window icon");
    HOST_CHECK_MSG(FirstIcon.Header.Owner == NULL, "the window icon stays owned by the process that loaded it");
    HOST_CHECK_MSG(FirstIcon.Header.References == 2, "the session holds no reference on its window icon");
    LoadAnswer = OTHER_ICON;
    Load();
    HOST_CHECK_MSG(Loads == 1 && Query() == FIRST_ICON, "the window icon is loaded again");
    HOST_CHECK(OtherIcon.Header.References == 1 && OtherIcon.Header.Owner != NULL);
}

static VOID TestRefused(VOID)
{
    Reset();
    LoadAnswer = NULL;
    Load();
    HOST_CHECK(Loads == 1 && Query() == NULL);
    Load();
    HOST_CHECK_MSG(Loads == 2, "a failed load is not retried");

    Reset();
    FirstIcon.Shared = FALSE;
    Load();
    HOST_CHECK_MSG(Query() == NULL, "an icon user32 may free becomes the session's");
    HOST_CHECK(FirstIcon.Header.References == 1 && FirstIcon.Header.Owner != NULL && Adoptions == 0);

    Reset();
    LoadAnswer = (HICON)(ULONG_PTR)0x5010;
    Load();
    HOST_CHECK_MSG(Query() == NULL && Adoptions == 0, "a handle that is no icon becomes the session's");
}

static VOID TestRace(VOID)
{
    Reset();
    LoadHook = LoadedByAnotherThread;
    LoadAnswer = OTHER_ICON;
    Load();
    HOST_CHECK(Loads == 2);
    HOST_CHECK_MSG(Query() == OTHER_ICON, "the icon installed while user32 ran is replaced");
    HOST_CHECK_MSG(Adoptions == 1 && OtherIcon.Header.References == 2, "the losing load is adopted or referenced");
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    TestLoaded();
    TestRefused();
    TestRace();
    return HOST_CHECK_DONE();
}
