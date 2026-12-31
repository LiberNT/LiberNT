/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Addresses of web files, written the way the URL class of a page writes them
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace lntweb
{

inline std::string
LowerCase(std::string Text)
{
    for (char &Letter : Text)
    {
        if (Letter >= 'A' && Letter <= 'Z')
            Letter += 'a' - 'A';
    }
    return Text;
}

inline size_t
SchemeLength(const std::string &Address)
{
    size_t Colon = Address.find(':');

    if (Colon == std::string::npos || !Colon || !isalpha((unsigned char)Address[0]))
        return 0;
    for (size_t Index = 1; Index < Colon; Index++)
    {
        if (!isalnum((unsigned char)Address[Index]) && !strchr("+-.", Address[Index]))
            return 0;
    }
    return Colon;
}

inline std::string
EscapeAddress(const std::string &Text, const char *Escaped)
{
    static const char Digits[] = "0123456789ABCDEF";
    std::string Result;

    for (unsigned char Letter : Text)
    {
        if (Letter > ' ' && Letter < 0x7F && !strchr(Escaped, Letter))
            Result += (char)Letter;
        else
            Result += { '%', Digits[Letter >> 4], Digits[Letter & 15] };
    }
    return Result;
}

/* An absolute path without "." and ".." */
inline std::string
CleanPath(const std::string &Path)
{
    std::vector<std::string> Parts;
    std::string Result;
    size_t Start = 1, End;

    do
    {
        End = Path.find('/', Start);
        std::string Part = Path.substr(std::min(Start, Path.size()), End == std::string::npos ? End : End - Start), Dots = LowerCase(Part);

        for (size_t At; (At = Dots.find("%2e")) != std::string::npos;)
            Dots.replace(At, 3, ".");
        if (Dots == ".." && !Parts.empty())
            Parts.pop_back();
        if (Dots != "." && Dots != "..")
            Parts.push_back(EscapeAddress(Part, "\"#<>?^`{}"));
        else if (End == std::string::npos)
            Parts.emplace_back();
        Start = End + 1;
    } while (End != std::string::npos);
    for (const auto &Part : Parts)
        Result += '/' + Part;
    return Result;
}

inline bool
IsPlain(const std::string &Text, const char *Others)
{
    return std::all_of(Text.begin(), Text.end(),
                       [Others](unsigned char Letter) { return Letter && (isalnum(Letter) || strchr(Others, Letter)); });
}

/* "name:password@host:port" with a small host and without the usual port, empty when it is not a plain one */
inline std::string
CleanAuthority(const std::string &Authority, const std::string &Scheme)
{
    size_t At = Authority.find('@') + 1, Colon = Authority.find(':', At);
    std::string User = Authority.substr(0, At ? At - 1 : 0);
    std::string Host = LowerCase(Authority.substr(At, Colon == std::string::npos ? Colon : Colon - At));
    std::string Port = Colon == std::string::npos ? std::string() : Authority.substr(Colon + 1);

    if (At && (User.empty() || User.back() == ':' || !IsPlain(User, "-._~%:") || std::count(User.begin(), User.end(), ':') > 1))
        return {};
    if (Host.empty() || !IsPlain(Host, "-._~") || Port.find_first_not_of("0123456789") != std::string::npos)
        return {};
    Port.erase(0, std::min(Port.find_first_not_of('0'), Port.size()));
    if (Port == (Scheme == "https" ? "443" : "80"))
        Port.clear();
    return Authority.substr(0, At) + Host + (Port.empty() ? "" : ":") + Port;
}

/* The address a page means with a reference, empty when that is not a web address */
inline std::string
WebAddress(const std::string &Reference, const std::string &Base)
{
    std::string Text, Origin, Path, Query, Fragment;
    size_t First = 0, Last = Reference.size();

    while (First < Last && (unsigned char)Reference[First] <= ' ')
        First++;
    while (Last > First && (unsigned char)Reference[Last - 1] <= ' ')
        Last--;
    std::copy_if(Reference.begin() + First, Reference.begin() + Last, std::back_inserter(Text),
                 [](char Letter) { return Letter != '\t' && Letter != '\n' && Letter != '\r'; });

    size_t Length = SchemeLength(Text);
    std::string BaseScheme = LowerCase(Base.substr(0, SchemeLength(Base))), Scheme = Length ? LowerCase(Text.substr(0, Length)) : BaseScheme;

    if (Scheme != "http" && Scheme != "https")
        return {};
    if (Length)
        Text.erase(0, Length + 1);
    if ((First = Text.find('#')) != std::string::npos)
    {
        Fragment = '#' + EscapeAddress(Text.substr(First + 1), "\"<>`");
        Text.erase(First);
    }
    if ((First = Text.find('?')) != std::string::npos)
    {
        Query = '?' + EscapeAddress(Text.substr(First + 1), "\"#<>'");
        Text.erase(First);
    }
    std::replace(Text.begin(), Text.end(), '\\', '/');
    First = std::min(Text.find_first_not_of('/'), Text.size());
    if (First >= 2 || Scheme != BaseScheme)
    {
        Last = std::min(Text.find('/', First), Text.size());
        Origin = CleanAuthority(Text.substr(First, Last - First), Scheme);
        if (Origin.empty())
            return {};
        Origin = Scheme + "://" + Origin;
        Path = Last < Text.size() ? Text.substr(Last) : "/";
    }
    else
    {
        std::string Root = WebAddress(Base, {});

        if (Root.empty())
            return {};
        First = Root.find('/', Scheme.size() + 3);
        Last = std::min(Root.find_first_of("?#", First), Root.size());
        Origin = Root.substr(0, First);
        Path = Root.substr(First, Last - First);
        if (Text.empty() && Query.empty() && Last < Root.size() && Root[Last] == '?')
            Query = Root.substr(Last, std::min(Root.find('#', Last), Root.size()) - Last);
        if (!Text.empty())
            Path = Text[0] == '/' ? Text : Path.substr(0, Path.rfind('/') + 1) + Text;
    }
    return Origin + CleanPath(Path) + Query + Fragment;
}

}
