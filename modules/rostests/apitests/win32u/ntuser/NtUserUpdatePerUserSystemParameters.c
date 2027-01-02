/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for NtUserUpdatePerUserSystemParameters
 * PROGRAMMERS:
 */

#include "../win32nt.h"



DWORD WINAPI
UpdatePerUserSystemParameters(DWORD dw1, DWORD dw2);

START_TEST(NtUserUpdatePerUserSystemParameters)
{
    BOOL bScrRd;

    TEST(NtUserUpdatePerUserSystemParameters(FALSE) == 0);
    TEST(NtUserUpdatePerUserSystemParameters(TRUE) == 0);

//    NtUserSystemParametersInfo(SPI_SETSCREENREADER, 1, 0, 0);
    NtUserSystemParametersInfo(SPI_GETSCREENREADER, 0, &bScrRd, 0);
    printf("bScrRd = %d\n", bScrRd);

}
