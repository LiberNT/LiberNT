/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     The permissions code of the registry editor with another security page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <security.c>

void UseEditSecurity(PEDITSECURITY Function)
{
    pfnEditSecurity = Function;
}
