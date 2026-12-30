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

#ifdef __LIBERNT__
/* wnetdlg.c */
#define IDD_MAPDRIVE            0x410
#define IDC_MAP_DRIVE           0x411
#define IDC_MAP_PATH            0x412
#define IDC_MAP_RECONNECT       0x413
#define IDC_MAP_CREDENTIALS     0x414
#define IDC_MAP_DRIVE_LABEL     0x415
#define IDC_MAP_PATH_LABEL      0x416
#define IDC_MAP_EXAMPLE         0x417
#define IDC_MAP_STATUS          0x418

#define IDD_DISCONNECTDRIVE     0x420
#define IDC_DISC_LIST           0x421
#define IDC_DISC_LABEL          0x422

#define IDS_MAP_TITLE           100
#define IDS_MAP_DRIVE           101
#define IDS_MAP_FOLDER          102
#define IDS_MAP_EXAMPLE         103
#define IDS_MAP_RECONNECT       104
#define IDS_MAP_ACCOUNT         105
#define IDS_MAP_FINISH          106
#define IDS_DRIVE_CANCEL        107
#define IDS_DRIVE_OK            108
#define IDS_MAP_NO_LETTER       109
#define IDS_MAP_NO_FOLDER       110
#define IDS_MAP_CONNECTING      111
#define IDS_MAP_FAILED          112
#define IDS_DISC_TITLE          113
#define IDS_DISC_LIST           114
#define IDS_DISC_NONE           115
#define IDS_DISC_FAILED         116
#define IDS_DISC_OPEN_FILES     117
#define IDS_DRIVE_DIRECTION     118

#endif
#endif /* ndef __WINE_MPRRES_H__ */
