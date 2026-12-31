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

#define IDS_STATE_NORMAL            0x1000
#define IDS_STATE_UNAVAILABLE       0x1001
#define IDS_STATE_SELECTED          0x1002
#define IDS_STATE_FOCUSED           0x1003
#define IDS_STATE_PRESSED           0x1004
#define IDS_STATE_CHECKED           0x1005
#define IDS_STATE_MIXED             0x1006
#define IDS_STATE_READONLY          0x1007
#define IDS_STATE_HOTTRACKED        0x1008
#define IDS_STATE_DEFAULT           0x1009
#define IDS_STATE_EXPANDED          0x100a
#define IDS_STATE_COLLAPSED         0x100b
#define IDS_STATE_BUSY              0x100c
#define IDS_STATE_FLOATING          0x100d
#define IDS_STATE_MARQUEED          0x100e
#define IDS_STATE_ANIMATED          0x100f
#define IDS_STATE_INVISIBLE         0x1010
#define IDS_STATE_OFFSCREEN         0x1011
#define IDS_STATE_SIZEABLE          0x1012
#define IDS_STATE_MOVEABLE          0x1013
#define IDS_STATE_SELFVOICING       0x1014
#define IDS_STATE_FOCUSABLE         0x1015
#define IDS_STATE_SELECTABLE        0x1016
#define IDS_STATE_LINKED            0x1017
#define IDS_STATE_TRAVERSED         0x1018
#define IDS_STATE_MULTISELECTABLE   0x1019
#define IDS_STATE_EXTSELECTABLE     0x101a
#define IDS_STATE_ALERT_LOW         0x101b
#define IDS_STATE_ALERT_MEDIUM      0x101c
#define IDS_STATE_ALERT_HIGH        0x101d
#define IDS_STATE_PROTECTED         0x101e
#define IDS_STATE_HASPOPUP          0x101f

#ifdef __LIBERNT__
#define IDS_CURSOR_UNKNOWN          0x2000
#define IDS_CURSOR_NORMAL           0x2001
#define IDS_CURSOR_EDIT             0x2002
#define IDS_CURSOR_WAIT             0x2003
#define IDS_CURSOR_GRAPHIC          0x2004
#define IDS_CURSOR_UP               0x2005
#define IDS_CURSOR_NWSE_SIZE        0x2006
#define IDS_CURSOR_NESW_SIZE        0x2007
#define IDS_CURSOR_HORIZONTAL_SIZE  0x2008
#define IDS_CURSOR_VERTICAL_SIZE    0x2009
#define IDS_CURSOR_MOVE             0x200a
#define IDS_CURSOR_FORBIDDEN        0x200b
#define IDS_CURSOR_APP_START        0x200c
#define IDS_CURSOR_HELP             0x200d
#define IDS_CURSOR_PEN              0x200e

#define IDS_ACTION_PRESS             0x2010
#define IDS_ACTION_CHECK             0x2011
#define IDS_ACTION_UNCHECK           0x2012
#define IDS_ACTION_TOGGLE            0x2013
#define IDS_ACTION_OPEN              0x2014
#define IDS_ACTION_DOUBLE_CLICK      0x2015
#define IDS_ACTION_CLICK             0x2016
#define IDS_ACTION_EXPAND            0x2017
#define IDS_ACTION_COLLAPSE          0x2018

#define IDS_NC_SYSTEM                0x2020
#define IDS_NC_APPLICATION           0x2021
#define IDS_NC_VERTICAL              0x2022
#define IDS_NC_HORIZONTAL            0x2023
#define IDS_NC_SIZE_BOX              0x2024
#define IDS_NC_IME                   0x2025
#define IDS_NC_MINIMIZE              0x2026
#define IDS_NC_MAXIMIZE              0x2027
#define IDS_NC_RESTORE               0x2028
#define IDS_NC_CONTEXT_HELP          0x2029
#define IDS_NC_CLOSE                 0x202a
#define IDS_NC_LINE_UP               0x202b
#define IDS_NC_LINE_DOWN             0x202c
#define IDS_NC_PAGE_UP               0x202d
#define IDS_NC_PAGE_DOWN             0x202e
#define IDS_NC_POSITION              0x202f
#define IDS_NC_COLUMN_LEFT           0x2030
#define IDS_NC_COLUMN_RIGHT          0x2031
#define IDS_NC_PAGE_LEFT             0x2032
#define IDS_NC_PAGE_RIGHT            0x2033

#define IDS_UPDOWN_MORE              0x2040
#define IDS_UPDOWN_LESS              0x2041
#define IDS_CONTROL_HEADER           0x2042
#define IDS_HOTKEY_NONE             0x2043
#define IDS_MONTHCAL_CONTROL         0x2044
#define IDS_MONTHCAL_NEXT            0x2045
#define IDS_MONTHCAL_PREV            0x2046
#define IDS_MONTHCAL_TODAY           0x2047
#endif
