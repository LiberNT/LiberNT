/*
 * HTTPAPI private definitions
 *
 * Copyright 2027 Piery Garot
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

#ifndef __HTTPAPI_PRIVATE_H
#define __HTTPAPI_PRIVATE_H

#define HTTPAPI_LINKAGE
#include "wine/http.h"
#include "winternl.h"
#include "wine/debug.h"

BOOL is_config_initialized(void);
BOOL is_server_initialized(void);
BOOL is_host_name(const WCHAR *name, ULONG length, BOOL allow_numeric);
ULONG canonicalize_url(const WCHAR *url, BOOL prepare, WCHAR **canonical);

#endif
