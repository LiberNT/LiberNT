/*
 * Copyright 2014 Piotr Caban for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifdef __REACTOS__
#pragma once
#endif

#include "oleacc_classes.h"
#include "servprov.h"

struct win_class_data {
    const WCHAR *name;
    DWORD idx;
    BOOL stub;
    const void *vtbl;
};
const struct win_class_data* find_class_data(HWND, const struct win_class_data*);

HRESULT create_client_object(HWND, const IID*, void**);
HRESULT create_client_proxy(HWND, const WCHAR*, const IID*, void**);
HRESULT create_window_object(HWND, const IID*, void**);
HRESULT get_accpropservices_factory(REFIID, void**);
#ifdef __REACTOS__
#define ACC_HWND_IDENTITY_MARKER 0x80000001
#define NAVDIR_INTERNAL_HWND 10
HRESULT da_wrap_object(HWND, REFIID, void**);
HRESULT acc_compose_hwnd_identity(HWND, LONG, DWORD, BYTE**, DWORD*);
HRESULT create_cursor_object(const IID*, void**);
HRESULT create_caret_object(HWND, const IID*, void**);
HRESULT acc_load_string(UINT, BSTR*);
#endif

int convert_child_id(VARIANT *v);
