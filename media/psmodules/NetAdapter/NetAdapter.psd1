# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Manifest of the NetAdapter module
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    GUID = '4e1f8d2a-93b6-4c7d-8e5f-1a2b3c4d5e33'
    ModuleVersion = '2.0.0.0'
    CompatiblePSEditions = @('Desktop', 'Core')
    PowerShellVersion = '3.0'
    Author = 'LiberNT'
    CompanyName = 'LiberNT'
    Copyright = 'Copyright 2026 LiberNT'
    NestedModules = @('MSFT_NetAdapter.cdxml')
    TypesToProcess = @('NetAdapter.Types.ps1xml')
    FormatsToProcess = @('NetAdapter.Format.ps1xml')
    FunctionsToExport = @('Get-NetAdapter')
    CmdletsToExport = @()
    AliasesToExport = @()
}
