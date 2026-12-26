/*
 * PROJECT:     LiberNT Wine Mono payload
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Windows Runtime projection for assemblies that reference the Windows metadata
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

using System;
using System.Reflection;
using System.Runtime.InteropServices;

[assembly: AssemblyVersion("255.255.255.255")]
[assembly: AssemblyFileVersion("1.0.0.0")]

namespace Windows.Networking.Connectivity
{
    using Windows.Internal;

    public enum NetworkCostType
    {
        Unknown = 0,
        Unrestricted = 1,
        Fixed = 2,
        Variable = 3,
    }

    public static class NetworkInformation
    {
        static readonly Guid IID_INetworkInformationStatics = new Guid("5074F851-950D-4165-9C15-365619481EEA");

        public static ConnectionProfile GetInternetConnectionProfile()
        {
            IntPtr statics = WinRT.GetActivationFactory("Windows.Networking.Connectivity.NetworkInformation", IID_INetworkInformationStatics);
            try
            {
                IntPtr profile;
                WinRT.Check(WinRT.Method<WinRT.GetPointer>(statics, 7)(statics, out profile));
                return profile == IntPtr.Zero ? null : new ConnectionProfile(profile);
            }
            finally
            {
                Marshal.Release(statics);
            }
        }
    }

    public sealed class ConnectionProfile
    {
        readonly IntPtr Abi;

        internal ConnectionProfile(IntPtr abi)
        {
            Abi = abi;
        }

        ~ConnectionProfile()
        {
            Marshal.Release(Abi);
        }

        public ConnectionCost GetConnectionCost()
        {
            IntPtr cost;
            WinRT.Check(WinRT.Method<WinRT.GetPointer>(Abi, 9)(Abi, out cost));
            return cost == IntPtr.Zero ? null : new ConnectionCost(cost);
        }
    }

    public sealed class ConnectionCost
    {
        readonly IntPtr Abi;

        internal ConnectionCost(IntPtr abi)
        {
            Abi = abi;
        }

        ~ConnectionCost()
        {
            Marshal.Release(Abi);
        }

        public NetworkCostType NetworkCostType
        {
            get
            {
                int value;
                WinRT.Check(WinRT.Method<WinRT.GetInt32>(Abi, 6)(Abi, out value));
                return (NetworkCostType)value;
            }
        }

        public bool Roaming
        {
            get { return GetBoolean(7); }
        }

        public bool OverDataLimit
        {
            get { return GetBoolean(8); }
        }

        public bool ApproachingDataLimit
        {
            get { return GetBoolean(9); }
        }

        bool GetBoolean(int slot)
        {
            byte value;
            WinRT.Check(WinRT.Method<WinRT.GetBoolean>(Abi, slot)(Abi, out value));
            return value != 0;
        }
    }
}
