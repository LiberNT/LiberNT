# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test-NetConnection and Get-NetIPConfiguration of the NetTCPIP module
# COPYRIGHT:   Copyright 2026 LiberNT

Set-StrictMode -Version 2

class TestNetConnectionResult
{
    [string]$ComputerName
    [System.Net.IPAddress]$RemoteAddress
    [System.Net.IPAddress[]]$ResolvedAddresses
    [bool]$PingSucceeded
    [System.Net.NetworkInformation.PingReply]$PingReplyDetails
    [System.Net.Sockets.Socket]$TcpClientSocket
    [bool]$TcpTestSucceeded
    [uint32]$RemotePort
    [string[]]$TraceRoute
    [bool]$Detailed
    [string]$InterfaceAlias
    [uint32]$InterfaceIndex
    [string]$InterfaceDescription
    [Microsoft.Management.Infrastructure.CimInstance]$NetAdapter
    [Microsoft.Management.Infrastructure.CimInstance]$NetRoute
    [Microsoft.Management.Infrastructure.CimInstance]$SourceAddress
    [bool]$NameResolutionSucceeded
    [object]$BasicNameResolution
    [object]$LLMNRNetbiosRecords
    [object]$DNSOnlyRecords
    [object]$AllNameResolutionResults
    [bool]$IsAdmin
    [string]$NetworkIsolationContext
    [Microsoft.Management.Infrastructure.CimInstance[]]$MatchingIPsecRules
}

class NetIPConfiguration
{
    [string]$ComputerName
    [string]$InterfaceAlias
    [int]$InterfaceIndex
    [string]$InterfaceDescription
    [int]$CompartmentId
    [Microsoft.Management.Infrastructure.CimInstance]$NetAdapter
    [Microsoft.Management.Infrastructure.CimInstance]$NetCompartment
    [Microsoft.Management.Infrastructure.CimInstance]$NetIPv6Interface
    [Microsoft.Management.Infrastructure.CimInstance]$NetIPv4Interface
    [Microsoft.Management.Infrastructure.CimInstance]$NetProfile
    [Microsoft.Management.Infrastructure.CimInstance[]]$AllIPAddresses
    [Microsoft.Management.Infrastructure.CimInstance[]]$IPv6Address
    [Microsoft.Management.Infrastructure.CimInstance[]]$IPv6TemporaryAddress
    [Microsoft.Management.Infrastructure.CimInstance[]]$IPv6LinkLocalAddress
    [Microsoft.Management.Infrastructure.CimInstance[]]$IPv4Address
    [Microsoft.Management.Infrastructure.CimInstance[]]$IPv6DefaultGateway
    [Microsoft.Management.Infrastructure.CimInstance[]]$IPv4DefaultGateway
    [Microsoft.Management.Infrastructure.CimInstance[]]$DNSServer
    [bool]$Detailed
}

$CommonPorts = @{ HTTP = 80; RDP = 3389; SMB = 445; WINRM = 5985 }

function Resolve-TargetAddress
{
    param([string]$ComputerName, [ref]$Result)

    $Address = $null
    if ([System.Net.IPAddress]::TryParse($ComputerName, [ref]$Address))
    {
        $Result.Value.ResolvedAddresses = @($Address)
        $Result.Value.NameResolutionSucceeded = $true
        try
        {
            $Entry = [System.Net.Dns]::GetHostEntry($Address)
            $Result.Value.BasicNameResolution = $Entry
            $Result.Value.AllNameResolutionResults = $Entry
        }
        catch
        {
        }
        return $Address
    }
    try
    {
        $Entry = [System.Net.Dns]::GetHostEntry($ComputerName)
    }
    catch
    {
        Write-Warning "Name resolution of $ComputerName failed"
        return $null
    }
    $Result.Value.NameResolutionSucceeded = $true
    $Result.Value.BasicNameResolution = $Entry
    $Result.Value.AllNameResolutionResults = $Entry
    $Result.Value.ResolvedAddresses = @($Entry.AddressList)
    $Preferred = @($Entry.AddressList | Where-Object { $_.AddressFamily -eq 'InterNetwork' })
    if ($Preferred.Count -eq 0)
    {
        $Preferred = @($Entry.AddressList)
    }
    if ($Preferred.Count -eq 0)
    {
        Write-Warning "Name resolution of $ComputerName failed"
        return $null
    }
    return $Preferred[0]
}

function Get-SourceAddress
{
    param([System.Net.IPAddress]$Address)

    $Socket = New-Object System.Net.Sockets.Socket($Address.AddressFamily, [System.Net.Sockets.SocketType]::Dgram, [System.Net.Sockets.ProtocolType]::Udp)
    try
    {
        $Socket.Connect($Address, 9)
        return $Socket.LocalEndPoint.Address
    }
    catch
    {
        return $null
    }
    finally
    {
        $Socket.Dispose()
    }
}

function Test-PrefixMatch
{
    param([System.Net.IPAddress]$Address, [string]$Prefix)

    $Parts = $Prefix.Split('/')
    $Network = [System.Net.IPAddress]::Parse($Parts[0])
    $Length = [int]$Parts[1]
    if ($Network.AddressFamily -ne $Address.AddressFamily)
    {
        return $false
    }
    $Left = $Address.GetAddressBytes()
    $Right = $Network.GetAddressBytes()
    for ($Bit = 0; $Bit -lt $Length; $Bit++)
    {
        $Mask = 0x80 -shr ($Bit % 8)
        if (($Left[[math]::Floor($Bit / 8)] -band $Mask) -ne ($Right[[math]::Floor($Bit / 8)] -band $Mask))
        {
            return $false
        }
    }
    return $true
}

function Find-Route
{
    param([System.Net.IPAddress]$Address, [uint32]$InterfaceIndex)

    $Best = $null
    $BestLength = -1
    foreach ($Route in @(Get-NetRoute -InterfaceIndex $InterfaceIndex -ErrorAction SilentlyContinue))
    {
        $Length = [int]$Route.DestinationPrefix.Split('/')[1]
        if ($Length -gt $BestLength -and (Test-PrefixMatch $Address $Route.DestinationPrefix))
        {
            $Best = $Route
            $BestLength = $Length
        }
    }
    return $Best
}

function Test-NetConnection
{
    [CmdletBinding(DefaultParameterSetName = 'ICMP')]
    param(
        [Parameter(ParameterSetName = 'NetRouteDiagnostics', Position = 0, ValueFromPipeline = $true, ValueFromPipelineByPropertyName = $true)]
        [Parameter(ParameterSetName = 'RemotePort', Position = 0, ValueFromPipeline = $true, ValueFromPipelineByPropertyName = $true)]
        [Parameter(ParameterSetName = 'CommonTCPPort', Position = 0, ValueFromPipeline = $true, ValueFromPipelineByPropertyName = $true)]
        [Parameter(ParameterSetName = 'ICMP', Position = 0, ValueFromPipeline = $true, ValueFromPipelineByPropertyName = $true)]
        [Alias('RemoteAddress', 'cn')]
        [string]$ComputerName = 'internetbeacon.msedge.net',

        [Parameter(ParameterSetName = 'ICMP')]
        [switch]$TraceRoute,

        [Parameter(ParameterSetName = 'ICMP')]
        [ValidateRange(1, 120)]
        [int]$Hops = 30,

        [Parameter(ParameterSetName = 'CommonTCPPort', Mandatory = $true, Position = 1)]
        [ValidateSet('HTTP', 'RDP', 'SMB', 'WINRM')]
        [string]$CommonTCPPort,

        [Parameter(ParameterSetName = 'RemotePort', Mandatory = $true, ValueFromPipelineByPropertyName = $true)]
        [Alias('RemotePort')]
        [ValidateRange(1, 65535)]
        [int]$Port,

        [Parameter(ParameterSetName = 'NetRouteDiagnostics', Mandatory = $true)]
        [switch]$DiagnoseRouting,

        [Parameter(ParameterSetName = 'NetRouteDiagnostics')]
        [string]$ConstrainSourceAddress,

        [Parameter(ParameterSetName = 'NetRouteDiagnostics')]
        [uint32]$ConstrainInterface,

        [ValidateSet('Quiet', 'Detailed')]
        [string]$InformationLevel = 'Standard'
    )

    process
    {
        if ($PSCmdlet.ParameterSetName -eq 'NetRouteDiagnostics')
        {
            throw [System.NotSupportedException]::new('Test-NetConnection -DiagnoseRouting is not supported.')
        }
        $Result = [TestNetConnectionResult]::new()
        $Result.ComputerName = $ComputerName
        $Result.Detailed = $InformationLevel -eq 'Detailed'
        $Result.IsAdmin = ([System.Security.Principal.WindowsPrincipal][System.Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([System.Security.Principal.WindowsBuiltInRole]::Administrator)
        $Address = Resolve-TargetAddress $ComputerName ([ref]$Result)
        if ($null -eq $Address)
        {
            if ($InformationLevel -eq 'Quiet')
            {
                return $false
            }
            return $Result
        }
        $Result.RemoteAddress = $Address
        $Source = Get-SourceAddress $Address
        if ($null -ne $Source)
        {
            $Text = $Source.ToString()
            $Local = @(Get-NetIPAddress -ErrorAction SilentlyContinue | Where-Object { $_.IPAddress -eq $Text -or $_.IPAddress.Split('%')[0] -eq $Text })
            if ($Local.Count -gt 0)
            {
                $Result.SourceAddress = $Local[0]
                $Result.InterfaceAlias = $Local[0].InterfaceAlias
                $Result.InterfaceIndex = [uint32]$Local[0].InterfaceIndex
                $Result.NetAdapter = Get-NetAdapter -InterfaceIndex $Local[0].InterfaceIndex -ErrorAction SilentlyContinue
                if ($null -ne $Result.NetAdapter)
                {
                    $Result.InterfaceDescription = $Result.NetAdapter.InterfaceDescription
                }
                $Result.NetRoute = Find-Route $Address $Local[0].InterfaceIndex
            }
            if ($Source.Equals([System.Net.IPAddress]::Loopback) -or $Source.Equals([System.Net.IPAddress]::IPv6Loopback))
            {
                $Result.NetworkIsolationContext = 'Loopback'
            }
            else
            {
                $Result.NetworkIsolationContext = 'Private Network'
            }
        }
        if ($PSCmdlet.ParameterSetName -eq 'CommonTCPPort')
        {
            $Port = $CommonPorts[$CommonTCPPort]
        }
        $Tcp = $PSCmdlet.ParameterSetName -eq 'CommonTCPPort' -or $PSCmdlet.ParameterSetName -eq 'RemotePort'
        if ($Tcp)
        {
            $Result.RemotePort = [uint32]$Port
            $Socket = New-Object System.Net.Sockets.Socket($Address.AddressFamily, [System.Net.Sockets.SocketType]::Stream, [System.Net.Sockets.ProtocolType]::Tcp)
            try
            {
                $Socket.Connect($Address, $Port)
                $Result.TcpTestSucceeded = $true
                $Result.TcpClientSocket = $Socket
            }
            catch
            {
                $Socket.Dispose()
                Write-Warning "TCP connect to ($Address : $Port) failed"
            }
        }
        if (-not $Tcp -or -not $Result.TcpTestSucceeded)
        {
            $Ping = New-Object System.Net.NetworkInformation.Ping
            try
            {
                $Reply = $Ping.Send($Address)
                $Result.PingReplyDetails = $Reply
                $Result.PingSucceeded = $Reply.Status -eq 'Success'
                if (-not $Result.PingSucceeded)
                {
                    Write-Warning "Ping to $Address failed with status: $($Reply.Status)"
                }
            }
            catch
            {
                Write-Warning "Ping to $Address failed with status: $($_.Exception.InnerException.Message)"
            }
            if ($TraceRoute)
            {
                $Path = New-Object System.Collections.Generic.List[string]
                for ($Ttl = 1; $Ttl -le $Hops; $Ttl++)
                {
                    $Options = New-Object System.Net.NetworkInformation.PingOptions($Ttl, $true)
                    try
                    {
                        $Hop = $Ping.Send($Address, 4000, (New-Object byte[] 32), $Options)
                    }
                    catch
                    {
                        $Hop = $null
                    }
                    if ($null -eq $Hop -or $Hop.Status -eq 'TimedOut')
                    {
                        $Path.Add('0.0.0.0')
                        continue
                    }
                    $Path.Add($Hop.Address.ToString())
                    if ($Hop.Status -eq 'Success')
                    {
                        break
                    }
                }
                $Result.TraceRoute = $Path.ToArray()
            }
            $Ping.Dispose()
        }
        if ($InformationLevel -eq 'Quiet')
        {
            if ($Tcp)
            {
                return $Result.TcpTestSucceeded
            }
            return $Result.PingSucceeded
        }
        return $Result
    }
}

function Get-NetIPConfiguration
{
    [CmdletBinding(DefaultParameterSetName = 'Alias')]
    param(
        [Parameter(ParameterSetName = 'Alias', Position = 0, ValueFromPipelineByPropertyName = $true)]
        [Alias('ifAlias')]
        [string]$InterfaceAlias,

        [Parameter(ParameterSetName = 'Index', Mandatory = $true, ValueFromPipelineByPropertyName = $true)]
        [Alias('ifIndex')]
        [int]$InterfaceIndex,

        [Parameter(ParameterSetName = 'All', Mandatory = $true)]
        [Alias('IncludeAllInterfaces')]
        [switch]$All,

        [Alias('IncludeAllCompartments')]
        [switch]$AllCompartments,

        [int]$CompartmentId,

        [switch]$Detailed,

        [Alias('PSComputerName', 'ComputerName')]
        [Microsoft.Management.Infrastructure.CimSession]$CimSession
    )

    process
    {
        $Session = @{}
        if ($CimSession)
        {
            $Session.CimSession = $CimSession
        }
        $Adapters = @(Get-NetAdapter @Session -ErrorAction SilentlyContinue)
        switch ($PSCmdlet.ParameterSetName)
        {
            'Alias'
            {
                if ($InterfaceAlias)
                {
                    $Adapters = @($Adapters | Where-Object { $_.Name -like $InterfaceAlias })
                    if ($Adapters.Count -eq 0)
                    {
                        $null = Get-NetIPInterface @Session -InterfaceAlias $InterfaceAlias -ErrorAction Stop
                        return
                    }
                }
                else
                {
                    $Adapters = @($Adapters | Where-Object { $_.MediaConnectState -eq 1 })
                }
            }
            'Index'
            {
                $Adapters = @($Adapters | Where-Object { $_.InterfaceIndex -eq $InterfaceIndex })
                if ($Adapters.Count -eq 0)
                {
                    $null = Get-NetIPInterface @Session -InterfaceIndex $InterfaceIndex -ErrorAction Stop
                    return
                }
            }
        }
        $Computer = [System.Environment]::MachineName
        foreach ($Adapter in $Adapters)
        {
            $Index = $Adapter.InterfaceIndex
            $Addresses = @(Get-NetIPAddress @Session -InterfaceIndex $Index -ErrorAction SilentlyContinue)
            $Routes = @(Get-NetRoute @Session -InterfaceIndex $Index -ErrorAction SilentlyContinue)
            $Interfaces = @(Get-NetIPInterface @Session -InterfaceIndex $Index -ErrorAction SilentlyContinue)
            $Dns = @(Get-DnsClientServerAddress @Session -InterfaceIndex $Index -ErrorAction SilentlyContinue | Where-Object { $_.ServerAddresses.Count -gt 0 })
            $IPv6 = @($Addresses | Where-Object { $_.AddressFamily -eq 23 })
            $ConnectionProfile = $null
            if (Get-Command Get-NetConnectionProfile -ErrorAction SilentlyContinue)
            {
                $ConnectionProfile = @(Get-NetConnectionProfile @Session -InterfaceIndex $Index -ErrorAction SilentlyContinue) | Select-Object -First 1
            }
            [NetIPConfiguration]@{
                ComputerName = $Computer
                InterfaceAlias = $Adapter.Name
                InterfaceIndex = [int]$Index
                InterfaceDescription = $Adapter.InterfaceDescription
                CompartmentId = 1
                NetAdapter = $Adapter
                NetCompartment = $null
                NetIPv6Interface = @($Interfaces | Where-Object { $_.AddressFamily -eq 23 }) | Select-Object -First 1
                NetIPv4Interface = @($Interfaces | Where-Object { $_.AddressFamily -eq 2 }) | Select-Object -First 1
                NetProfile = $ConnectionProfile
                AllIPAddresses = $Addresses
                IPv6Address = @($IPv6 | Where-Object { $_.PrefixOrigin -ne 2 -and $_.SuffixOrigin -ne 5 })
                IPv6TemporaryAddress = @($IPv6 | Where-Object { $_.SuffixOrigin -eq 5 })
                IPv6LinkLocalAddress = @($IPv6 | Where-Object { $_.PrefixOrigin -eq 2 })
                IPv4Address = @($Addresses | Where-Object { $_.AddressFamily -eq 2 })
                IPv6DefaultGateway = @($Routes | Where-Object { $_.DestinationPrefix -eq '::/0' })
                IPv4DefaultGateway = @($Routes | Where-Object { $_.DestinationPrefix -eq '0.0.0.0/0' })
                DNSServer = $Dns
                Detailed = [bool]$Detailed
            }
        }
    }
}
