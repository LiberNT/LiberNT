/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the Windows Runtime contract assemblies desktop programs reference
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

using System;
using System.Reflection;
using System.Runtime.InteropServices.WindowsRuntime;
using Windows.Foundation.Metadata;
using Windows.UI.ViewManagement;

public static class Program
{
    static int failures;

    static void Check(string name, Func<bool> test)
    {
        string result;
        try
        {
            result = test() ? "ok: " : "FAILED: ";
        }
        catch (Exception e)
        {
            result = "FAILED (" + e.GetType().Name + "): ";
        }
        Console.WriteLine(result + name);
        if (result != "ok: ")
            failures++;
    }

    static void CheckSettings()
    {
        UISettings settings = new UISettings();

        Check("background is opaque", () => settings.GetColorValue(UIColorType.Background).A == 255);
        Check("foreground is opaque", () => settings.GetColorValue(UIColorType.Foreground).A == 255);
        Check("foreground differs from background", () => settings.GetColorValue(UIColorType.Foreground) != settings.GetColorValue(UIColorType.Background));
        Check("accent is opaque", () => settings.GetColorValue(UIColorType.Accent).A == 255);
        Check("AdvancedEffectsEnabled", () => settings.AdvancedEffectsEnabled || true);
        Check("AutoHideScrollBars", () => settings.AutoHideScrollBars || true);
        Check("ColorValuesChanged", () =>
        {
            EventRegistrationToken token = settings.add_ColorValuesChanged((sender, args) => { });
            settings.remove_ColorValuesChanged(token);
            return true;
        });
        Check("AdvancedEffectsEnabledChanged", () =>
        {
            EventRegistrationToken token = settings.add_AdvancedEffectsEnabledChanged((sender, args) => { });
            settings.remove_AdvancedEffectsEnabledChanged(token);
            return true;
        });
        Check("AutoHideScrollBarsChanged", () =>
        {
            EventRegistrationToken token = settings.add_AutoHideScrollBarsChanged((sender, args) => { });
            settings.remove_AutoHideScrollBarsChanged(token);
            return true;
        });
    }

    static bool ContractPresent(string name, ushort version)
    {
        return ApiInformation.IsApiContractPresent(name, version);
    }

    public static int Main()
    {
        Check("load WindowsRuntime", () => Assembly.Load("System.Runtime.WindowsRuntime, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089") != null);
        Check("load FoundationContract", () => Assembly.Load("Windows.Foundation.FoundationContract, Version=3.0.0.0, Culture=neutral, PublicKeyToken=null") != null);
        Check("load UniversalApiContract", () => Assembly.Load("Windows.Foundation.UniversalApiContract, Version=8.0.0.0, Culture=neutral, PublicKeyToken=null") != null);
        Check("contract 8 is present", () => ContractPresent("Windows.Foundation.UniversalApiContract", 8));
        Check("an unknown contract is absent", () => !ContractPresent("Windows.Foundation.LiberNTNoSuchContract", 1));
        Check("UISettings", () => { CheckSettings(); return true; });
        Console.WriteLine("winrtcontracts: " + failures + " failures");
        return failures;
    }
}
