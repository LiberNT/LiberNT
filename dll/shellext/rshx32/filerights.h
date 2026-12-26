/*
 * PROJECT:     LiberNT Security Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The entries of a file as the security page wants them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* Every right of a file on the page comes with SYNCHRONIZE. An entry may lack it, and an entry that denied it would keep
 * the account from opening the file at all: the page gets it with every entry, and a denial is saved without it. */
VOID
FileRightsToPage(
    _Inout_ PACL Acl);

VOID
FileRightsFromPage(
    _Inout_ PACL Acl);
