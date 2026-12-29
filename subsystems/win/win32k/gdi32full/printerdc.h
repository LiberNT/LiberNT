/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode printer driver binding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct printer_driver;

enum printer_phase
{
    PRINTER_START_DOCUMENT,
    PRINTER_START_PAGE,
    PRINTER_END_PAGE,
    PRINTER_END_DOCUMENT,
    PRINTER_ABORT_DOCUMENT
};

BOOL printer_kernel_phase(HDC dc, enum printer_phase phase, INT job);
HDC printer_kernel_request(ULONG type, HDC dc, void *data);

HDC printer_driver_open_dc(HANDLE queue, const WCHAR *name, const DEVMODEW *devmode,
                           ULONG type, struct printer_driver **driver);
BOOL printer_driver_begin_close(struct printer_driver *driver);
void printer_driver_close(struct printer_driver *driver);
BOOL printer_driver_reset(struct printer_driver *driver, HDC dc, const DEVMODEW *devmode);
INT printer_driver_start_doc(struct printer_driver *driver, const DOCINFOW *info);
INT printer_driver_start_page(struct printer_driver *driver);
INT printer_driver_end_page(struct printer_driver *driver);
INT printer_driver_end_doc(struct printer_driver *driver);
INT printer_driver_abort(struct printer_driver *driver);
