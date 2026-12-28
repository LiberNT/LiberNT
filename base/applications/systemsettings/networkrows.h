/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Address summaries for network adapter rows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <string>

struct AdapterAddresses
{
    std::wstring Ipv4;
    std::wstring Ipv6;
    std::wstring Mac;
    std::wstring Gateway;
    std::wstring Dns;
    std::wstring AlternateDns;

    void AddGateway(const std::wstring &address)
    {
        if (Gateway.empty() || (Gateway.find(L':') != std::wstring::npos && address.find(L':') == std::wstring::npos && !address.empty()))
            Gateway = address;
    }

    void AddDns(const std::wstring &server)
    {
        if (Dns.empty())
            Dns = server;
        else if (AlternateDns.empty() && server != Dns)
            AlternateDns = server;
    }

    void AddIp(bool v6, const std::wstring &address)
    {
        if (address.empty())
            return;
        std::wstring &list = v6 ? Ipv6 : Ipv4;
        if (!list.empty())
            list += L", ";
        list += address;
    }

    template <size_t Size>
    void SetMac(const unsigned char (&bytes)[Size], size_t length)
    {
        static const wchar_t Hex[] = L"0123456789ABCDEF";

        Mac.clear();
        if (length > Size)
            return;
        for (size_t i = 0; i < length; ++i)
        {
            if (i)
                Mac += L'-';
            Mac += Hex[bytes[i] >> 4];
            Mac += Hex[bytes[i] & 15];
        }
    }

    static std::wstring First(const std::wstring &list)
    {
        if (list.empty())
            return L"\u2014";
        size_t end = list.find(L',');
        if (end == std::wstring::npos)
            return list;
        size_t more = 0;
        for (wchar_t ch : list)
            more += ch == L',';
        std::wstring suffix;
        while (more)
        {
            suffix.insert(suffix.begin(), static_cast<wchar_t>(L'0' + more % 10));
            more /= 10;
        }
        return list.substr(0, end) + L" +" + suffix;
    }
};

enum class NetworkSection
{
    None, Columns, Adapters, Services, Device, Addresses, Tabs, Networks, Configuration, Facts, Properties, Profiles, Join, Editor
};

enum class NetworkStatus
{
    Disconnected, Connected, Local, Offline, Online
};

enum class AdapterColumn
{
    Name, Ip, Gateway, Dns, Internet, Count
};

struct AdapterOrder
{
    AdapterColumn Column = AdapterColumn::Count;
    bool Descending = false;

    void Select(AdapterColumn column)
    {
        Descending = Column == column && !Descending;
        Column = column;
    }

    std::wstring Key(const std::wstring &name, const AdapterAddresses &address, const std::wstring &status) const
    {
        switch (Column)
        {
            case AdapterColumn::Ip: return address.Ipv4.empty() ? address.Ipv6 : address.Ipv4;
            case AdapterColumn::Gateway: return address.Gateway;
            case AdapterColumn::Dns: return address.Dns;
            case AdapterColumn::Internet: return status;
            default: return name;
        }
    }
};

struct AdapterSummary
{
    unsigned Connected = 0;
    unsigned Total = 0;

    void Include(NetworkStatus status)
    {
        ++Total;
        if (status != NetworkStatus::Disconnected)
            ++Connected;
    }
};

struct NetworkLayout
{
    int Width;

    bool Stacked() const { return Width < 640; }
    bool SingleColumn() const { return Width < 400; }
    bool Table() const { return Width >= 680; }

    int StatusLeft(int textWidth) const
    {
        int start = Width - 32 - 12 - 3 - textWidth;
        int minimum = Width < 300 ? 108 : Width / 2;
        return start < minimum ? minimum : start;
    }

    struct ColumnBox
    {
        int Left, Right, Top;
    };

    ColumnBox Column(size_t i) const
    {
        if (Table())
        {
            static const int edges[] = {0, 193, 402, 526, 642, 800};
            return {Width * edges[i] / 800, Width * edges[i + 1] / 800, 0};
        }
        int columns = i < 2 || SingleColumn() ? 2 : 3;
        int line = i < 2 ? 0 : SingleColumn() && i == 4 ? 2 : 1;
        if (line == 2)
            return {0, Width, 64};
        int index = i < 2 ? (int)i : (int)i - 2;
        return {Width * index / columns, Width * (index + 1) / columns, line * 32};
    }

    int Top(NetworkSection section, int previousBottom, size_t previousRows) const
    {
        switch (section)
        {
            case NetworkSection::Join:
            case NetworkSection::Editor: return 109;
            case NetworkSection::Adapters: return previousBottom;
            case NetworkSection::Columns:
            case NetworkSection::Device:
            case NetworkSection::Profiles: return 113;
            case NetworkSection::Services: return previousBottom + (previousRows > 4 ? 18 : 27);
            case NetworkSection::Addresses: return previousBottom + 17;
            case NetworkSection::Networks: return previousBottom + 9;
            case NetworkSection::Properties: return previousBottom + 7;
            case NetworkSection::Configuration: return previousBottom + (previousRows > 1 ? 20 : 18);
            case NetworkSection::Facts: return previousRows ? previousBottom + 18 : 119;
            default: return previousBottom + 18;
        }
    }

    int Header(NetworkSection section) const
    {
        if (section == NetworkSection::Columns)
            return SingleColumn() ? 50 : 30;
        if (section == NetworkSection::Profiles)
            return 46;
        return section == NetworkSection::Services ? 30 : 28;
    }

    int Height(NetworkSection section, size_t i, size_t count, int extraLines = 0) const
    {
        bool first = !i, last = i + 1 == count;
        switch (section)
        {
            case NetworkSection::Columns: return Table() ? 37 : SingleColumn() ? 96 : 64;
            case NetworkSection::Adapters: return (Table() ? 77 : SingleColumn() ? 166 : 119) + last;
            case NetworkSection::Join: return 219;
            case NetworkSection::Device: return 41;
            case NetworkSection::Addresses: return Stacked() ? 111 : 71;
            case NetworkSection::Tabs: return SingleColumn() ? 78 : 37;
            case NetworkSection::Networks: return (SingleColumn() ? 88 : Stacked() ? 65 : 53) + first + last;
            case NetworkSection::Configuration: return 66;
            case NetworkSection::Facts: return (SingleColumn() ? 59 : 38) + extraLines * 21 + (first ? 4 : 0) + last;
            case NetworkSection::Services: return SingleColumn() ? 83 : 65;
            case NetworkSection::Properties: return 47;
            default: return 53;
        }
    }
};
