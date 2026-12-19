/*
 *  COPYRIGHT:        See COPYING in the top level directory
 *  PROJECT:          ReactOS kernel
 *  PURPOSE:          pMonitor support
 *  FILE:             subsys/win32k/ntuser/monitor.c
 *  PROGRAMERS:       Anich Gregor (blight@blight.eu.org)
 *                    Rafal Harabien (rafalh@reactos.org)
 */

#include <win32k.h>
DBG_DEFAULT_CHANNEL(UserMonitor);

#define NDEBUG
#include <debug.h>
#include "multiwork.h"

/* GLOBALS *******************************************************************/

/* List of monitors */
static PMONITOR gMonitorList = NULL;

/* PRIVATE FUNCTIONS **********************************************************/

/* IntCreateMonitorObject
 *
 * Creates a MONITOR
 *
 * Return value
 *   If the function succeeds a pointer to a MONITOR is returned. On failure
 *   NULL is returned.
 */
static
PMONITOR
IntCreateMonitorObject(VOID)
{
    return UserCreateObject(gHandleTable, NULL, NULL, NULL, TYPE_MONITOR, sizeof(MONITOR));
}

/* IntDestroyMonitorObject
 *
 * Destroys a MONITOR
 * You have to be the owner of the monitors lock to safely destroy it.
 *
 * Arguments
 *
 *   pMonitor
 *      Pointer to the MONITOR which shall be deleted
 */
static
void
IntDestroyMonitorObject(IN PMONITOR pMonitor)
{
    /* Remove monitor region */
    if (pMonitor->hrgnMonitor)
    {
        GreSetObjectOwner(pMonitor->hrgnMonitor, GDI_OBJ_HMGR_POWNED);
        GreDeleteObject(pMonitor->hrgnMonitor);
    }

    /* Destroy monitor object */
    UserDereferenceObject(pMonitor);
    UserDeleteObject(UserHMGetHandle(pMonitor), TYPE_MONITOR);
}

/* UserGetMonitorObject
 *
 * Returns monitor object from handle or sets last error if handle is invalid
 *
 * Arguments
 *
 *   hMonitor
 *      Handle of MONITOR object
 */
PMONITOR NTAPI
UserGetMonitorObject(IN HMONITOR hMonitor)
{
    PMONITOR pMonitor;

    if (!hMonitor)
    {
        EngSetLastError(ERROR_INVALID_MONITOR_HANDLE);
        return NULL;
    }

    pMonitor = (PMONITOR)UserGetObject(gHandleTable, hMonitor, TYPE_MONITOR);
    if (!pMonitor ||
        (ULONG)(ULONG_PTR)UserHMGetHandle(pMonitor) != (ULONG)(ULONG_PTR)hMonitor)
    {
        EngSetLastError(ERROR_INVALID_MONITOR_HANDLE);
        return NULL;
    }

    return pMonitor;
}

/* UserGetPrimaryMonitor
 *
 * Returns a PMONITOR for the primary monitor
 *
 * Return value
 *   PMONITOR
 */
PMONITOR NTAPI
UserGetPrimaryMonitor(VOID)
{
    PMONITOR pMonitor;

    /* Find primary monitor */
    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        if (pMonitor->IsPrimary)
            break;
    }

    return pMonitor;
}

PMONITOR NTAPI
UserGetMonitorFromHDev(HDEV hDev)
{
    PMONITOR pMonitor;

    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        if (pMonitor->hDev == hDev)
            break;
    }

    return pMonitor;
}

#define MONITOR_DPI_KEY L"Control Panel\\Desktop\\PerMonitorSettings"

/* The serial number in the base EDID block of a monitor, 0 when it has none */
static ULONG
IntGetMonitorSerial(
    _In_ PDEVICE_OBJECT pdo)
{
    static const UCHAR ajHeader[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    UNICODE_STRING ustrEdid = RTL_CONSTANT_STRING(L"EDID");
    PKEY_VALUE_PARTIAL_INFORMATION pInfo;
    ULONG cbInfo = 0, ulSerial = 0;
    NTSTATUS Status;
    HANDLE hKey;

    PAGED_CODE();
    ASSERT(pdo != NULL);
    Status = IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &hKey);
    if (!NT_SUCCESS(Status))
        return 0;
    Status = ZwQueryValueKey(hKey, &ustrEdid, KeyValuePartialInformation, NULL, 0, &cbInfo);
    if ((Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW) && cbInfo != 0 &&
        (pInfo = ExAllocatePoolWithTag(PagedPool, cbInfo, USERTAG_DISPLAYINFO)) != NULL)
    {
        Status = ZwQueryValueKey(hKey, &ustrEdid, KeyValuePartialInformation, pInfo, cbInfo, &cbInfo);
        if (NT_SUCCESS(Status) && pInfo->Type == REG_BINARY && pInfo->DataLength >= 128 &&
            RtlEqualMemory(pInfo->Data, ajHeader, sizeof(ajHeader)))
        {
            ulSerial = pInfo->Data[12] | (pInfo->Data[13] << 8) | (pInfo->Data[14] << 16) | ((ULONG)pInfo->Data[15] << 24);
        }
        ExFreePoolWithTag(pInfo, USERTAG_DISPLAYINFO);
    }
    ZwClose(hKey);
    return ulSerial;
}

static BOOL
IntGetMonitorDpiKey(
    _In_ PMONITOR pMonitor,
    _Out_writes_(cchKey) PWSTR pwszKey,
    _In_ SIZE_T cchKey)
{
    PPDEVOBJ ppdev = (PPDEVOBJ)pMonitor->hDev;
    PGRAPHICS_DEVICE pGraphicsDevice;
    VIDEO_MONITOR_DEVICE MonitorDevice;
    WCHAR awcHardwareId[64];
    PCWSTR pwszDisplay, pwszModel = L"Default_Monitor";
    ULONG cbHardwareId = 0, ulSerial = 0;

    if (ppdev == NULL || ppdev->pGraphicsDevice == NULL)
        return FALSE;
    pGraphicsDevice = ppdev->pGraphicsDevice;
    pwszDisplay = pGraphicsDevice->szWinDeviceName;
    if (wcsncmp(pwszDisplay, L"\\\\.\\", 4) == 0)
        pwszDisplay += 4;
    RtlZeroMemory(awcHardwareId, sizeof(awcHardwareId));
    if (EngpReferenceMonitorDevice(pGraphicsDevice, 0, &MonitorDevice))
    {
        if (NT_SUCCESS(IoGetDeviceProperty(MonitorDevice.pdo, DevicePropertyHardwareID, sizeof(awcHardwareId) - sizeof(WCHAR),
                                           awcHardwareId, &cbHardwareId)) &&
            awcHardwareId[0] != UNICODE_NULL)
        {
            pwszModel = wcschr(awcHardwareId, L'\\') != NULL ? wcschr(awcHardwareId, L'\\') + 1 : awcHardwareId;
        }
        ulSerial = IntGetMonitorSerial(MonitorDevice.pdo);
        ObDereferenceObject(MonitorDevice.pdo);
    }
    if (ulSerial != 0)
        return NT_SUCCESS(RtlStringCchPrintfW(pwszKey, cchKey, L"%ws_%08lX_%ws", pwszModel, ulSerial, pwszDisplay));
    return NT_SUCCESS(RtlStringCchPrintfW(pwszKey, cchKey, L"%ws_%ws", pwszModel, pwszDisplay));
}

static VOID
IntLoadMonitorDpi(
    _Inout_ PMONITOR pMonitor)
{
    WCHAR awcKey[160];
    DWORD dwDpi;

    pMonitor->Dpi = UserGetSystemDpi();
    if (IntGetMonitorDpiKey(pMonitor, awcKey, RTL_NUMBER_OF(awcKey)) &&
        RegReadUserSetting(MONITOR_DPI_KEY, awcKey, REG_DWORD, &dwDpi, sizeof(dwDpi)) &&
        dwDpi >= USER_SYSTEM_DPI_MIN && dwDpi <= USER_SYSTEM_DPI_MAX)
    {
        pMonitor->Dpi = dwDpi;
    }
    ASSERT(pMonitor->Dpi >= USER_SYSTEM_DPI_MIN && pMonitor->Dpi <= USER_SYSTEM_DPI_MAX);
}

VOID
NTAPI
UserLoadMonitorDpis(VOID)
{
    PMONITOR pMonitor;

    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
        IntLoadMonitorDpi(pMonitor);
}

BOOL
NTAPI
UserSetMonitorDpi(
    _Inout_ PMONITOR pMonitor,
    _In_ UINT Dpi)
{
    WCHAR awcKey[160];
    DWORD dwDpi = Dpi;

    if (Dpi < USER_SYSTEM_DPI_MIN || Dpi > USER_SYSTEM_DPI_MAX)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!IntGetMonitorDpiKey(pMonitor, awcKey, RTL_NUMBER_OF(awcKey)) ||
        !RegWriteUserSetting(MONITOR_DPI_KEY, awcKey, REG_DWORD, &dwDpi, sizeof(dwDpi)))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    pMonitor->Dpi = Dpi;
    return TRUE;
}

/* UserAttachMonitor
 *
 * Creates a new MONITOR and appends it to the list of monitors.
 *
 * Arguments
 *
 *   pGdiDevice     Pointer to the PDEVOBJ onto which the monitor was attached
 *   DisplayNumber  Display Number (starting with 0)
 *
 * Return value
 *   Returns a NTSTATUS
 */
NTSTATUS NTAPI
UserAttachMonitor(IN HDEV hDev)
{
    PMONITOR pMonitor;

    TRACE("Attaching monitor...\n");

    /* Create new monitor object */
    pMonitor = IntCreateMonitorObject();
    if (pMonitor == NULL)
    {
        TRACE("Couldnt create monitor object\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    pMonitor->hDev = hDev;
    pMonitor->cWndStack = 0;

    if (gMonitorList == NULL)
    {
        TRACE("Primary monitor is beeing attached\n");
        pMonitor->IsPrimary = TRUE;
        gMonitorList = pMonitor;
    }
    else
    {
        PMONITOR pmonLast = gMonitorList;
        TRACE("Additional monitor is beeing attached\n");
        while (pmonLast->pMonitorNext != NULL)
            pmonLast = pmonLast->pMonitorNext;

        pmonLast->pMonitorNext = pMonitor;
    }

    UserUpdateMonitorSize(hDev);
    IntLoadMonitorDpi(pMonitor);

    return STATUS_SUCCESS;
}

/* UserDetachMonitor
 *
 * Deletes a MONITOR and removes it from the list of monitors.
 *
 * Arguments
 *
 *   pGdiDevice  Pointer to the PDEVOBJ from which the monitor was detached
 *
 * Return value
 *   Returns a NTSTATUS
 */
NTSTATUS NTAPI
UserDetachMonitor(IN HDEV hDev)
{
    PMONITOR pMonitor = gMonitorList, *pLink = &gMonitorList;

    /* Find monitor attached to given device */
    while (pMonitor != NULL)
    {
        if (pMonitor->hDev == hDev)
            break;

        pLink = &pMonitor->pMonitorNext;
        pMonitor = pMonitor->pMonitorNext;
    }

    if (pMonitor == NULL)
    {
        /* No monitor has been found */
        return STATUS_INVALID_PARAMETER;
    }

    /* We destroy primary monitor - set next as primary */
    if (pMonitor->IsPrimary && pMonitor->pMonitorNext != NULL)
        pMonitor->pMonitorNext->IsPrimary = TRUE;

    /* Update Next ptr in previous monitor */
    *pLink = pMonitor->pMonitorNext;

    /* Finally destroy monitor */
    IntDestroyMonitorObject(pMonitor);

    return STATUS_SUCCESS;
}

/* The monitor of a display whose internals moved to another PDEV follows them */
NTSTATUS NTAPI
UserSetMonitorDevice(IN HDEV hDevOld, IN HDEV hDevNew)
{
    PMONITOR pMonitor;

    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        if (pMonitor->hDev == hDevOld)
        {
            pMonitor->hDev = hDevNew;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_INVALID_PARAMETER;
}

VOID NTAPI
UserSetPrimaryMonitor(IN HDEV hDev)
{
    PMONITOR pMonitor;
    ULONG cPrimary = 0;

    if (UserGetMonitorFromHDev(hDev) == NULL)
        return;
    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        pMonitor->IsPrimary = pMonitor->hDev == hDev;
        if (pMonitor->IsPrimary)
            cPrimary++;
    }
    ASSERT(cPrimary == 1);
}

/* UserUpdateMonitorSize
 *
 * Reset size of the monitor using atached device
 *
 * Arguments
 *
 *   PMONITOR
 *      pGdiDevice  Pointer to the PDEVOBJ, which size has changed
 *
 * Return value
 *   Returns a NTSTATUS
 */
NTSTATUS NTAPI
UserUpdateMonitorSize(IN HDEV hDev)
{
	PMONITOR pMonitor;
    SIZEL DeviceSize;
    RECT rcOldMonitor, rcOldWork;

    /* Find monitor attached to given device */
    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        if (pMonitor->hDev == hDev)
            break;
    }

    if (pMonitor == NULL)
    {
        /* No monitor has been found */
        return STATUS_INVALID_PARAMETER;
    }

    /* Get the size of the hdev */
    PDEVOBJ_sizl((PPDEVOBJ)hDev, &DeviceSize);

    rcOldMonitor = pMonitor->rcMonitor;
    rcOldWork = pMonitor->rcWork;

    /* Update monitor size; a display of a multi-display desktop sits at its position */
    pMonitor->rcMonitor.left  = 0;
    pMonitor->rcMonitor.top   = 0;
    if (gpmdev != NULL && gpmdev->cDev > 1 && (PPDEVOBJ)hDev != gpmdev->ppdevGlobal)
    {
        RECTL rclDisplay;

        MultiDisplayRect((PPDEVOBJ)hDev, &rclDisplay);
        pMonitor->rcMonitor.left = rclDisplay.left;
        pMonitor->rcMonitor.top = rclDisplay.top;
    }
    pMonitor->rcMonitor.right  = pMonitor->rcMonitor.left + DeviceSize.cx;
    pMonitor->rcMonitor.bottom = pMonitor->rcMonitor.top + DeviceSize.cy;
    pMonitor->rcWork.left = pMonitor->rcMonitor.left + (rcOldWork.left - rcOldMonitor.left);
    pMonitor->rcWork.top = pMonitor->rcMonitor.top + (rcOldWork.top - rcOldMonitor.top);
    pMonitor->rcWork.right = pMonitor->rcMonitor.right - (rcOldMonitor.right - rcOldWork.right);
    pMonitor->rcWork.bottom = pMonitor->rcMonitor.bottom - (rcOldMonitor.bottom - rcOldWork.bottom);
    if (pMonitor->rcWork.left < pMonitor->rcMonitor.left || pMonitor->rcWork.top < pMonitor->rcMonitor.top ||
        pMonitor->rcWork.right > pMonitor->rcMonitor.right || pMonitor->rcWork.bottom > pMonitor->rcMonitor.bottom ||
        pMonitor->rcWork.left >= pMonitor->rcWork.right || pMonitor->rcWork.top >= pMonitor->rcWork.bottom)
    {
        pMonitor->rcWork = pMonitor->rcMonitor;
    }

    /* Destroy monitor region... */
    if (pMonitor->hrgnMonitor)
    {
        GreSetObjectOwner(pMonitor->hrgnMonitor, GDI_OBJ_HMGR_POWNED);
        GreDeleteObject(pMonitor->hrgnMonitor);
    }

    /* ...and create new one */
    pMonitor->hrgnMonitor = NtGdiCreateRectRgn(
        pMonitor->rcMonitor.left,
        pMonitor->rcMonitor.top,
        pMonitor->rcMonitor.right,
        pMonitor->rcMonitor.bottom);
    if (pMonitor->hrgnMonitor)
        IntGdiSetRegionOwner(pMonitor->hrgnMonitor, GDI_OBJ_HMGR_PUBLIC);

    //
    // Should be Virtual accumulation of all the available monitors.
    //
    gpsi->rcScreenReal = pMonitor->rcMonitor;

    return STATUS_SUCCESS;
}

/* Displays duplicated over each other are one monitor: that of the main display, or of the first one attached */
static BOOL
IntIsDuplicateMonitor(
    _In_ PMONITOR pMonitor)
{
    PMONITOR pOther;
    BOOL bBefore = TRUE;

    if (pMonitor->IsPrimary)
        return FALSE;
    for (pOther = gMonitorList; pOther != NULL; pOther = pOther->pMonitorNext)
    {
        if (pOther == pMonitor)
            bBefore = FALSE;
        else if ((bBefore || pOther->IsPrimary) &&
                 RtlEqualMemory(&pOther->rcMonitor, &pMonitor->rcMonitor, sizeof(RECTL)))
            return TRUE;
    }
    ASSERT(!bBefore);
    return FALSE;
}

/* The rectangle of each monitor of the desktop, up to cMax of them; returns how many there are */
UINT
NTAPI
UserGetMonitorRects(
    _Out_writes_(cMax) PRECTL prcl,
    _In_ UINT cMax)
{
    PMONITOR pMonitor;
    UINT cMonitors = 0;

    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        if (cMonitors < cMax)
            prcl[cMonitors] = pMonitor->rcMonitor;
        cMonitors++;
    }
    return cMonitors;
}

UINT
NTAPI
UserGetMonitorWorkRects(
    _Out_writes_(cMax) PRECT prcMonitor,
    _Out_writes_(cMax) PRECT prcWork,
    _In_ UINT cMax)
{
    PMONITOR pMonitor;
    UINT cMonitors = 0;

    for (pMonitor = gMonitorList; pMonitor != NULL && cMonitors < cMax; pMonitor = pMonitor->pMonitorNext)
    {
        prcMonitor[cMonitors] = pMonitor->rcMonitor;
        prcWork[cMonitors] = pMonitor->rcWork;
        cMonitors++;
    }
    return cMonitors;
}

BOOL
NTAPI
UserGetSnapWorkArea(
    _In_ POINT pt,
    _In_ LONG Slack,
    _Out_ PRECT prcWork)
{
    RECT Monitors[MULTI_WORK_MAX_MONITORS], Work[MULTI_WORK_MAX_MONITORS];

    return MultiWorkSnapArea(Monitors, Work, UserGetMonitorWorkRects(Monitors, Work, MULTI_WORK_MAX_MONITORS), pt, Slack,
                             prcWork);
}

PMONITOR
NTAPI
UserMonitorFromDevice(
    _In_opt_ PCWSTR Device,
    _In_ const RECT *prcWindow)
{
    PMONITOR Monitor, Monitors[MULTI_WORK_MAX_MONITORS];
    RECT Rects[MULTI_WORK_MAX_MONITORS];
    const WCHAR *Names[MULTI_WORK_MAX_MONITORS];
    PPDEVOBJ ppdev;
    ULONG Count = 0, Index;

    for (Monitor = gMonitorList; Monitor != NULL && Count < MULTI_WORK_MAX_MONITORS; Monitor = Monitor->pMonitorNext)
    {
        ppdev = (PPDEVOBJ)Monitor->hDev;
        Monitors[Count] = Monitor;
        Rects[Count] = Monitor->rcMonitor;
        Names[Count] = (ppdev != NULL && ppdev->pGraphicsDevice != NULL) ? ppdev->pGraphicsDevice->szWinDeviceName : NULL;
        Count++;
    }
    Index = MultiWorkPickMonitor(Rects, Names, Count, prcWindow, Device);
    return (Index < Count) ? Monitors[Index] : UserGetPrimaryMonitor();
}

/* IntGetMonitorsFromRect
 *
 * Returns a list of monitor handles/rectangles. The rectangles in the list are
 * the areas of intersection with the monitors.
 *
 * Arguments
 *
 *   pRect
 *      Rectangle in desktop coordinates. If this is NULL all monitors are
 *      returned and the rect list is filled with the sizes of the monitors.
 *
 *   phMonitorList
 *      Pointer to an array of HMONITOR which is filled with monitor handles.
 *      Can be NULL
 *
 *   prcMonitorList
 *      Pointer to an array of RECT which is filled with intersection rects in
 *      desktop coordinates.
 *      Can be NULL, will be ignored if no intersecting monitor is found and
 *      flags is MONITOR_DEFAULTTONEAREST
 *
 *   dwListSize
 *      Size of the phMonitorList and prcMonitorList arguments. If this is zero
 *      phMonitorList and prcMonitorList are ignored.
 *
 *   dwFlags
 *      Either 0 or MONITOR_DEFAULTTONEAREST (ignored if rect is NULL)
 *
 * Returns
 *   The number of monitors which intersect the specified region.
 */
UINT
IntGetMonitorsFromRect(OPTIONAL IN LPCRECTL pRect,
                       OPTIONAL OUT HMONITOR *phMonitorList,
                       OPTIONAL OUT PRECTL prcMonitorList,
                       OPTIONAL IN DWORD dwListSize,
                       OPTIONAL IN DWORD dwFlags)
{
    PMONITOR pMonitor, pNearestMonitor = NULL, pPrimaryMonitor = NULL;
    UINT cMonitors = 0;
    ULONGLONG iNearestDistance = MAXULONGLONG;

    /* Find monitors which intersects the rectangle */
    for (pMonitor = gMonitorList; pMonitor != NULL; pMonitor = pMonitor->pMonitorNext)
    {
        RECTL MonitorRect, IntersectionRect;

        if (IntIsDuplicateMonitor(pMonitor))
            continue;
        MonitorRect = pMonitor->rcMonitor;

        TRACE("MonitorRect: left = %d, top = %d, right = %d, bottom = %d\n",
               MonitorRect.left, MonitorRect.top, MonitorRect.right, MonitorRect.bottom);

        /* Save primary monitor for later usage */
        if (dwFlags == MONITOR_DEFAULTTOPRIMARY && pMonitor->IsPrimary)
            pPrimaryMonitor = pMonitor;

        /* Check if a rect is given */
        if (pRect == NULL)
        {
            /* No rect given, so use the full monitor rect */
            IntersectionRect = MonitorRect;
        }
        /* We have a rect, calculate intersection */
        else if (!RECTL_bIntersectRect(&IntersectionRect, &MonitorRect, pRect))
        {
            /* Rects did not intersect */
            if (dwFlags == MONITOR_DEFAULTTONEAREST)
            {
                ULONGLONG cx, cy, iDistance;

                /* Get x and y distance */
                cx = max(max((LONGLONG)MonitorRect.left - pRect->right, (LONGLONG)pRect->left - MonitorRect.right), 0);
                cy = max(max((LONGLONG)MonitorRect.top - pRect->bottom, (LONGLONG)pRect->top - MonitorRect.bottom), 0);
                cx = min(cx, MAXLONG);
                cy = min(cy, MAXLONG);

                /* Calculate distance square */
                iDistance = cx * cx + cy * cy;

                /* Check if this is the new nearest monitor */
                if (iDistance < iNearestDistance)
                {
                    iNearestDistance = iDistance;
                    pNearestMonitor = pMonitor;
                }
            }

            continue;
        }

        /* Check if there's space in the buffer */
        if (cMonitors < dwListSize)
        {
            /* Save monitor data */
            if (phMonitorList != NULL)
                phMonitorList[cMonitors] = UserHMGetHandle(pMonitor);
            if (prcMonitorList != NULL)
                prcMonitorList[cMonitors] = IntersectionRect;
        }

        /* Increase count of found monitors */
        cMonitors++;
    }

    /* Nothing has been found? */
    if (cMonitors == 0)
    {
        /* Check if we shall default to the nearest monitor */
        if (dwFlags == MONITOR_DEFAULTTONEAREST && pNearestMonitor)
        {
            if (phMonitorList && dwListSize > 0)
                phMonitorList[cMonitors] = UserHMGetHandle(pNearestMonitor);
            cMonitors++;
        }
        /* Check if we shall default to the primary monitor */
        else if (dwFlags == MONITOR_DEFAULTTOPRIMARY && pPrimaryMonitor)
        {
            if (phMonitorList != NULL && dwListSize > 0)
                phMonitorList[cMonitors] = UserHMGetHandle(pPrimaryMonitor);
            cMonitors++;
        }
    }

    return cMonitors;
}

HMONITOR FASTCALL
IntGetMonitorFromRect(
    _In_ LPCRECTL pRect,
    _In_ DWORD dwFlags)
{
    ULONG cMonitors, LargestArea = 0, i;
    BOOL bLargestPrimary = FALSE;
    PRECTL prcMonitorList = NULL;
    HMONITOR *phMonitorList = NULL;
    HMONITOR hMonitor = NULL;

    /* Find intersecting monitors */
    cMonitors = IntGetMonitorsFromRect(pRect, &hMonitor, NULL, 1, dwFlags);
    if (cMonitors <= 1)
    {
        /* No or one monitor found. Just return handle. */
        goto cleanup;
    }

    /* There is more than one monitor. Find monitor with largest intersection.
       Temporary reset hMonitor */
    hMonitor = NULL;

    /* Allocate helper buffers */
    phMonitorList = ExAllocatePoolWithTag(PagedPool,
                                          sizeof(HMONITOR) * cMonitors,
                                          USERTAG_MONITORRECTS);
    if (phMonitorList == NULL)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }

    prcMonitorList = ExAllocatePoolWithTag(PagedPool,
                                           sizeof(RECT) * cMonitors,
                                           USERTAG_MONITORRECTS);
    if (prcMonitorList == NULL)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }

    /* Get intersecting monitors again but now with rectangle list */
    cMonitors = IntGetMonitorsFromRect(pRect, phMonitorList, prcMonitorList, cMonitors, 0);

    /* Find largest intersection; displays duplicated over it leave it to the main one */
    for (i = 0; i < cMonitors; i++)
    {
        ULONG Area = (prcMonitorList[i].right - prcMonitorList[i].left) *
                     (prcMonitorList[i].bottom - prcMonitorList[i].top);
        PMONITOR pMonitor = UserGetMonitorObject(phMonitorList[i]);

        ASSERT(pMonitor != NULL);
        if (hMonitor == NULL || Area > LargestArea || (Area == LargestArea && !bLargestPrimary))
        {
            hMonitor = phMonitorList[i];
            LargestArea = Area;
            bLargestPrimary = pMonitor != NULL && pMonitor->IsPrimary;
        }
    }

cleanup:
    if (phMonitorList)
        ExFreePoolWithTag(phMonitorList, USERTAG_MONITORRECTS);
    if (prcMonitorList)
        ExFreePoolWithTag(prcMonitorList, USERTAG_MONITORRECTS);
    return hMonitor;
}

PMONITOR NTAPI
UserMonitorFromRect(
    PRECTL pRect,
    DWORD dwFlags)
{
    HMONITOR hMonitor;

    /* Check if flags are valid */
    if (dwFlags != MONITOR_DEFAULTTONULL &&
        dwFlags != MONITOR_DEFAULTTOPRIMARY &&
        dwFlags != MONITOR_DEFAULTTONEAREST)
    {
        EngSetLastError(ERROR_INVALID_FLAGS);
        return NULL;
    }

    hMonitor = IntGetMonitorFromRect(pRect, dwFlags);
    return UserGetMonitorObject(hMonitor);
}

PMONITOR
FASTCALL
UserMonitorFromPoint(
    IN POINT pt,
    IN DWORD dwFlags)
{
    RECTL rc;
    HMONITOR hMonitor = NULL;

    /* Check if flags are valid */
    if (dwFlags != MONITOR_DEFAULTTONULL &&
        dwFlags != MONITOR_DEFAULTTOPRIMARY &&
        dwFlags != MONITOR_DEFAULTTONEAREST)
    {
        EngSetLastError(ERROR_INVALID_FLAGS);
        return NULL;
    }

    /* Fill rect (bottom-right exclusive) */
    rc.left = pt.x;
    rc.right = (LONG)((ULONG)pt.x + 1);
    rc.top = pt.y;
    rc.bottom = (LONG)((ULONG)pt.y + 1);

    hMonitor = IntGetMonitorFromRect(&rc, dwFlags);

    return UserGetMonitorObject(hMonitor);
}

/* PUBLIC FUNCTIONS ***********************************************************/

BOOL
APIENTRY
NtUserEnumDisplayMonitors(
    _In_opt_ HDC hdc,
    _In_opt_ LPCRECTL pUnsafeRect,
    _In_ MONITORENUMPROC lpfnEnum,
    _In_ LPARAM dwData)
{
    UINT cMonitors, i;
    BOOL bRet = FALSE;
    HMONITOR *phMonitorList = NULL;
    PRECTL prcMonitorList = NULL;
    RECTL rc, *pRect;
    RECTL DcRect = {0};
    NTSTATUS Status;

    if (pUnsafeRect != NULL)
    {
        Status = MmCopyFromCaller(&rc, pUnsafeRect, sizeof(RECT));
        if (!NT_SUCCESS(Status))
        {
            SetLastNtError(Status);
            return FALSE;
        }
        if (hdc == NULL && UserDpiIsVirtualCaller())
            UserDpiRectToPhysical((PRECT)&rc);
    }

    if (hdc != NULL)
    {
        PDC pDc;
        INT iRgnType;

        pDc = DC_LockDc(hdc);
        if (pDc == NULL)
        {
            EngSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        iRgnType = REGION_GetRgnBox(pDc->prgnVis, &DcRect);
        DC_UnlockDc(pDc);

        if (iRgnType == 0)
            return FALSE;
        if (iRgnType == NULLREGION)
            return TRUE;

        if (pUnsafeRect != NULL)
        {
            rc.left += DcRect.left;
            rc.right += DcRect.left;
            rc.top += DcRect.top;
            rc.bottom += DcRect.top;
        }
        else
        {
            rc = DcRect;
        }
    }

    if (hdc == NULL && pUnsafeRect == NULL)
        pRect = NULL;
    else
        pRect = &rc;

    UserEnterExclusive();

    cMonitors = IntGetMonitorsFromRect(pRect, NULL, NULL, 0, MONITOR_DEFAULTTONULL);
    if (cMonitors == 0)
    {
        bRet = TRUE;
        goto cleanup;
    }

    phMonitorList = ExAllocatePoolWithTag(PagedPool, sizeof(HMONITOR) * cMonitors, USERTAG_MONITORRECTS);
    prcMonitorList = ExAllocatePoolWithTag(PagedPool, sizeof(RECTL) * cMonitors, USERTAG_MONITORRECTS);
    if (phMonitorList == NULL || prcMonitorList == NULL)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }

    cMonitors = IntGetMonitorsFromRect(pRect, phMonitorList, prcMonitorList,
                                       cMonitors, MONITOR_DEFAULTTONULL);

    for (i = 1; i < cMonitors; i++)
    {
        PMONITOR pMonitor = UserGetMonitorObject(phMonitorList[i]);

        if (pMonitor != NULL && pMonitor->IsPrimary)
        {
            HMONITOR hPrimary = phMonitorList[i];
            RECTL rcPrimary = prcMonitorList[i];

            RtlMoveMemory(&phMonitorList[1], &phMonitorList[0], sizeof(HMONITOR) * i);
            RtlMoveMemory(&prcMonitorList[1], &prcMonitorList[0], sizeof(RECTL) * i);
            phMonitorList[0] = hPrimary;
            prcMonitorList[0] = rcPrimary;
            break;
        }
    }

    if (hdc != NULL)
    {
        for (i = 0; i < cMonitors; i++)
        {
            prcMonitorList[i].left -= DcRect.left;
            prcMonitorList[i].right -= DcRect.left;
            prcMonitorList[i].top -= DcRect.top;
            prcMonitorList[i].bottom -= DcRect.top;
        }
    }

    if (hdc == NULL && UserDpiIsVirtualCaller())
    {
        for (i = 0; i < cMonitors; i++)
            UserDpiRectToLogical((PRECT)&prcMonitorList[i]);
    }

    for (i = 0; i < cMonitors; i++)
    {
        if (!co_ClientMonitorEnumProc(lpfnEnum, phMonitorList[i], hdc,
                                      &prcMonitorList[i], dwData))
        {
            goto cleanup;
        }
    }

    bRet = TRUE;

cleanup:
    if (phMonitorList)
        ExFreePoolWithTag(phMonitorList, USERTAG_MONITORRECTS);
    if (prcMonitorList)
        ExFreePoolWithTag(prcMonitorList, USERTAG_MONITORRECTS);

    UserLeave();
    return bRet;
}

/* NtUserGetMonitorInfo
 *
 * Retrieves information about a given monitor
 *
 * Arguments
 *
 *   hMonitor
 *      Handle to a monitor for which to get information
 *
 *   pMonitorInfoUnsafe
 *      Pointer to a MONITORINFO struct which is filled with the information.
 *      The cbSize member must be set to sizeof(MONITORINFO) or
 *      sizeof(MONITORINFOEX). Even if set to sizeof(MONITORINFOEX) only parts
 *      from MONITORINFO will be filled.
 *
 *   pDevice
 *      Pointer to a UNICODE_STRING which will receive the device's name. The
 *      length should be CCHDEVICENAME
 *      Can be NULL
 *
 * Return value
 *   TRUE on success; FALSE on failure (calls SetLastNtError())
 *
 */
BOOL
APIENTRY
NtUserGetMonitorInfo(
    IN HMONITOR hMonitor,
    OUT LPMONITORINFO pMonitorInfoUnsafe)
{
    PMONITOR pMonitor;
    MONITORINFOEXW MonitorInfo;
    NTSTATUS Status;
    BOOL bRet = FALSE;
    PWCHAR pwstrDeviceName;

    TRACE("Enter NtUserGetMonitorInfo\n");
    UserEnterShared();

    /* Get monitor object */
    pMonitor = UserGetMonitorObject(hMonitor);
    if (!pMonitor)
    {
        TRACE("Couldnt find monitor %p\n", hMonitor);
        goto cleanup;
    }

    /* Check if pMonitorInfoUnsafe is valid */
    if(pMonitorInfoUnsafe == NULL)
    {
        SetLastNtError(STATUS_INVALID_PARAMETER);
        goto cleanup;
    }

    pwstrDeviceName = ((PPDEVOBJ)(pMonitor->hDev))->pGraphicsDevice->szWinDeviceName;

    /* Get size of pMonitorInfoUnsafe */
    Status = MmCopyFromCaller(&MonitorInfo.cbSize, &pMonitorInfoUnsafe->cbSize, sizeof(MonitorInfo.cbSize));
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        goto cleanup;
    }

    /* Check if size of struct is valid */
    if (MonitorInfo.cbSize != sizeof(MONITORINFO) &&
        MonitorInfo.cbSize != sizeof(MONITORINFOEXW))
    {
        SetLastNtError(STATUS_INVALID_PARAMETER);
        goto cleanup;
    }

    /* Fill monitor info */
    MonitorInfo.rcMonitor = pMonitor->rcMonitor;
    MonitorInfo.rcWork = pMonitor->rcWork;
    if (UserDpiIsVirtualCaller())
    {
        UserDpiRectToLogical(&MonitorInfo.rcMonitor);
        UserDpiRectToLogical(&MonitorInfo.rcWork);
    }
    MonitorInfo.dwFlags = 0;
    if (pMonitor->IsPrimary)
        MonitorInfo.dwFlags |= MONITORINFOF_PRIMARY;

    /* Fill device name */
    if (MonitorInfo.cbSize == sizeof(MONITORINFOEXW))
    {
        RtlStringCbCopyNExW(MonitorInfo.szDevice,
                          sizeof(MonitorInfo.szDevice),
                          pwstrDeviceName,
                          (wcslen(pwstrDeviceName)+1) * sizeof(WCHAR),
                          NULL, NULL, STRSAFE_FILL_BEHIND_NULL);
    }

    /* Output data */
    Status = MmCopyToCaller(pMonitorInfoUnsafe, &MonitorInfo, MonitorInfo.cbSize);
    if (!NT_SUCCESS(Status))
    {
        TRACE("GetMonitorInfo: MmCopyToCaller failed\n");
        SetLastNtError(Status);
        goto cleanup;
    }

    TRACE("GetMonitorInfo: success\n");
    bRet = TRUE;

cleanup:
    TRACE("Leave NtUserGetMonitorInfo, ret=%i\n", bRet);
    UserLeave();
    return bRet;
}

/* NtUserMonitorFromPoint
 *
 * Returns a handle to the monitor containing the given point.
 *
 * Arguments
 *
 *   pt
 *     Point for which to find monitor
 *
 *   dwFlags
 *     Specifies the behaviour if the point isn't on any of the monitors.
 *
 * Return value
 *   If the point is found a handle to the monitor is returned; if not the
 *   return value depends on dwFlags
 */
HMONITOR
APIENTRY
NtUserMonitorFromPoint(
    _In_ POINT pt,
    _In_ DWORD dwFlags)
{
    RECTL rc;
    HMONITOR hMonitor = NULL;

    /* Check if flags are valid */
    if (dwFlags != MONITOR_DEFAULTTONULL &&
        dwFlags != MONITOR_DEFAULTTOPRIMARY &&
        dwFlags != MONITOR_DEFAULTTONEAREST)
    {
        EngSetLastError(ERROR_INVALID_FLAGS);
        return NULL;
    }

    if (UserDpiIsVirtualCaller())
        UserDpiPointToPhysical(&pt);

    /* Fill rect (bottom-right exclusive) */
    rc.left = pt.x;
    rc.right = (LONG)((ULONG)pt.x + 1);
    rc.top = pt.y;
    rc.bottom = (LONG)((ULONG)pt.y + 1);

    UserEnterShared();
    hMonitor = IntGetMonitorFromRect(&rc, dwFlags);
    UserLeave();
    return hMonitor;
}

/* NtUserMonitorFromRect
 *
 * Returns a handle to the monitor having the largest intersection with a
 * given rectangle
 *
 * Arguments
 *
 *   pRectUnsafe
 *     Pointer to a RECT for which to find monitor
 *
 *   dwFlags
 *     Specifies the behaviour if no monitor intersects the given rect
 *
 * Return value
 *   If a monitor intersects the rect a handle to it is returned; if not the
 *   return value depends on dwFlags
 */
HMONITOR
APIENTRY
NtUserMonitorFromRect(
    _In_ LPCRECTL pRectUnsafe,
    _In_ DWORD dwFlags)
{
    RECTL Rect;
    NTSTATUS Status;
    HMONITOR hMonitor;

    /* Check if flags are valid */
    if (dwFlags != MONITOR_DEFAULTTONULL &&
        dwFlags != MONITOR_DEFAULTTOPRIMARY &&
        dwFlags != MONITOR_DEFAULTTONEAREST)
    {
        EngSetLastError(ERROR_INVALID_FLAGS);
        return NULL;
    }

    /* Copy rectangle to safe buffer */
    Status = MmCopyFromCaller(&Rect, pRectUnsafe, sizeof (RECT));
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return NULL;
    }

    if (UserDpiIsVirtualCaller())
        UserDpiRectToPhysical((PRECT)&Rect);
    if (RECTL_bIsEmptyRect(&Rect))
    {
        Rect.right = Rect.left + 1;
        Rect.bottom = Rect.top + 1;
    }

    UserEnterShared();
    hMonitor = IntGetMonitorFromRect(&Rect, dwFlags);
    UserLeave();

    return hMonitor;
}


HMONITOR
APIENTRY
NtUserMonitorFromWindow(
    _In_ HWND hWnd,
    _In_ DWORD dwFlags)
{
    PWND pWnd;
    HMONITOR hMonitor = NULL;
    RECTL Rect = {0, 0, 0, 0};

    TRACE("Enter NtUserMonitorFromWindow\n");

    /* Check if flags are valid */
    if (dwFlags != MONITOR_DEFAULTTONULL &&
        dwFlags != MONITOR_DEFAULTTOPRIMARY &&
        dwFlags != MONITOR_DEFAULTTONEAREST)
    {
        EngSetLastError(ERROR_INVALID_FLAGS);
        return NULL;
    }

    UserEnterShared();

    if (hWnd)
    {
        /* Get window object */
        pWnd = UserGetWindowObject(hWnd);
        if (pWnd)
        {
            Rect = ((pWnd->style & WS_MINIMIZE) ? pWnd->InternalPos.NormalRect : pWnd->rcWindow);
            if (RECTL_bIsEmptyRect(&Rect))
            {
                Rect.right = Rect.left + 1;
                Rect.bottom = Rect.top + 1;
            }
        }
    }

    hMonitor = IntGetMonitorFromRect(&Rect, dwFlags);

    UserLeave();

    TRACE("Leave NtUserMonitorFromWindow, ret=%p\n", hMonitor);
    return hMonitor;
}
