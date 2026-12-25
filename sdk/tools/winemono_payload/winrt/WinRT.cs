/*
 * PROJECT:     LiberNT Wine Mono payload
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Calls into Windows Runtime classes, shared by the projection assemblies
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

using System;
using System.Runtime.InteropServices;

namespace Windows.Internal
{
    static class WinRT
    {
        const int CO_E_NOTINITIALIZED = unchecked((int)0x800401F0);
        const int RPC_E_CHANGED_MODE = unchecked((int)0x80010106);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        internal delegate int GetPointer(IntPtr self, out IntPtr value);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        internal delegate int GetInt32(IntPtr self, out int value);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        internal delegate int GetBoolean(IntPtr self, out byte value);

        [DllImport("combase.dll", ExactSpelling = true)]
        static extern int RoGetActivationFactory(IntPtr activatableClassId, ref Guid iid, out IntPtr factory);

        [DllImport("combase.dll", ExactSpelling = true)]
        static extern int RoInitialize(int initType);

        [DllImport("combase.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
        static extern int WindowsCreateString(string sourceString, int length, out IntPtr hstring);

        [DllImport("combase.dll", ExactSpelling = true)]
        static extern int WindowsDeleteString(IntPtr hstring);

        internal static IntPtr GetActivationFactory(string className, Guid iid)
        {
            IntPtr hstring, factory;
            int hr;

            Check(WindowsCreateString(className, className.Length, out hstring));
            try
            {
                hr = RoGetActivationFactory(hstring, ref iid, out factory);
                if (hr == CO_E_NOTINITIALIZED)
                {
                    hr = RoInitialize(1);
                    if (hr < 0 && hr != RPC_E_CHANGED_MODE)
                        Check(hr);
                    hr = RoGetActivationFactory(hstring, ref iid, out factory);
                }
                Check(hr);
                return factory;
            }
            finally
            {
                WindowsDeleteString(hstring);
            }
        }

        internal static IntPtr ActivateInstance(string className)
        {
            IntPtr factory = GetActivationFactory(className, new Guid("00000035-0000-0000-C000-000000000046"));
            try
            {
                IntPtr instance;
                Check(Method<GetPointer>(factory, 6)(factory, out instance));
                return instance;
            }
            finally
            {
                Marshal.Release(factory);
            }
        }

        internal static T CallWithString<T>(string value, Func<IntPtr, T> call)
        {
            IntPtr hstring;
            Check(WindowsCreateString(value, value.Length, out hstring));
            try
            {
                return call(hstring);
            }
            finally
            {
                WindowsDeleteString(hstring);
            }
        }

        internal static T Method<T>(IntPtr instance, int slot) where T : class
        {
            IntPtr vtable = Marshal.ReadIntPtr(instance);
            IntPtr function = Marshal.ReadIntPtr(vtable, slot * IntPtr.Size);
            return (T)(object)Marshal.GetDelegateForFunctionPointer(function, typeof(T));
        }

        internal static void Check(int hr)
        {
            if (hr < 0)
                Marshal.ThrowExceptionForHR(hr);
        }
    }
}
