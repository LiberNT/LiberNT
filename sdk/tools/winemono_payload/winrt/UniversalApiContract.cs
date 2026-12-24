/*
 * PROJECT:     LiberNT Wine Mono payload
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Projection of Windows.Foundation.UniversalApiContract
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

using System;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.WindowsRuntime;
using Windows.Foundation;
using Windows.Internal;

[assembly: AssemblyVersion("255.255.255.255")]
[assembly: AssemblyFileVersion("1.0.0.0")]

namespace Windows.UI.ViewManagement
{
    public enum UIColorType
    {
        Background = 0,
        Foreground = 1,
        AccentDark3 = 2,
        AccentDark2 = 3,
        AccentDark1 = 4,
        Accent = 5,
        AccentLight1 = 6,
        AccentLight2 = 7,
        AccentLight3 = 8,
        Complement = 9,
    }

    public sealed class UISettingsAutoHideScrollBarsChangedEventArgs
    {
        internal UISettingsAutoHideScrollBarsChangedEventArgs()
        {
        }
    }

    [ComVisible(true), Guid("2DBDBA9D-20DA-519D-9078-09F835BC5BC7"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface ISettingsChangedHandler
    {
        void Invoke(IntPtr sender, IntPtr args);
    }

    [ComVisible(true), Guid("808AEF30-2660-51B0-9C11-F75DD42006B4"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IScrollBarsChangedHandler
    {
        void Invoke(IntPtr sender, IntPtr args);
    }

    [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
    sealed class ChangedHandler : ISettingsChangedHandler, IScrollBarsChangedHandler
    {
        readonly Action Raise;

        internal ChangedHandler(Action raise)
        {
            Raise = raise;
        }

        void ISettingsChangedHandler.Invoke(IntPtr sender, IntPtr args)
        {
            Raise();
        }

        void IScrollBarsChangedHandler.Invoke(IntPtr sender, IntPtr args)
        {
            Raise();
        }
    }

    public sealed class UISettings
    {
        static readonly Guid IID_IUISettings3 = new Guid("03021BE4-5254-4781-8194-5168F7D06D7B");
        static readonly Guid IID_IUISettings4 = new Guid("52BB3002-919B-4D6B-9B78-8DD66FF4B93B");
        static readonly Guid IID_IUISettings5 = new Guid("5349D588-0CB5-5F05-BD34-706B3231F0BD");

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        delegate int GetColor(IntPtr self, UIColorType type, out Color value);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        delegate int AddHandler(IntPtr self, IntPtr handler, out long token);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        delegate int RemoveHandler(IntPtr self, long token);

        readonly IntPtr Abi;

        public UISettings()
        {
            Abi = WinRT.ActivateInstance("Windows.UI.ViewManagement.UISettings");
        }

        ~UISettings()
        {
            if (Abi != IntPtr.Zero)
                Marshal.Release(Abi);
        }

        T With<T>(Guid iid, Func<IntPtr, T> call)
        {
            IntPtr instance;
            WinRT.Check(Marshal.QueryInterface(Abi, ref iid, out instance));
            try
            {
                return call(instance);
            }
            finally
            {
                Marshal.Release(instance);
                GC.KeepAlive(this);
            }
        }

        bool GetBoolean(Guid iid)
        {
            return With(iid, settings =>
            {
                byte value;
                WinRT.Check(WinRT.Method<WinRT.GetBoolean>(settings, 6)(settings, out value));
                return value != 0;
            });
        }

        EventRegistrationToken Add(Guid iid, Type handlerType, Action raise)
        {
            return With(iid, settings =>
            {
                long token;
                IntPtr handler = Marshal.GetComInterfaceForObject(new ChangedHandler(raise), handlerType);
                try
                {
                    WinRT.Check(WinRT.Method<AddHandler>(settings, 7)(settings, handler, out token));
                }
                finally
                {
                    Marshal.Release(handler);
                }
                return ToToken(token);
            });
        }

        void Remove(Guid iid, EventRegistrationToken token)
        {
            With(iid, settings =>
            {
                WinRT.Check(WinRT.Method<RemoveHandler>(settings, 8)(settings, FromToken(token)));
                return true;
            });
        }

        [StructLayout(LayoutKind.Explicit)]
        struct TokenValue
        {
            [FieldOffset(0)] internal long Value;
            [FieldOffset(0)] internal EventRegistrationToken Token;
        }

        static EventRegistrationToken ToToken(long value)
        {
            return new TokenValue { Value = value }.Token;
        }

        static long FromToken(EventRegistrationToken token)
        {
            return new TokenValue { Token = token }.Value;
        }

        public Color GetColorValue(UIColorType desiredColor)
        {
            return With(IID_IUISettings3, settings =>
            {
                Color value;
                WinRT.Check(WinRT.Method<GetColor>(settings, 6)(settings, desiredColor, out value));
                return value;
            });
        }

        public bool AdvancedEffectsEnabled
        {
            get { return GetBoolean(IID_IUISettings4); }
        }

        public bool AutoHideScrollBars
        {
            get { return GetBoolean(IID_IUISettings5); }
        }

        public EventRegistrationToken add_ColorValuesChanged(TypedEventHandler<UISettings, object> handler)
        {
            return Add(IID_IUISettings3, typeof(ISettingsChangedHandler), () => handler(this, null));
        }

        public void remove_ColorValuesChanged(EventRegistrationToken token)
        {
            Remove(IID_IUISettings3, token);
        }

        public EventRegistrationToken add_AdvancedEffectsEnabledChanged(TypedEventHandler<UISettings, object> handler)
        {
            return Add(IID_IUISettings4, typeof(ISettingsChangedHandler), () => handler(this, null));
        }

        public void remove_AdvancedEffectsEnabledChanged(EventRegistrationToken token)
        {
            Remove(IID_IUISettings4, token);
        }

        public EventRegistrationToken add_AutoHideScrollBarsChanged(TypedEventHandler<UISettings, UISettingsAutoHideScrollBarsChangedEventArgs> handler)
        {
            return Add(IID_IUISettings5, typeof(IScrollBarsChangedHandler), () => handler(this, new UISettingsAutoHideScrollBarsChangedEventArgs()));
        }

        public void remove_AutoHideScrollBarsChanged(EventRegistrationToken token)
        {
            Remove(IID_IUISettings5, token);
        }
    }
}
