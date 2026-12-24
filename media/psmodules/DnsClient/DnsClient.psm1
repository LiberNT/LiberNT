# PROJECT:     LiberNT PowerShell modules
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Resolve-DnsName of the DnsClient module
# COPYRIGHT:   Copyright 2026 LiberNT

Set-StrictMode -Version 2

if (-not ('Microsoft.DnsClient.Commands.LiberNTDnsQuery' -as [type]))
{
    $DnsTypes = Add-Type -PassThru -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Management.Automation;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;

namespace Microsoft.DnsClient.Commands
{
    public enum RecordType : ushort
    {
        UNKNOWN = 0, A_AAAA = 0, A = 1, NS = 2, MD = 3, MF = 4, CNAME = 5, SOA = 6, MB = 7, MG = 8, MR = 9,
        NULL = 10, WKS = 11, PTR = 12, HINFO = 13, MINFO = 14, MX = 15, TXT = 16, RP = 17, AFSDB = 18,
        X25 = 19, ISDN = 20, RT = 21, AAAA = 28, SRV = 33, DNAME = 39, OPT = 41, DS = 43, RRSIG = 46,
        NSEC = 47, DNSKEY = 48, DHCID = 49, NSEC3 = 50, NSEC3PARAM = 51, ANY = 255, ALL = 255, WINS = 65281
    }

    public enum DNSCharset { Unknown = 0, Unicode = 1, Utf8 = 2, Ansi = 3 }

    public enum DNSSection { Question = 0, Answer = 1, Authority = 2, Additional = 3 }

    public enum IpProtocol : byte { TCP = 6, UDP = 17 }

    public class DnsRecord
    {
        public string Name;
        public RecordType Type;
        public DNSCharset CharacterSet;
        public DNSSection Section;
        public ushort DataLength;
        public uint TTL;
    }

    public class DnsRecord_A : DnsRecord { public string IP4Address; }
    public class DnsRecord_AAAA : DnsRecord { public string IP6Address; }
    public class DnsRecord_PTR : DnsRecord { public string NameHost; }
    public class DnsRecord_MX : DnsRecord { public string NameExchange; public ushort Preference; }
    public class DnsRecord_SRV : DnsRecord { public string NameTarget; public ushort Priority; public ushort Weight; public ushort Port; }
    public class DnsRecord_TXT : DnsRecord { public string[] Strings; }
    public class DnsRecord_MINFO : DnsRecord { public string NameMailbox; public string NameErrorsMailbox; }
    public class DnsRecord_NULL : DnsRecord { public byte[] Data; }
    public class DnsRecord_WKS : DnsRecord { public string IP4Address; public IpProtocol Protocol; public byte[] Bitmask; }
    public class DnsRecord_Default : DnsRecord { public byte[] Data; }

    public class DnsRecord_SOA : DnsRecord
    {
        public string PrimaryServer;
        public string NameAdministrator;
        public uint SerialNumber;
        public uint TimeToZoneRefresh;
        public uint TimeToZoneFailureRetry;
        public uint TimeToExpiration;
        public uint DefaultTTL;
    }

    public static class LiberNTDnsQuery
    {
        [DllImport("dnsapi.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern int DnsQuery_W(string Name, ushort Type, uint Options, IntPtr Extra, out IntPtr Results, IntPtr Reserved);

        [DllImport("dnsapi.dll", ExactSpelling = true)]
        private static extern void DnsRecordListFree(IntPtr List, int FreeType);

        private static string Text(IntPtr Pointer)
        {
            return Pointer == IntPtr.Zero ? null : Marshal.PtrToStringUni(Pointer);
        }

        private static byte[] Bytes(IntPtr Pointer, int Count)
        {
            byte[] Buffer = new byte[Count < 0 ? 0 : Count];
            if (Buffer.Length != 0)
            {
                Marshal.Copy(Pointer, Buffer, 0, Buffer.Length);
            }
            return Buffer;
        }

        private static DnsRecord Decode(IntPtr Record)
        {
            int P = IntPtr.Size;
            ushort Type = (ushort)Marshal.ReadInt16(Record, 2 * P);
            ushort Length = (ushort)Marshal.ReadInt16(Record, 2 * P + 2);
            uint Flags = (uint)Marshal.ReadInt32(Record, 2 * P + 4);
            IntPtr Data = Record + 2 * P + 16;
            DnsRecord Result;

            switch (Type)
            {
            case 1:
                Result = new DnsRecord_A { IP4Address = new IPAddress(Bytes(Data, 4)).ToString() };
                break;
            case 28:
                Result = new DnsRecord_AAAA { IP6Address = new IPAddress(Bytes(Data, 16)).ToString() };
                break;
            case 2: case 3: case 4: case 5: case 7: case 8: case 9: case 12: case 39:
                Result = new DnsRecord_PTR { NameHost = Text(Marshal.ReadIntPtr(Data)) };
                break;
            case 15: case 18: case 21:
                Result = new DnsRecord_MX { NameExchange = Text(Marshal.ReadIntPtr(Data)), Preference = (ushort)Marshal.ReadInt16(Data, P) };
                break;
            case 33:
                Result = new DnsRecord_SRV
                {
                    NameTarget = Text(Marshal.ReadIntPtr(Data)),
                    Priority = (ushort)Marshal.ReadInt16(Data, P),
                    Weight = (ushort)Marshal.ReadInt16(Data, P + 2),
                    Port = (ushort)Marshal.ReadInt16(Data, P + 4)
                };
                break;
            case 13: case 16: case 19: case 20:
            {
                int Count = Marshal.ReadInt32(Data);
                string[] Strings = new string[Count];
                for (int Index = 0; Index < Count; Index++)
                {
                    Strings[Index] = Text(Marshal.ReadIntPtr(Data, P + Index * P));
                }
                Result = new DnsRecord_TXT { Strings = Strings };
                break;
            }
            case 14: case 17:
                Result = new DnsRecord_MINFO { NameMailbox = Text(Marshal.ReadIntPtr(Data)), NameErrorsMailbox = Text(Marshal.ReadIntPtr(Data, P)) };
                break;
            case 6:
                Result = new DnsRecord_SOA
                {
                    PrimaryServer = Text(Marshal.ReadIntPtr(Data)),
                    NameAdministrator = Text(Marshal.ReadIntPtr(Data, P)),
                    SerialNumber = (uint)Marshal.ReadInt32(Data, 2 * P),
                    TimeToZoneRefresh = (uint)Marshal.ReadInt32(Data, 2 * P + 4),
                    TimeToZoneFailureRetry = (uint)Marshal.ReadInt32(Data, 2 * P + 8),
                    TimeToExpiration = (uint)Marshal.ReadInt32(Data, 2 * P + 12),
                    DefaultTTL = (uint)Marshal.ReadInt32(Data, 2 * P + 16)
                };
                break;
            case 10:
                Result = new DnsRecord_NULL { Data = Bytes(Data + 4, Marshal.ReadInt32(Data)) };
                break;
            case 11:
                Result = new DnsRecord_WKS
                {
                    IP4Address = new IPAddress(Bytes(Data, 4)).ToString(),
                    Protocol = (IpProtocol)Marshal.ReadByte(Data, 4),
                    Bitmask = Bytes(Data + 5, Length - 5)
                };
                break;
            default:
                Result = new DnsRecord_Default { Data = Bytes(Data, Length) };
                break;
            }
            Result.Name = Text(Marshal.ReadIntPtr(Record, P));
            Result.Type = (RecordType)Type;
            Result.Section = (DNSSection)(Flags & 3);
            Result.CharacterSet = (DNSCharset)((Flags >> 3) & 3);
            Result.DataLength = Length;
            Result.TTL = (uint)Marshal.ReadInt32(Record, 2 * P + 8);
            return Result;
        }

        public static int Query(string Name, ushort Type, uint Options, string[] Servers, List<DnsRecord> Records)
        {
            IntPtr Extra = IntPtr.Zero;
            IntPtr Results;
            int Status;

            try
            {
                if (Servers != null && Servers.Length != 0)
                {
                    Extra = Marshal.AllocHGlobal(4 + 4 * Servers.Length);
                    Marshal.WriteInt32(Extra, Servers.Length);
                    for (int Index = 0; Index < Servers.Length; Index++)
                    {
                        Marshal.Copy(IPAddress.Parse(Servers[Index]).GetAddressBytes(), 0, Extra + 4 + 4 * Index, 4);
                    }
                }
                Status = DnsQuery_W(Name, Type, Options, Extra, out Results, IntPtr.Zero);
            }
            finally
            {
                if (Extra != IntPtr.Zero)
                {
                    Marshal.FreeHGlobal(Extra);
                }
            }
            if (Status != 0)
            {
                return Status;
            }
            try
            {
                for (IntPtr Record = Results; Record != IntPtr.Zero; Record = Marshal.ReadIntPtr(Record))
                {
                    Records.Add(Decode(Record));
                }
            }
            finally
            {
                DnsRecordListFree(Results, 1);
            }
            return 0;
        }
    }

    [Cmdlet(VerbsDiagnostic.Resolve, "DnsName")]
    public sealed class ResolveDnsName : PSCmdlet
    {
        private static readonly Dictionary<int, string> Errors = new Dictionary<int, string>
        {
            { 13, "ERROR_INVALID_DATA" }, { 14, "ERROR_OUTOFMEMORY" }, { 123, "ERROR_INVALID_NAME" }, { 1460, "ERROR_TIMEOUT" },
            { 9001, "RCODE_FORMAT_ERROR" }, { 9002, "RCODE_SERVER_FAILURE" }, { 9003, "DNS_ERROR_RCODE_NAME_ERROR" },
            { 9004, "RCODE_NOT_IMPLEMENTED" }, { 9005, "RCODE_REFUSED" }, { 9501, "DNS_INFO_NO_RECORDS" }, { 9502, "BAD_PACKET" },
            { 9503, "NO_PACKET" }, { 9504, "RCODE" }, { 9505, "DNS_ERROR_UNSECURE_PACKET" }, { 9551, "INVALID_TYPE" },
            { 9552, "INVALID_IP_ADDRESS" }, { 9560, "DNS_ERROR_INVALID_NAME_CHAR" }, { 9561, "DNS_ERROR_NUMERIC_NAME" },
            { 9701, "RECORD_DOES_NOT_EXIST" }, { 9714, "NAME_DOES_NOT_EXIST" }, { 9851, "NO_TCPIP" }, { 9852, "NO_DNS_SERVERS" }
        };

        [Parameter(Mandatory = true, Position = 0, ValueFromPipeline = true, ValueFromPipelineByPropertyName = true)]
        public string Name { get; set; }

        [Parameter(Position = 1, ValueFromPipelineByPropertyName = true)]
        public RecordType Type { get; set; }

        [Parameter] public string[] Server { get; set; }
        [Parameter] public string[][] DohServer { get; set; }
        [Parameter] public string[][] DotServer { get; set; }
        [Parameter] public SwitchParameter DnsOnly { get; set; }
        [Parameter] public SwitchParameter CacheOnly { get; set; }
        [Parameter] public SwitchParameter DnssecOk { get; set; }
        [Parameter] public SwitchParameter DnssecCd { get; set; }
        [Parameter] public SwitchParameter NoHostsFile { get; set; }
        [Parameter] public SwitchParameter LlmnrNetbiosOnly { get; set; }
        [Parameter] public SwitchParameter LlmnrFallback { get; set; }
        [Parameter] public SwitchParameter LlmnrOnly { get; set; }
        [Parameter] public SwitchParameter NetbiosFallback { get; set; }
        [Parameter] public SwitchParameter NoIdn { get; set; }
        [Parameter] public SwitchParameter NoRecursion { get; set; }
        [Parameter] public SwitchParameter QuickTimeout { get; set; }
        [Parameter] public SwitchParameter TcpOnly { get; set; }
        [Parameter] public SwitchParameter CheckCache { get; set; }

        private static string ReverseName(IPAddress Address)
        {
            byte[] Bytes = Address.GetAddressBytes();
            List<string> Labels = new List<string>();

            Array.Reverse(Bytes);
            foreach (byte Value in Bytes)
            {
                if (Address.AddressFamily == AddressFamily.InterNetwork)
                {
                    Labels.Add(Value.ToString());
                }
                else
                {
                    Labels.Add((Value & 15).ToString("x"));
                    Labels.Add((Value >> 4).ToString("x"));
                }
            }
            return string.Join(".", Labels) + (Address.AddressFamily == AddressFamily.InterNetwork ? ".in-addr.arpa." : ".ip6.arpa.");
        }

        protected override void ProcessRecord()
        {
            List<DnsRecord> Records = new List<DnsRecord>();
            List<ushort> Types = new List<ushort>();
            string Query = Name;
            IPAddress Address;
            uint Options = 0;
            int Failure = 0;

            if (DohServer != null || DotServer != null)
            {
                ThrowTerminatingError(new ErrorRecord(new NotSupportedException("DNS over HTTPS and DNS over TLS servers are not supported."),
                                                      "NotSupported", ErrorCategory.NotImplemented, Name));
            }
            foreach (string Each in Server ?? new string[0])
            {
                IPAddress Parsed;
                if (!IPAddress.TryParse(Each, out Parsed) || Parsed.AddressFamily != AddressFamily.InterNetwork)
                {
                    /* TODO: IPv6 servers and servers given by name need DnsQueryEx and a lookup of the name */
                    ThrowTerminatingError(new ErrorRecord(new NotSupportedException("Only IPv4 addresses are supported as DNS servers."),
                                                          "NotSupported", ErrorCategory.NotImplemented, Each));
                }
            }
            /* TODO: LlmnrNetbiosOnly, LlmnrFallback, NetbiosFallback, QuickTimeout and CheckCache are accepted and have no effect */
            if (DnsOnly) Options |= 0x100 | 0x80 | 0x800 | 0x1000;
            if (CacheOnly) Options |= 0x10;
            if (NoHostsFile) Options |= 0x40;
            if (LlmnrOnly) Options |= 0x400;
            if (NoRecursion) Options |= 0x4;
            if (TcpOnly) Options |= 0x2;
            if (NoIdn) Options |= 0x200000;
            if (DnssecOk) Options |= 0x1000000;
            if (DnssecCd) Options |= 0x2000000;
            if (IPAddress.TryParse(Name, out Address) && Name.Contains(Address.AddressFamily == AddressFamily.InterNetwork ? "." : ":"))
            {
                Query = ReverseName(Address);
                Types.Add(Type == RecordType.A_AAAA ? (ushort)RecordType.PTR : (ushort)Type);
            }
            else if (Type == RecordType.A_AAAA)
            {
                Types.Add((ushort)RecordType.AAAA);
                Types.Add((ushort)RecordType.A);
            }
            else
            {
                Types.Add((ushort)Type);
            }
            foreach (ushort Each in Types)
            {
                int Status = LiberNTDnsQuery.Query(Query, Each, Options, Server, Records);
                if (Status != 0 && Failure == 0)
                {
                    Failure = Status;
                }
            }
            if (Records.Count == 0 && Failure != 0)
            {
                string Id;
                Win32Exception Exception = new Win32Exception(Failure);
                if (!Errors.TryGetValue(Failure, out Id))
                {
                    Id = Failure.ToString();
                }
                WriteError(new ErrorRecord(new Win32Exception(Failure, Name + " : " + Exception.Message), Id,
                                           Failure == 1460 ? ErrorCategory.OperationTimeout : ErrorCategory.ResourceUnavailable, Name));
                return;
            }
            foreach (DnsRecord Record in Records)
            {
                WriteObject(Record);
            }
        }
    }
}
'@
}
else
{
    $DnsTypes = @([Microsoft.DnsClient.Commands.LiberNTDnsQuery])
}
Import-Module -Assembly $DnsTypes[0].Assembly
Export-ModuleMember -Cmdlet Resolve-DnsName
