/*
 * PROJECT:     LiberNT Wine Mono payload
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Projection of Windows.Foundation.FoundationContract
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

using System;
using System.Reflection;
using System.Runtime.InteropServices;
using Windows.Internal;

[assembly: AssemblyVersion("255.255.255.255")]
[assembly: AssemblyFileVersion("1.0.0.0")]

namespace Windows.Foundation
{
    public delegate void TypedEventHandler<TSender, TResult>(TSender sender, TResult args);
}

namespace Windows.Foundation.Metadata
{
    public static class ApiInformation
    {
        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        delegate int IsPresent(IntPtr self, IntPtr name, out byte value);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        delegate int IsContractPresent(IntPtr self, IntPtr name, ushort major, out byte value);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        delegate int IsContractPresentMinor(IntPtr self, IntPtr name, ushort major, ushort minor, out byte value);

        static T WithStatics<T>(Func<IntPtr, T> call)
        {
            IntPtr statics = WinRT.GetActivationFactory("Windows.Foundation.Metadata.ApiInformation", new Guid("997439FE-F681-4A11-B416-C13A47E8BA36"));
            try
            {
                return call(statics);
            }
            finally
            {
                Marshal.Release(statics);
            }
        }

        public static bool IsTypePresent(string typeName)
        {
            return WithStatics(statics => WinRT.CallWithString(typeName, name =>
            {
                byte value;
                WinRT.Check(WinRT.Method<IsPresent>(statics, 6)(statics, name, out value));
                return value != 0;
            }));
        }

        public static bool IsApiContractPresent(string contractName, ushort majorVersion)
        {
            return WithStatics(statics => WinRT.CallWithString(contractName, name =>
            {
                byte value;
                WinRT.Check(WinRT.Method<IsContractPresent>(statics, 14)(statics, name, majorVersion, out value));
                return value != 0;
            }));
        }

        public static bool IsApiContractPresent(string contractName, ushort majorVersion, ushort minorVersion)
        {
            return WithStatics(statics => WinRT.CallWithString(contractName, name =>
            {
                byte value;
                WinRT.Check(WinRT.Method<IsContractPresentMinor>(statics, 15)(statics, name, majorVersion, minorVersion, out value));
                return value != 0;
            }));
        }
    }
}
