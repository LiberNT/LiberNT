/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The annotations of the SDK without the one that is a keyword of the host's C++ compiler: NULL is __null there
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include_next <sal.h>
#ifdef __cplusplus
#undef __null
#endif
