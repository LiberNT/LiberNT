/*
 * Copyright 2007 Robert Shearman (for CodeWeavers)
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

#include <windef.h>
#include <winuser.h>

#ifndef __LIBERNT__
#define IDD_CREDDIALOG      100
#endif
#define IDC_USERNAME        101
#define IDC_PASSWORD        102
#define IDC_MESSAGE         103
#define IDC_SAVE            104
#ifdef __LIBERNT__
#define IDC_SHOW            105
#define IDC_STATUS          106
#define IDC_HEADING         107

#else

#define IDB_BANNER          200

#define IDS_TITLEFORMAT     300
#define IDS_MESSAGEFORMAT   301
#define IDS_INCORRECTPASSWORDTITLE  302
#define IDS_INCORRECTPASSWORD       303
#define IDS_CAPSLOCKON      304
#endif
#define IDS_CAPSLOCKONTITLE 305
#ifdef __LIBERNT__
#define IDS_CMDLINE_USERNAME        310
#define IDS_CMDLINE_EXISTING        311
#define IDS_CMDLINE_PASSWORD        312
#define IDS_CMDLINE_USER_PASSWORD   313
#define IDS_CMDLINE_SAVE            314
#define IDS_CMDLINE_INVALID_USER    315
#define IDS_LOGON_TITLE             320
#define IDS_LOGON_HEADING           321
#define IDS_LOGON_MESSAGE           322
#define IDS_LOGON_USER              323
#define IDS_LOGON_PASSWORD          324
#define IDS_LOGON_SHOW              325
#define IDS_LOGON_HIDE              326
#define IDS_LOGON_SAVE              327
#define IDS_LOGON_OK                328
#define IDS_LOGON_CANCEL            329
#define IDS_LOGON_CLOSE             330
#define IDS_LOGON_CONNECTING        331
#define IDS_LOGON_ERROR             332
#define IDS_LOGON_DIRECTION         333
#define IDS_WHY_PASSWORD            334
#define IDS_WHY_DENIED              335
#define IDS_WHY_GUEST               336
#define IDS_WHY_RESTRICTED          337
#define IDS_WHY_BLANK               338
#define IDS_WHY_EXPIRED             339
#define IDS_WHY_DISABLED            340
#define IDS_WHY_LOCKED              341
#define IDS_WHY_NAME                342
#define IDS_WHY_NO_ANSWER           343
#define IDS_WHY_LOST                344
#define IDS_WHY_CONFLICT            345
#define IDS_WHY_NO_SHARE            346
#endif
