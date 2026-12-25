/*
 * PROJECT:     LiberNT image tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check for legacy LLVMpipe MSI registrations before upgrading
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

function checkLegacyGraphics()
{
    var codes = [
        "{A72FFC6C-DF05-576D-B601-ED13844B72A9}",
        "{6314E85C-7C6B-57D1-95AB-A2DDBBFA5570}",
        "{C8E0FCC4-51A5-5E04-AA60-FA0FF17485B9}"
    ];
    var installer = WScript.CreateObject("WindowsInstaller.Installer");
    for (var i = 0; i < codes.length; i++)
    {
        if (installer.RelatedProducts(codes[i]).Count > 0)
        {
            WScript.Echo("Legacy LiberNT LLVMpipe MSI detected. Back up your files and perform a clean installation instead of upgrading.");
            return 2;
        }
    }
    WScript.Echo("Windows Installer reported no known LiberNT LLVMpipe MSI.");
    return 0;
}

var status = 1;
try
{
    status = checkLegacyGraphics();
}
catch (error)
{
    WScript.Echo("Unable to check Windows Installer registrations. MSI status is unknown.");
}
WScript.Quit(status);
