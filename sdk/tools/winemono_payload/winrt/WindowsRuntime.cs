/*
 * PROJECT:     LiberNT Wine Mono payload
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Value types of the .NET Framework's System.Runtime.WindowsRuntime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

using System;
using System.Reflection;

[assembly: AssemblyVersion("4.0.0.0")]
[assembly: AssemblyFileVersion("4.0.0.0")]

namespace Windows.UI
{
    public struct Color : IEquatable<Color>
    {
        byte a, r, g, b;

        public byte A { get { return a; } set { a = value; } }
        public byte R { get { return r; } set { r = value; } }
        public byte G { get { return g; } set { g = value; } }
        public byte B { get { return b; } set { b = value; } }

        public static Color FromArgb(byte a, byte r, byte g, byte b)
        {
            return new Color { a = a, r = r, g = g, b = b };
        }

        public bool Equals(Color color)
        {
            return a == color.a && r == color.r && g == color.g && b == color.b;
        }

        public override bool Equals(object o)
        {
            return o is Color && Equals((Color)o);
        }

        public override int GetHashCode()
        {
            return a << 24 | r << 16 | g << 8 | b;
        }

        public static bool operator ==(Color color1, Color color2)
        {
            return color1.Equals(color2);
        }

        public static bool operator !=(Color color1, Color color2)
        {
            return !color1.Equals(color2);
        }
    }
}
