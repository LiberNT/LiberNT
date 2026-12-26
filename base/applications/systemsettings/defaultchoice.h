/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Choose the handler of a file extension from Default apps
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static void
ChooseDefault(SettingsHost *host, const std::wstring &extension)
{
    std::wstring file = L"file" + extension;
    OPENASINFO info = { file.c_str(), NULL, OAIF_ALLOW_REGISTRATION | OAIF_REGISTER_EXT | OAIF_FORCE_REGISTRATION };

    if (SUCCEEDED(SHOpenWithDialog(host->Window(), &info)))
        host->Refresh();
}
