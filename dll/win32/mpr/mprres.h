/*
 * Copyright (C) 2004 Juan Lang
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
#ifndef __WINE_MPRRES_H__
#define __WINE_MPRRES_H__

#include <windef.h>
#include <winuser.h>

#define IDS_ENTIRENETWORK 1

#define IDD_PROXYDLG     0x400

#define IDC_PROXY        0x401
#define IDC_REALM        0x402
#define IDC_USERNAME     0x403
#define IDC_PASSWORD     0x404
#define IDC_SAVEPASSWORD 0x405
#define IDC_EXPLAIN      0x406

/* wnetdlg.c: the Map Network Drive and Disconnect Network Drive dialogs */
#define IDD_MAPDRIVE        0x410
#define IDC_MAP_DRIVE       0x411
#define IDC_MAP_PATH        0x412
#define IDC_MAP_RECONNECT   0x413
#define IDC_MAP_CREDENTIALS 0x414

#define IDD_DISCONNECTDRIVE 0x420
#define IDC_DISC_LIST       0x421

#endif /* ndef __WINE_MPRRES_H__ */
