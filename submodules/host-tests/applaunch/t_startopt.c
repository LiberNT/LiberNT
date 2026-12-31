/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot option and drive type checks of the application disk launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/applaunch/applaunch.c"
#include <hostcheck.h>

int main(void)
{
    HOST_CHECK(HasStartOption(NULL, L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"   ", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"APPLAUNCH", L"APPLAUNCH") == TRUE);
    HOST_CHECK(HasStartOption(L"applaunch", L"APPLAUNCH") == TRUE);
    HOST_CHECK(HasStartOption(L"DEBUG APPLAUNCH NOGUIBOOT", L"APPLAUNCH") == TRUE);
    HOST_CHECK(HasStartOption(L"DEBUG  APPLAUNCH", L"APPLAUNCH") == TRUE);
    HOST_CHECK(HasStartOption(L" APPLAUNCH ", L"APPLAUNCH") == TRUE);
    HOST_CHECK(HasStartOption(L"DEBUG NOGUIBOOT APPLAUNCH", L"APPLAUNCH") == TRUE);
    HOST_CHECK(HasStartOption(L"APPLAUNCHX", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"XAPPLAUNCH", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"APPLAUNCH=1", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"APPLAUN", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"DEBUG NOGUIBOOT", L"APPLAUNCH") == FALSE);
    HOST_CHECK(HasStartOption(L"DEBUG", L"") == FALSE);

    HOST_CHECK(IsAppDriveType(DRIVE_REMOVABLE, TRUE) == TRUE);
    HOST_CHECK(IsAppDriveType(DRIVE_FIXED, TRUE) == FALSE);
    HOST_CHECK(IsAppDriveType(DRIVE_REMOTE, TRUE) == FALSE);
    HOST_CHECK(IsAppDriveType(DRIVE_CDROM, TRUE) == FALSE);
    HOST_CHECK(IsAppDriveType(DRIVE_RAMDISK, TRUE) == FALSE);
    HOST_CHECK(IsAppDriveType(DRIVE_UNKNOWN, TRUE) == FALSE);
    HOST_CHECK(IsAppDriveType(DRIVE_NO_ROOT_DIR, TRUE) == FALSE);
    HOST_CHECK(IsAppDriveType(DRIVE_REMOVABLE, FALSE) == TRUE);
    HOST_CHECK(IsAppDriveType(DRIVE_FIXED, FALSE) == TRUE);
    HOST_CHECK(IsAppDriveType(DRIVE_CDROM, FALSE) == TRUE);

    return HOST_CHECK_DONE();
}
