# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Manifest of the DnsClient module
# COPYRIGHT:   Copyright 2026 LiberNT

@{
    GUID = '0b6c9a5e-77d4-4b8f-a3c1-2d9e5f6a7b22'
    ModuleVersion = '1.0.0.0'
    CompatiblePSEditions = @('Desktop', 'Core')
    PowerShellVersion = '3.0'
    Author = 'LiberNT'
    CompanyName = 'LiberNT'
    Copyright = 'Copyright 2026 LiberNT'
    NestedModules = @('MSFT_DNSClientServerAddress.cdxml', 'DnsClient.psm1')
    TypesToProcess = @('DnsClient.Types.ps1xml', 'DnsClient.Resolve.Types.ps1xml')
    FormatsToProcess = @('DnsClient.Format.ps1xml', 'DnsClient.Resolve.Format.ps1xml')
    FunctionsToExport = @('Get-DnsClientServerAddress')
    CmdletsToExport = @('Resolve-DnsName')
    AliasesToExport = @()
}
