/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bind an installed user-mode printer graphics driver to its DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winspool.h>
#include <string.h>
#include "printerdc.h"
#include <winddi.h>
#include <w32kprint.h>

enum print_state
{
    PRINT_READY,
    PRINT_DOCUMENT,
    PRINT_PAGE,
    PRINT_ABORTED
};

struct printer_device
{
    DHPDEV handle;
    HSURF surface;
    SURFOBJ view;
};

struct printer_driver
{
    HMODULE module;
    HANDLE queue;
    WCHAR *name;
    LONG busy;
    enum print_state state;
    DWORD job_id;
    BOOL page_sent;
    WCHAR *document_name;
    struct printer_device device;
    PFN functions[INDEX_LAST];
};

static BOOL load_printer_driver(HANDLE queue, struct printer_driver *driver)
{
    DRIVER_INFO_2W *info;
    DRVENABLEDATA enabled = {0};
    PFN_DrvEnableDriver enable;
    PFN_DrvQueryDriverInfo query;
    DWORD size = 0, needed, usermode = FALSE, error;
    ULONG i;

    if (GetPrinterDriverW(queue, NULL, 2, NULL, 0, &size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || size < sizeof(*info))
        return FALSE;
    info = HeapAlloc(GetProcessHeap(), 0, size);
    if (!info)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!GetPrinterDriverW(queue, NULL, 2, (BYTE *)info, size, &needed))
    {
        error = GetLastError();
        HeapFree(GetProcessHeap(), 0, info);
        SetLastError(error);
        return FALSE;
    }
    if (!info->pDriverPath || info->pDriverPath[0] == 0 ||
        info->pDriverPath[1] != ':' || info->pDriverPath[2] != '\\')
    {
        HeapFree(GetProcessHeap(), 0, info);
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    driver->module = LoadLibraryExW(info->pDriverPath, NULL,
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    error = GetLastError();
    HeapFree(GetProcessHeap(), 0, info);
    if (!driver->module)
    {
        SetLastError(error);
        return FALSE;
    }

    query = (PFN_DrvQueryDriverInfo)GetProcAddress(driver->module, "DrvQueryDriverInfo");
    enable = (PFN_DrvEnableDriver)GetProcAddress(driver->module, "DrvEnableDriver");
    if (!query || !enable)
    {
        SetLastError(ERROR_PROC_NOT_FOUND);
        return FALSE;
    }
    if (!query(DRVQUERY_USERMODE, &usermode, sizeof(usermode), &needed) || !usermode ||
        !enable(DDI_DRIVER_VERSION_NT5_01_SP1, sizeof(enabled), &enabled) ||
        enabled.iDriverVersion < DDI_DRIVER_VERSION_NT5 ||
        enabled.iDriverVersion > DDI_DRIVER_VERSION_NT5_01_SP1 ||
        !enabled.pdrvfn || !enabled.c || enabled.c > INDEX_LAST)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    for (i = 0; i < enabled.c; ++i)
    {
        const DRVFN *entry = &enabled.pdrvfn[i];

        if (entry->iFunc >= INDEX_LAST || !entry->pfn || driver->functions[entry->iFunc])
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        driver->functions[entry->iFunc] = entry->pfn;
    }
    if (!driver->functions[INDEX_DrvEnablePDEV] ||
        !driver->functions[INDEX_DrvCompletePDEV] ||
        !driver->functions[INDEX_DrvDisablePDEV] ||
        !driver->functions[INDEX_DrvEnableSurface] ||
        !driver->functions[INDEX_DrvDisableSurface] ||
        !driver->functions[INDEX_DrvStartDoc] ||
        !driver->functions[INDEX_DrvStartPage] ||
        !driver->functions[INDEX_DrvSendPage] ||
        !driver->functions[INDEX_DrvEndDoc])
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    return TRUE;
}

static DEVMODEW *copy_printer_devmode(HANDLE queue, const WCHAR *name, const DEVMODEW *source)
{
    DEVMODEW *target;
    LONG size;
    const ULONG minimum = FIELD_OFFSET(DEVMODEW, dmFields) + sizeof(source->dmFields);

    if (source)
    {
        if (source->dmSize < minimum)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
        size = source->dmSize + source->dmDriverExtra;
    }
    else
    {
        size = DocumentPropertiesW(NULL, queue, (WCHAR *)name, NULL, NULL, 0);
        if (size < (LONG)minimum || size > 2 * MAXWORD)
        {
            SetLastError(ERROR_INVALID_DATA);
            return NULL;
        }
    }
    target = HeapAlloc(GetProcessHeap(), 0, size);
    if (!target)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (source)
        memcpy(target, source, size);
    else if (DocumentPropertiesW(NULL, queue, (WCHAR *)name, target, NULL, DM_OUT_BUFFER) != IDOK ||
             target->dmSize < minimum || target->dmSize + target->dmDriverExtra > size)
    {
        HeapFree(GetProcessHeap(), 0, target);
        SetLastError(ERROR_INVALID_DATA);
        return NULL;
    }
    return target;
}

static BOOL abort_document(struct printer_driver *driver, BOOL driver_active);
static INT fail_document(struct printer_driver *driver, BOOL driver_active);

static void clear_document_name(struct printer_driver *driver)
{
    HeapFree(GetProcessHeap(), 0, driver->document_name);
    driver->document_name = NULL;
    driver->job_id = 0;
}

static BOOL acquire_printer_driver(struct printer_driver *driver)
{
    if (InterlockedCompareExchange(&driver->busy, 1, 0) == 0)
        return TRUE;
    SetLastError(ERROR_BUSY);
    return FALSE;
}

BOOL printer_driver_begin_close(struct printer_driver *driver)
{
    return acquire_printer_driver(driver);
}

static void release_printer_driver(struct printer_driver *driver)
{
    InterlockedExchange(&driver->busy, 0);
}

static void destroy_printer_device(struct printer_driver *driver, struct printer_device *device)
{
    if (device->surface)
        ((PFN_DrvDisableSurface)driver->functions[INDEX_DrvDisableSurface])(device->handle);
    if (device->handle)
        ((PFN_DrvDisablePDEV)driver->functions[INDEX_DrvDisablePDEV])(device->handle);
}

void printer_driver_close(struct printer_driver *driver)
{
    if (!driver)
        return;
    if (driver->state == PRINT_DOCUMENT || driver->state == PRINT_PAGE)
        abort_document(driver, TRUE);
    destroy_printer_device(driver, &driver->device);
    if (driver->module)
        FreeLibrary(driver->module);
    HeapFree(GetProcessHeap(), 0, driver->name);
    HeapFree(GetProcessHeap(), 0, driver);
}

static BOOL enable_printer_device(struct printer_driver *driver, struct printer_device *device,
                                  const DEVMODEW *devmode, GDIINFO *gdi)
{
    DEVMODEW *settings = copy_printer_devmode(driver->queue, driver->name, devmode);
    DEVINFO info = {0};
    DWORD error;

    if (!settings)
        return FALSE;
    device->handle = ((PFN_DrvEnablePDEV)driver->functions[INDEX_DrvEnablePDEV])(
        settings, NULL, 0, NULL, sizeof(*gdi), (ULONG *)gdi,
        sizeof(info), &info, NULL, driver->name, driver->queue);
    error = GetLastError();
    HeapFree(GetProcessHeap(), 0, settings);
    if (!device->handle)
        SetLastError(error);
    return device->handle != NULL;
}

static BOOL enable_printer_surface(struct printer_driver *driver, struct printer_device *device,
                                   HDC dc, ULONG request)
{
    W32K_PRINTER_SURFACE view = {0};

    device->surface = ((PFN_DrvEnableSurface)driver->functions[INDEX_DrvEnableSurface])(device->handle);
    if (!device->surface)
        return FALSE;
    if (!printer_kernel_request(request, dc, &view) ||
        !view.UserBits || (ULONG_PTR)view.UserBits != view.UserBits)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    device->view.dhpdev = device->handle;
    device->view.hsurf = device->surface;
    device->view.hdev = (HDEV)dc;
    device->view.sizlBitmap.cx = view.Width;
    device->view.sizlBitmap.cy = view.Height;
    device->view.pvBits = (PVOID)(ULONG_PTR)view.UserBits;
    device->view.pvScan0 = device->view.pvBits;
    device->view.cjBits = view.Bytes;
    device->view.lDelta = view.Stride;
    device->view.iBitmapFormat = BMF_24BPP;
    device->view.iType = STYPE_BITMAP;
    device->view.fjBitmap = BMF_TOPDOWN;
    return TRUE;
}

HDC printer_driver_open_dc(HANDLE queue, const WCHAR *name, const DEVMODEW *devmode,
                           ULONG type, struct printer_driver **result)
{
    struct printer_driver *driver;
    GDIINFO gdi = {0};
    HDC dc = NULL;
    SIZE_T name_size;
    DWORD error;

    *result = NULL;
    driver = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*driver));
    if (!driver)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    driver->queue = queue;
    name_size = ((SIZE_T)lstrlenW(name) + 1) * sizeof(*name);
    driver->name = HeapAlloc(GetProcessHeap(), 0, name_size);
    if (!driver->name)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto failed;
    }
    memcpy(driver->name, name, name_size);
    if (!load_printer_driver(queue, driver) || !enable_printer_device(driver, &driver->device, devmode, &gdi))
        goto failed;

    dc = printer_kernel_request(type, NULL, &gdi);
    if (!dc)
        goto failed;
    ((PFN_DrvCompletePDEV)driver->functions[INDEX_DrvCompletePDEV])(driver->device.handle, (HDEV)dc);
    if (type == W32K_OPEN_DC_PRINTER &&
        !enable_printer_surface(driver, &driver->device, dc, W32K_QUERY_DC_PRINTER_SURFACE))
        goto failed;
    *result = driver;
    return dc;

failed:
    error = GetLastError();
    printer_driver_close(driver);
    if (dc)
        DeleteDC(dc);
    SetLastError(error);
    return NULL;
}

BOOL printer_driver_reset(struct printer_driver *driver, HDC dc, const DEVMODEW *devmode)
{
    struct printer_device next = {0};
    PFN_DrvResetPDEV reset = (PFN_DrvResetPDEV)driver->functions[INDEX_DrvResetPDEV];
    GDIINFO gdi = {0};
    BOOL prepared = FALSE;
    BOOL result = FALSE;
    DWORD error;

    if (!acquire_printer_driver(driver))
        return FALSE;
    if (driver->state == PRINT_ABORTED)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        goto done;
    }
    if (driver->state == PRINT_DOCUMENT && !reset)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        goto done;
    }
    if (driver->state == PRINT_PAGE)
        goto done;
    if (!enable_printer_device(driver, &next, devmode, &gdi))
        goto done;
    if (!printer_kernel_request(W32K_PREPARE_DC_PRINTER_RESET, dc, &gdi))
        goto done;

    prepared = TRUE;
    ((PFN_DrvCompletePDEV)driver->functions[INDEX_DrvCompletePDEV])(next.handle, (HDEV)dc);
    if ((reset && !reset(driver->device.handle, next.handle)) ||
        !enable_printer_surface(driver, &next, dc, W32K_QUERY_DC_RESET_SURFACE) ||
        !printer_kernel_request(W32K_COMMIT_DC_PRINTER_RESET, dc, NULL))
        goto done;

    destroy_printer_device(driver, &driver->device);
    driver->device = next;
    if (driver->state == PRINT_DOCUMENT &&
        !((PFN_DrvStartDoc)driver->functions[INDEX_DrvStartDoc])(
            &driver->device.view, driver->document_name, driver->job_id))
    {
        fail_document(driver, TRUE);
        release_printer_driver(driver);
        return FALSE;
    }
    result = TRUE;

done:
    error = GetLastError();
    if (!result)
    {
        if (prepared)
            printer_kernel_request(W32K_CANCEL_DC_PRINTER_RESET, dc, NULL);
        destroy_printer_device(driver, &next);
    }
    release_printer_driver(driver);
    SetLastError(error);
    return result;
}

static BOOL enter_document_operation(struct printer_driver *driver)
{
    if (!driver->device.surface)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return acquire_printer_driver(driver);
}

static BOOL abort_document(struct printer_driver *driver, BOOL driver_active)
{
    printer_kernel_phase((HDC)driver->device.view.hdev, PRINTER_ABORT_DOCUMENT, 0);
    if (driver_active)
        ((PFN_DrvEndDoc)driver->functions[INDEX_DrvEndDoc])(&driver->device.view, ED_ABORTDOC);
    driver->state = PRINT_ABORTED;
    clear_document_name(driver);
    return AbortPrinter(driver->queue);
}

static INT fail_document(struct printer_driver *driver, BOOL driver_active)
{
    DWORD error = GetLastError();

    abort_document(driver, driver_active);
    SetLastError(error ? error : ERROR_GEN_FAILURE);
    return SP_ERROR;
}

INT printer_driver_start_doc(struct printer_driver *driver, const DOCINFOW *info)
{
    DOC_INFO_1W doc = { (WCHAR *)info->lpszDocName, (WCHAR *)info->lpszOutput, (WCHAR *)L"RAW" };
    DWORD job = 0;

    if (!enter_document_operation(driver))
        return SP_ERROR;
    if (driver->state != PRINT_READY)
        SetLastError(ERROR_INVALID_PRINTER_STATE);
    else
    {
        if (doc.pDocName)
        {
            SIZE_T size = ((SIZE_T)lstrlenW(doc.pDocName) + 1) * sizeof(*doc.pDocName);

            driver->document_name = HeapAlloc(GetProcessHeap(), 0, size);
            if (!driver->document_name)
            {
                release_printer_driver(driver);
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                return SP_ERROR;
            }
            memcpy(driver->document_name, doc.pDocName, size);
        }

        job = StartDocPrinterW(driver->queue, 1, (BYTE *)&doc);
        if (job)
        {
            SetLastError(ERROR_SUCCESS);
            if (!printer_kernel_phase((HDC)driver->device.view.hdev, PRINTER_START_DOCUMENT, (INT)job))
            {
                fail_document(driver, FALSE);
                job = 0;
            }
            else if (((PFN_DrvStartDoc)driver->functions[INDEX_DrvStartDoc])(
                         &driver->device.view, driver->document_name, job))
            {
                driver->job_id = job;
                driver->page_sent = FALSE;
                driver->state = PRINT_DOCUMENT;
            }
            else
            {
                fail_document(driver, TRUE);
                job = 0;
            }
        }
        else
        {
            DWORD error = GetLastError();

            clear_document_name(driver);
            SetLastError(error);
        }
    }
    release_printer_driver(driver);
    return job ? (INT)job : SP_ERROR;
}

INT printer_driver_start_page(struct printer_driver *driver)
{
    INT result = SP_ERROR;

    if (!enter_document_operation(driver))
        return SP_ERROR;
    if (driver->state != PRINT_DOCUMENT)
        SetLastError(ERROR_INVALID_PRINTER_STATE);
    else
    {
        SetLastError(ERROR_SUCCESS);
        if (!StartPagePrinter(driver->queue) ||
            !((PFN_DrvStartPage)driver->functions[INDEX_DrvStartPage])(&driver->device.view) ||
            !printer_kernel_phase((HDC)driver->device.view.hdev, PRINTER_START_PAGE, 0))
            result = fail_document(driver, TRUE);
        else
        {
            driver->state = PRINT_PAGE;
            result = 1;
        }
    }
    release_printer_driver(driver);
    return result;
}

static INT end_page(struct printer_driver *driver)
{
    SetLastError(ERROR_SUCCESS);
    if (!printer_kernel_phase((HDC)driver->device.view.hdev, PRINTER_END_PAGE, 0) ||
        !((PFN_DrvSendPage)driver->functions[INDEX_DrvSendPage])(&driver->device.view) ||
        !EndPagePrinter(driver->queue))
        return fail_document(driver, TRUE);
    driver->page_sent = TRUE;
    driver->state = PRINT_DOCUMENT;
    return 1;
}

INT printer_driver_end_page(struct printer_driver *driver)
{
    INT result = SP_ERROR;

    if (!enter_document_operation(driver))
        return SP_ERROR;
    if (driver->state == PRINT_PAGE)
        result = end_page(driver);
    else if (driver->state == PRINT_DOCUMENT && driver->page_sent)
        SetLastError(ERROR_INVALID_PARAMETER);
    else
        SetLastError(ERROR_INVALID_PRINTER_STATE);
    release_printer_driver(driver);
    return result;
}

INT printer_driver_end_doc(struct printer_driver *driver)
{
    INT result = SP_ERROR;

    if (!enter_document_operation(driver))
        return SP_ERROR;
    if (driver->state == PRINT_READY && driver->page_sent)
        result = 1;
    else if (driver->state != PRINT_PAGE && driver->state != PRINT_DOCUMENT)
        SetLastError(ERROR_INVALID_PRINTER_STATE);
    else if (driver->state != PRINT_PAGE || end_page(driver) > 0)
    {
        BOOL empty = !driver->page_sent;

        SetLastError(ERROR_SUCCESS);
        if (!((PFN_DrvEndDoc)driver->functions[INDEX_DrvEndDoc])(
                 &driver->device.view, empty ? ED_ABORTDOC : 0))
            result = fail_document(driver, TRUE);
        else if (!printer_kernel_phase((HDC)driver->device.view.hdev, PRINTER_END_DOCUMENT, 0) ||
                 !(empty ? AbortPrinter(driver->queue) : EndDocPrinter(driver->queue)))
            result = fail_document(driver, FALSE);
        else
        {
            driver->state = PRINT_READY;
            clear_document_name(driver);
            result = 1;
        }
    }
    release_printer_driver(driver);
    return result;
}

INT printer_driver_abort(struct printer_driver *driver)
{
    INT result = SP_ERROR;

    if (!enter_document_operation(driver))
        return SP_ERROR;
    if (driver->state != PRINT_PAGE && driver->state != PRINT_DOCUMENT)
        SetLastError(ERROR_INVALID_PRINTER_STATE);
    else if (abort_document(driver, TRUE))
        result = 1;
    release_printer_driver(driver);
    return result;
}
