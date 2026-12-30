/*
 * Copyright 2019 Alistair Leslie-Hughes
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

#define IDD_PROVIDER        1000
#define IDC_BTN_NEXT        1001
#define IDC_LST_CONNECTIONS 1002
#define IDS_PROVIDER_TITLE  1003
#define IDS_PROVIDER_ERROR  1004
#define IDS_PROVIDER_NOT_AVAIL 1005

#define IDS_PROPSHEET_TITLE 2000
#define IDS_COL_PROVIDER    2001
#define IDS_PERM_READ           2002
#define IDS_PERM_READWRITE      2003
#define IDS_PERM_SHAREDENYNONE  2004
#define IDS_PERM_SHAREDENYREAD  2005
#define IDS_PERM_SHAREDENYWRITE 2006
#define IDS_PERM_SHAREEXCLUSIVE 2007
#define IDS_PERM_WRITE          2008

#define IDD_CONNECTION        3000
#define IDC_BTN_EDIT          3001
#define IDC_RDO_SRC_NAME      3002
#define IDC_CBO_NAMES         3003
#define IDC_BTN_REFRESH       3004
#define IDC_BTN_CONNECTION    3005
#define IDC_EDT_CONNECTION    3006
#define IDC_BTN_BUILD         3007
#define IDC_EDT_NAME          3008
#define IDC_EDT_PASSWORD      3009
#define IDC_CHK_BLANK         3010
#define IDC_CHK_SAVE_PASS     3011
#define IDC_CBO_INITIAL       3012
#define IDC_BTN_TEST          3013
#define IDC_LBL_SOURCE        3014
#define IDC_LBL_LOGIN         3015
#define IDC_LBL_INITIAL       3016
#define IDC_LBL_CONNECTION    3017

#define IDD_ADVANCED          4000
#define IDC_CBO_LEVEL         4001
#define IDC_CBO_PROTECTION    4002
#define IDC_EDT_TIMEOUT       4003
#define IDC_LST_PERMISSIONS   4004
#define IDC_GRP_NETWORK       4005
#define IDC_LBL_LEVEL         4006
#define IDC_LBL_PROTECTION    4007

#define IDD_ALL               5010
#define IDC_BTN_EDIT_ALL      5011
#define IDC_LST_PROPERTIES    5012
#define IDS_COL_NAME          5013
#define IDS_COL_VALUE         5014

#ifdef __LIBERNT__
#define IDS_ERROR_SOURCE             6000
#define IDS_ERROR_BADINITSTRING      6001
#define IDS_ERROR_PROPERTIES         6002
#define IDS_ERROR_MISMATCHEDPROVIDER 6003
#define IDS_PROPERTY_SERVICES        6004
#define IDS_PROPERTY_PERSIST         6005
#define IDS_OLEDB_ERROR              6400

#define IDS_LINK_TEST_FAILED         6010
#define IDS_LINK_TEST_SUCCEEDED      6011
#define IDS_LINK_CATALOGS_FAILED     6012
#define IDS_LINK_BAD_VALUE           6013
#define IDS_FILE_TITLE               6014
#define IDS_FILE_TITLE_BROWSE        6015
#define IDS_FILE_FILTER              6016
#define IDS_FILE_FILTER_LINKS        6017
#define IDS_LINK_REJECTED            6018
#define IDS_LINK_REJECTED_TEST       6019

#define IDD_LINK_PROVIDER          7000
#define IDD_LINK_CONNECTION        7001
#define IDD_LINK_ADVANCED          7002
#define IDD_LINK_ALL               7003
#define IDD_LINK_VALUE_TEXT        7004
#define IDD_LINK_VALUE_LIST        7005
#define IDD_LINK_VALUE_ACCESS      7006

#define IDC_LINK_PROVIDERS         1000
#define IDC_LINK_NEXT              233
#define IDC_LINK_SOURCE_LABEL      1024
#define IDC_LINK_SOURCE            1023
#define IDC_LINK_LOCATION_LABEL    245
#define IDC_LINK_LOCATION          244
#define IDC_LINK_SPECIFIC          1037
#define IDC_LINK_INTEGRATED        1038
#define IDC_LINK_USER_LABEL        1028
#define IDC_LINK_USER              1027
#define IDC_LINK_PASSWORD_LABEL    1030
#define IDC_LINK_PASSWORD          1029
#define IDC_LINK_BLANK             1056
#define IDC_LINK_SAVE              236
#define IDC_LINK_CATALOG_LABEL     243
#define IDC_LINK_CATALOG           242
#define IDC_LINK_TEST              1055
#define IDC_LINK_LEVEL_LABEL       1048
#define IDC_LINK_LEVEL             1047
#define IDC_LINK_PROTECTION_LABEL  1050
#define IDC_LINK_PROTECTION        1049
#define IDC_LINK_TIMEOUT           1043
#define IDC_LINK_ACCESS            1012
#define IDC_LINK_PROPERTIES        215
#define IDC_LINK_EDIT              231
#define IDC_VALUE_NAME             1002
#define IDC_VALUE                  217
#define IDC_VALUE_RESET            232
#endif
