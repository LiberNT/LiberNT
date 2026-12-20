/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the address fields in Settings network adapter rows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <cassert>
#include "../../../base/applications/systemsettings/networkrows.h"

int main()
{
    const unsigned char mac[] = {0x52, 0x54, 0x00, 0x0a, 0x0b, 0xff};
    AdapterAddresses ethernet, wifi;

    ethernet.SetMac(mac, sizeof(mac));
    assert(AdapterAddresses::First(ethernet.Ipv4) == L"\u2014");
    assert(ethernet.Mac == L"52-54-00-0A-0B-FF");
    ethernet.AddIp(true, L"fe80::a");
    ethernet.AddIp(false, L"");
    ethernet.AddIp(false, L"10.0.2.15");
    ethernet.AddIp(true, L"2001:db8::1");
    assert(AdapterAddresses::First(ethernet.Ipv4) == L"10.0.2.15");
    assert(AdapterAddresses::First(ethernet.Ipv6) == L"fe80::a +1");
    assert(ethernet.Ipv6 == L"fe80::a, 2001:db8::1");
    wifi.AddIp(true, L"2001:db8::2");
    assert(AdapterAddresses::First(wifi.Mac) == L"\u2014");
    assert(AdapterAddresses::First(wifi.Ipv6) == L"2001:db8::2");
    ethernet.AddIp(true, L"2001:db8::3");
    assert(AdapterAddresses::First(ethernet.Ipv6) == L"fe80::a +2");
    ethernet.SetMac(mac, sizeof(mac) + 1);
    assert(ethernet.Mac.empty());
    ethernet.AddGateway(L"fe80::2");
    assert(ethernet.Gateway == L"fe80::2");
    ethernet.AddGateway(L"");
    ethernet.AddGateway(L"10.0.2.2");
    ethernet.AddGateway(L"10.0.2.3");
    assert(ethernet.Gateway == L"10.0.2.2");
    ethernet.AddDns(L"10.0.2.3");
    ethernet.AddDns(L"10.0.2.3");
    ethernet.AddDns(L"fe80::3");
    ethernet.AddDns(L"10.0.2.4");
    assert(ethernet.Dns == L"10.0.2.3" && ethernet.AlternateDns == L"fe80::3");
    assert(wifi.Gateway.empty() && wifi.Dns.empty());

    AdapterSummary summary;
    assert(!summary.Total && !summary.Connected);
    summary.Include(NetworkStatus::Online);
    summary.Include(NetworkStatus::Local);
    summary.Include(NetworkStatus::Online);
    summary.Include(NetworkStatus::Disconnected);
    assert(summary.Connected == 3 && summary.Total == 4);
    summary.Include(NetworkStatus::Offline);
    assert(summary.Connected == 4 && summary.Total == 5);

    AdapterOrder order;
    assert(order.Column == AdapterColumn::Count);
    order.Select(AdapterColumn::Gateway);
    assert(!order.Descending && order.Key(L"A", ethernet, L"Online") == ethernet.Gateway);
    order.Select(AdapterColumn::Gateway);
    assert(order.Descending);
    order.Select(AdapterColumn::Ip);
    assert(!order.Descending && order.Key(L"A", ethernet, L"Online") == ethernet.Ipv4);
    assert(order.Key(L"B", wifi, L"Local only") == wifi.Ipv6);
    order.Select(AdapterColumn::Dns);
    assert(order.Key(L"A", ethernet, L"Online") == ethernet.Dns);
    order.Select(AdapterColumn::Internet);
    assert(order.Key(L"A", ethernet, L"Online") == L"Online");
    order.Select(AdapterColumn::Name);
    assert(order.Key(L"A", ethernet, L"Online") == L"A");

    using Section = NetworkSection;
    NetworkLayout layout{800};
    int top = layout.Top(Section::Columns, 0, 0) + layout.Header(Section::Columns);
    assert(top == 143);
    const int starts[] = {13, 206, 415, 539, 655};
    for (size_t i = 0; i != 5; ++i)
        assert(layout.Column(i).Left + 13 == starts[i]);
    top += layout.Height(Section::Columns, 0, 5);
    assert(layout.Top(Section::Adapters, top, 5) == 180);
    for (size_t i = 0; i != 4; ++i)
        top += layout.Height(Section::Adapters, i, 4);
    assert(top == 489);
    assert(layout.Top(Section::Services, top, 4) + layout.Header(Section::Services) == 546);
    assert(layout.Height(Section::Services, 0, 2) == 65);
    assert(layout.Height(Section::Adapters, 0, 1) == 78);
    top = layout.Top(Section::Device, 0, 0) + layout.Height(Section::Device, 0, 1);
    top = layout.Top(Section::Addresses, top, 1) + layout.Height(Section::Addresses, 0, 1);
    assert(top == 242);
    assert(layout.Top(Section::Configuration, top, 1) + layout.Header(Section::Configuration) == 288);
    top = layout.Top(Section::Tabs, top, 1) + layout.Height(Section::Tabs, 0, 3);
    top = layout.Top(Section::Networks, top, 3);
    assert(top == 306);
    for (size_t i = 0; i != 5; ++i)
        top += layout.Height(Section::Networks, i, 5);
    assert(top == 573);
    assert(layout.Height(Section::Facts, 4, 8, 2) == 80);
    for (int width : {248, 335, 399, 400, 420, 679, 680, 800})
    {
        NetworkLayout view{width};
        if (!view.Table())
        {
            for (int label : {35, 54, 91})
                assert(view.StatusLeft(label) + 12 + label <= width - 32);
        }
        int right = 0, y = 0;
        for (size_t i = 0; i < (size_t)AdapterColumn::Count; ++i)
        {
            auto box = view.Column(i);
            if (box.Top != y)
            {
                assert(right == width && box.Top == y + 32);
                y += 32;
                right = 0;
            }
            assert(box.Left == right && box.Right > box.Left && box.Right <= width);
            right = box.Right;
        }
        assert(right == width && y + (view.Table() ? 37 : 32) == view.Height(Section::Columns, 0, 5));
    }
    NetworkLayout minimum{248};
    assert(minimum.Header(Section::Columns) == 50);
    assert(minimum.Height(Section::Tabs, 0, 3) == 78);
    return 0;
}
