/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SwapMouseButton reports the state it replaced, also when another thread swaps at the same time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/spi.c"
#include <hostrt.h>

static LONG LockDepth;
static BOOLEAN Swapped;
static BOOLEAN OtherRan;
static BOOL OtherPrevious;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }

LONG NTAPI W32kGetSystemMetric(INT Index)
{
    HOST_CHECK(Index == SM_SWAPBUTTON);
    return Swapped;
}

/* Another thread can run its whole call wherever the first call does not hold the user lock */
BOOL NTAPI W32kSystemParametersInfo(UINT Action, UINT Param, PVOID Buffer, UINT Flags, ULONG Dpi)
{
    HOST_CHECK(Action == SPI_SETMOUSEBUTTONSWAP);
    HOST_CHECK(Buffer == NULL && Flags == 0 && Dpi == USER_DEFAULT_SCREEN_DPI);
    if (!OtherRan && LockDepth == 0)
    {
        OtherRan = TRUE;
        OtherPrevious = NtUserSwapMouseButton(TRUE);
    }
    W32kEnterUserExclusive();
    Swapped = Param != 0;
    W32kLeaveUser();
    return TRUE;
}

int main(void)
{
    BOOL Previous;

    Previous = NtUserSwapMouseButton(TRUE);
    if (!OtherRan)
    {
        OtherRan = TRUE;
        OtherPrevious = NtUserSwapMouseButton(TRUE);
    }
    HOST_CHECK(Swapped);
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK_MSG(Previous != OtherPrevious, "two swaps that race both report %d as the state they replaced", Previous);
    HOST_CHECK(!Previous);
    HOST_CHECK(NtUserSwapMouseButton(FALSE));
    HOST_CHECK(!Swapped);
    HOST_CHECK(!NtUserSwapMouseButton(FALSE));
    return HOST_CHECK_DONE();
}
