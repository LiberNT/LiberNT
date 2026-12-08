/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for DCICreatePrimary
 * PROGRAMMERS:     Timo Kreuzer
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <dciman.h>

static HDC (WINAPI *pDCIOpenProvider)(void);
static void (WINAPI *pDCICloseProvider)(HDC);
static int (WINAPI *pDCICreatePrimary)(HDC, LPDCISURFACEINFO *);

static void
CheckCreatePrimary(HDC hdc, const char *pszName)
{
    LPDCISURFACEINFO pSurface = (LPDCISURFACEINFO)(ULONG_PTR)0xdeadbeef;
    int iRet;

    SetLastError(0xdeadbeef);
    iRet = pDCICreatePrimary(hdc, &pSurface);
    ok(iRet == DCI_FAIL_UNSUPPORTED, "%s: got %d\n", pszName, iRet);
    ok(pSurface == NULL, "%s: surface %p\n", pszName, pSurface);
    ok(GetLastError() == 0xdeadbeef, "%s: last error %lu\n", pszName, GetLastError());
}

void Test_DCICreatePrimary()
{
    HDC hdcProvider, hdcScreen, hdcMem;

    SetLastError(0xdeadbeef);
    hdcProvider = pDCIOpenProvider();
    ok(hdcProvider != NULL, "DCIOpenProvider failed, error %lu\n", GetLastError());
    ok_long(GetObjectType(hdcProvider), OBJ_DC);

    hdcScreen = GetDC(NULL);
    hdcMem = CreateCompatibleDC(NULL);

    CheckCreatePrimary(hdcProvider, "provider");
    CheckCreatePrimary(hdcScreen, "screen");
    CheckCreatePrimary(NULL, "NULL");
    CheckCreatePrimary(hdcMem, "memory");

    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
    if (hdcProvider)
        pDCICloseProvider(hdcProvider);
}

START_TEST(DCICreatePrimary)
{
    HMODULE hDci = LoadLibraryW(L"dciman32.dll");

    ok(hDci != NULL, "dciman32.dll not loaded\n");
    if (!hDci)
        return;
    pDCIOpenProvider = (void *)GetProcAddress(hDci, "DCIOpenProvider");
    pDCICloseProvider = (void *)GetProcAddress(hDci, "DCICloseProvider");
    pDCICreatePrimary = (void *)GetProcAddress(hDci, "DCICreatePrimary");
    ok(pDCIOpenProvider && pDCICloseProvider && pDCICreatePrimary, "dciman32 exports missing\n");
    if (!pDCIOpenProvider || !pDCICloseProvider || !pDCICreatePrimary)
        return;
    Test_DCICreatePrimary();
}
