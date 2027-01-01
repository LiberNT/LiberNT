/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The session options for the host option test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define wcsdup wldap32_wcsdup
#define _strnicmp strncasecmp
#include <stdlib.h>
#include <string.h>
#include <strings.h>
wchar_t *wldap32_wcsdup(const wchar_t *Text);
typedef struct _SOCKET_ADDRESS *PSOCKET_ADDRESS;
#include "dll/win32/wldap32/option.c"
