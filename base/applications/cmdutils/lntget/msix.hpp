/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packaged applications of the current user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "arp.hpp"

namespace lntget
{

Status EnumerateMsixEntries(std::vector<ArpEntry> &entries);
Status RemoveMsixPackage(const std::wstring &fullName);

} // namespace lntget
