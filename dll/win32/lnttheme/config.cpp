/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reader for KDE configuration files and file helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <zlib.h>

#include <cstdlib>

namespace LntTheme
{

bool
Gunzip(const std::string &Compressed, std::string &Data)
{
    z_stream Stream = {};
    char Buffer[16384];
    int Status;

    if (inflateInit2(&Stream, 16 + MAX_WBITS) != Z_OK)
        return false;
    Stream.next_in = (Bytef *)Compressed.data();
    Stream.avail_in = (uInt)Compressed.size();
    Data.clear();
    do
    {
        Stream.next_out = (Bytef *)Buffer;
        Stream.avail_out = sizeof(Buffer);
        Status = inflate(&Stream, Z_NO_FLUSH);
        if ((Status != Z_OK && Status != Z_STREAM_END) ||
            Data.size() + (sizeof(Buffer) - Stream.avail_out) > MaxFileSize)
        {
            inflateEnd(&Stream);
            return false;
        }
        Data.append(Buffer, sizeof(Buffer) - Stream.avail_out);
    } while (Status != Z_STREAM_END);
    inflateEnd(&Stream);
    return true;
}

static std::string
Trim(const std::string &Text)
{
    size_t First = Text.find_first_not_of(" \t\r");
    size_t Last;

    if (First == std::string::npos)
        return std::string();
    Last = Text.find_last_not_of(" \t\r");
    return Text.substr(First, Last - First + 1);
}

static std::string
Unescape(const std::string &Text)
{
    std::string Result;

    for (size_t i = 0; i < Text.size(); i++)
    {
        char Next;

        if (Text[i] != '\\' || i + 1 == Text.size())
        {
            Result += Text[i];
            continue;
        }
        Next = Text[++i];
        switch (Next)
        {
            case 's': Result += ' '; break;
            case 't': Result += '\t'; break;
            case 'n': Result += '\n'; break;
            case 'r': Result += '\r'; break;
            case 'x':
                if (i + 2 < Text.size())
                {
                    Result += (char)strtol(Text.substr(i + 1, 2).c_str(), NULL, 16);
                    i += 2;
                }
                break;
            default: Result += Next; break;
        }
    }
    return Result;
}

static std::string
StripGroupFlags(const std::string &Header)
{
    std::string Result = Header;
    size_t Flag = Result.find("[$");

    if (Flag != std::string::npos && Flag > 0)
        Result.erase(Flag);
    return Result;
}

void
Config::LoadText(const std::string &Text)
{
    std::string Group;
    size_t Position = 0;

    m_Groups.clear();
    if (Text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        Position = 3;
    while (Position < Text.size())
    {
        size_t End = Text.find('\n', Position);
        std::string Line = Trim(Text.substr(Position, End == std::string::npos ? std::string::npos : End - Position));
        size_t Equal;
        std::string Key;

        Position = End == std::string::npos ? Text.size() : End + 1;
        if (Line.empty() || Line[0] == '#')
            continue;
        if (Line[0] == '[')
        {
            std::string Header = StripGroupFlags(Line);

            if (Header.size() >= 2 && Header.back() == ']')
            {
                Group = Header.substr(1, Header.size() - 2);
                m_Groups[Group];
            }
            continue;
        }
        Equal = Line.find('=');
        if (Equal == std::string::npos)
            continue;
        Key = Trim(Line.substr(0, Equal));
        if (Key.find("[$") != std::string::npos)
            Key.erase(Key.find("[$"));
        m_Groups[Group][Key] = Unescape(Trim(Line.substr(Equal + 1)));
    }
}

bool
Config::LoadFile(const std::wstring &Path)
{
    std::string Data;

    if (!ReadWholeFile(Path, Data))
        return false;
    LoadText(Data);
    return true;
}

bool
Config::HasGroup(const std::string &Group) const
{
    return m_Groups.find(Group) != m_Groups.end();
}

bool
Config::Lookup(const std::string &Group, const std::string &Key, std::string &Value) const
{
    auto GroupIt = m_Groups.find(Group);

    if (GroupIt == m_Groups.end())
        return false;
    auto KeyIt = GroupIt->second.find(Key);
    if (KeyIt == GroupIt->second.end())
        return false;
    Value = KeyIt->second;
    return true;
}

std::string
Config::String(const std::string &Group, const std::string &Key, const std::string &Default) const
{
    std::string Value;

    return Lookup(Group, Key, Value) ? Value : Default;
}

double
Config::Number(const std::string &Group, const std::string &Key, double Default) const
{
    std::string Value;
    char *End;
    double Result;

    if (!Lookup(Group, Key, Value) || Value.empty())
        return Default;
    Result = strtod(Value.c_str(), &End);
    return End == Value.c_str() ? Default : Result;
}

bool
Config::Boolean(const std::string &Group, const std::string &Key, bool Default) const
{
    std::string Value;

    if (!Lookup(Group, Key, Value))
        return Default;
    for (auto &Character : Value)
        Character = (char)tolower((unsigned char)Character);
    if (Value == "true" || Value == "on" || Value == "yes" || Value == "1")
        return true;
    if (Value == "false" || Value == "off" || Value == "no" || Value == "0")
        return false;
    return Default;
}

bool
Config::ColorValue(const std::string &Group, const std::string &Key, Color &Value) const
{
    std::string Text;
    int Parts[4] = { 0, 0, 0, 255 };
    int Count = 0;
    size_t Start = 0;

    if (!Lookup(Group, Key, Text) || Text.empty())
        return false;
    if (Text[0] == '#')
    {
        unsigned long Rgb;

        if (Text.size() != 7)
            return false;
        Rgb = strtoul(Text.c_str() + 1, NULL, 16);
        Value = MakeColor((Rgb >> 16) & 0xFF, (Rgb >> 8) & 0xFF, Rgb & 0xFF);
        return true;
    }
    while (Count < 4 && Start <= Text.size())
    {
        size_t Comma = Text.find(',', Start);
        std::string Part = Trim(Text.substr(Start, Comma == std::string::npos ? std::string::npos : Comma - Start));

        if (Part.empty())
            return false;
        Parts[Count++] = atoi(Part.c_str());
        if (Comma == std::string::npos)
            break;
        Start = Comma + 1;
    }
    if (Count < 3)
        return false;
    for (auto &Part : Parts)
        Part = Part < 0 ? 0 : (Part > 255 ? 255 : Part);
    Value = MakeColor(Parts[0], Parts[1], Parts[2]);
    Value.A = Parts[3] / 255.0;
    return true;
}

}
