/*
 * PROJECT:     LiberNT Win32 Graphical Subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packets exchanged between win32k and gdi32 for user-mode printer drivers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _NTUMPD_
#define _NTUMPD_

#define UMPD_MAX_RETURN_SIZE    (526 * sizeof(DWORD))
#define UMPD_MAX_NAME           260

typedef struct _UMPDPKTHEAD
{
    INT Size;
    INT Index;
    INT RetSize;
    DWORD Reserved;
    HUMPD humpd;
} UMPDPKTHEAD, *PUMPDPKTHEAD;

typedef struct _UMDHPDEV
{
    PVOID pUMPDev;
    DHPDEV dhpdev;
} UMDHPDEV, *PUMDHPDEV_DATA;

typedef struct _UMPDPKT_ENABLEPDEV
{
    UMPDPKTHEAD Head;
    HDEV hdev;
    HANDLE hDriver;
    ULONG cPatterns;
    ULONG cjDevMode;
    WCHAR wszLogAddress[UMPD_MAX_NAME];
    WCHAR wszDeviceName[UMPD_MAX_NAME];
    DEVMODEW DevMode;
} UMPDPKT_ENABLEPDEV, *PUMPDPKT_ENABLEPDEV;

typedef struct _UMPDRET_ENABLEPDEV
{
    DHPDEV dhpdev;
    HSURF ahsurfPatterns[HS_DDI_MAX];
    GDIINFO GdiInfo;
    DEVINFO DevInfo;
} UMPDRET_ENABLEPDEV, *PUMPDRET_ENABLEPDEV;

typedef struct _UMPDPKT_DHPDEV
{
    UMPDPKTHEAD Head;
    DHPDEV dhpdev;
    HDEV hdev;
} UMPDPKT_DHPDEV, *PUMPDPKT_DHPDEV;

typedef struct _UMPDPKT_SURFOBJ
{
    UMPDPKTHEAD Head;
    SURFOBJ so;
    DWORD dwJobId;
    FLONG fl;
    WCHAR wszDocName[UMPD_MAX_NAME];
} UMPDPKT_SURFOBJ, *PUMPDPKT_SURFOBJ;

typedef union _UMPDRET_VALUE
{
    BOOL bRet;
    HSURF hsurf;
    ULONG_PTR ulRet;
} UMPDRET_VALUE, *PUMPDRET_VALUE;

C_ASSERT(sizeof(UMPDRET_ENABLEPDEV) <= UMPD_MAX_RETURN_SIZE);
C_ASSERT(sizeof(UMPDRET_VALUE) <= UMPD_MAX_RETURN_SIZE);

#endif /* _NTUMPD_ */
