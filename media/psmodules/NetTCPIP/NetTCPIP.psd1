# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Manifest of the NetTCPIP module
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    GUID = '6a7e0d93-2c36-4f2b-9d0e-6b1f0c7a4e11'
    ModuleVersion = '1.0.0.0'
    CompatiblePSEditions = @('Desktop', 'Core')
    PowerShellVersion = '3.0'
    Author = 'LiberNT'
    CompanyName = 'LiberNT'
    Copyright = 'Copyright 2026 LiberNT'
    NestedModules = @('MSFT_NetIPAddress.cdxml', 'MSFT_NetIPInterface.cdxml', 'MSFT_NetRoute.cdxml', 'MSFT_NetNeighbor.cdxml', 'MSFT_NetTCPConnection.cdxml', 'MSFT_NetUDPEndpoint.cdxml', 'NetTCPIP.psm1')
    TypesToProcess = @('NetTCPIP.Types.ps1xml')
    FormatsToProcess = @('NetTCPIP.Format.ps1xml', 'NetTCPIP.Scripts.Format.ps1xml')
    FunctionsToExport = @('Get-NetIPAddress', 'Get-NetIPInterface', 'Get-NetRoute', 'Get-NetNeighbor', 'Get-NetTCPConnection', 'Get-NetUDPEndpoint', 'Get-NetIPConfiguration', 'Test-NetConnection')
    CmdletsToExport = @()
    AliasesToExport = @()
}
