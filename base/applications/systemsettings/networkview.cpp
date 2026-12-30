/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compact adapter, wireless and network service views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "networkview.h"

using namespace ShellFrame;

COLORREF
NetworkView::Color(NetworkStatus status) const
{
    if (Theme.IsHighContrast())
        return Theme.Colors().Text;
    switch (status)
    {
        case NetworkStatus::Online: return Dark() ? RGB(112, 223, 176) : RGB(0, 110, 75);
        case NetworkStatus::Local: return Dark() ? RGB(255, 210, 125) : RGB(134, 83, 0);
        case NetworkStatus::Offline: return Dark() ? RGB(255, 152, 137) : RGB(173, 47, 31);
        default: return Theme.Colors().TextSecondary;
    }
}

void
NetworkView::Text(const std::wstring &text, int left, int right, int center, HFONT font, COLORREF color, UINT align) const
{
    if (right <= left)
        return;
    RECT rc = {left, center - Scale(10), right, center + Scale(10)};
    Canvas.Text(text.c_str(), rc, font, color, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
}

void
NetworkView::Glyph(LPCWSTR icon, int x, int center, int size, COLORREF color) const
{
    int edge = Scale(size), top = center - edge / 2;
    if (icon)
        Canvas.Icon(icon, RECT{x, top, x + edge, top + edge}, color);
}

void
NetworkView::AdapterRow(const SettingRow &row, const RECT &rc) const
{
    const auto &c = Theme.Colors();
    const auto &a = row.Addresses;
    NetworkLayout layout{MulDiv(rc.right - rc.left, 96, Theme.Dpi())};
    bool table = layout.Table();
    bool single = layout.SingleColumn();
    int mid = (rc.top + rc.bottom) / 2, l = rc.left, r = rc.right;
    int center = table ? mid : rc.top + Scale(26);
    auto column = [&](AdapterColumn id) { return l + Scale(layout.Column((size_t)id).Left + 13); };
    int internet = column(AdapterColumn::Internet);
    if (!table)
    {
        int width = Canvas.MeasureText(row.Value.c_str(), Theme.Font(TextStyle::Caption)).cx;
        internet = l + Scale(layout.StatusLeft(MulDiv(width, 96, Theme.Dpi())));
    }
    int end = table ? column(AdapterColumn::Ip) - Scale(8) : internet - Scale(8);
    HFONT caption = Theme.Font(TextStyle::Caption);
    COLORREF icon = row.Status == NetworkStatus::Disconnected ? c.TextTertiary : Dark() ? RGB(169, 223, 191) : c.Link;
    Glyph(row.Icon, l + Scale(15), center, 20, icon);
    Glyph(L"chevron_right_16_regular", r - Scale(29), center, 16, c.TextTertiary);
    Text(row.Title, l + Scale(44), end, center - (row.Detail.empty() ? 0 : Scale(10)), Theme.Font(TextStyle::BodyStrong), c.Text);
    Text(row.Detail, l + Scale(44), end, center + Scale(10), caption, c.TextSecondary);
    COLORREF status = Color(row.Status);
    Canvas.FillEllipse(RECT{internet, center - Scale(3), internet + Scale(6), center + Scale(3)}, status);
    Text(row.Value, internet + Scale(12), r - Scale(32), center, caption, status);

    if (table)
    {
        int ip = column(AdapterColumn::Ip), gateway = column(AdapterColumn::Gateway), dns = column(AdapterColumn::Dns);
        Text(AdapterAddresses::First(a.Ipv4), ip, gateway - Scale(8), mid - (a.Ipv6.empty() ? 0 : Scale(9)), caption, c.Text);
        if (!a.Ipv6.empty())
            Text(AdapterAddresses::First(a.Ipv6), ip, gateway - Scale(8), mid + Scale(10), caption, c.TextSecondary);
        Text(AdapterAddresses::First(a.Gateway), gateway, dns - Scale(6), mid, caption, c.Text);
        Text(AdapterAddresses::First(a.Dns), dns, internet - Scale(6), mid - (a.AlternateDns.empty() ? 0 : Scale(9)), caption, c.Text);
        if (!a.AlternateDns.empty())
            Text(a.AlternateDns, dns, internet - Scale(6), mid + Scale(10), caption, c.Text);
        return;
    }

    int start = l + Scale(15), right = r - Scale(15);
    int split = single ? start : l + (r - l) / 2;
    int limit = single ? right : split - Scale(8);
    int y = rc.top + Scale(63);
    Text(AdapterAddresses::First(a.Ipv4), start, limit, y, caption, c.Text);
    if (!a.Ipv6.empty())
        Text(AdapterAddresses::First(a.Ipv6), start, limit, y + Scale(20), caption, c.TextSecondary);
    if (single)
        y += Scale(43);
    int value = split + Scale(80);
    Text(Str(IDS_NET_GATEWAY), split, value - Scale(6), y, caption, c.TextSecondary);
    Text(AdapterAddresses::First(a.Gateway), value, right, y, caption, c.Text);
    Text(Str(IDS_NET_DNS), split, value - Scale(6), y + Scale(20), caption, c.TextSecondary);
    Text(AdapterAddresses::First(a.Dns), value, right, y + Scale(20), caption, c.Text);
    if (!a.AlternateDns.empty())
        Text(a.AlternateDns, value, right, y + Scale(40), caption, c.Text);
}

int
NetworkView::State(const SettingRow &row, int left, int right, int center) const
{
    HFONT font = Theme.Font(TextStyle::Caption);
    int x = max(left + Scale(14), right - (int)Canvas.MeasureText(row.Value.c_str(), font).cx);
    COLORREF color = Color(row.Status);
    if (x >= right)
        return right;
    Canvas.FillEllipse(RECT{x - Scale(14), center - Scale(3), x - Scale(7), center + Scale(4)}, color);
    Text(row.Value, x, right, center, font, color, DT_RIGHT);
    return x - Scale(24);
}

void
NetworkView::Switch(const RECT &track, const SettingRow &row) const
{
    const Palette &c = Theme.Colors();
    COLORREF muted = row.Enabled ? c.TextSecondary : c.TextDisabled;
    if (row.Checked)
        Canvas.FillRound(track, Theme.ScaleF(11), row.Enabled ? Accent() : muted);
    else
        Canvas.FrameRound(track, Theme.ScaleF(11), muted);
    int x = row.Checked ? track.right - Scale(18) : track.left + Scale(4);
    int mid = (track.top + track.bottom) / 2;
    Canvas.FillEllipse(RECT{x, mid - Scale(7), x + Scale(14), mid + Scale(7)}, row.Checked ? c.Window : muted);
}

void
NetworkView::Row(const SettingGroup &group, size_t index, const RECT &rc, bool hot, bool pressed) const
{
    using Section = NetworkSection;
    const SettingRow &row = group.Rows[index];
    const Section section = group.Network;
    const Palette &c = Theme.Colors();
    int l = rc.left, r = rc.right, t = rc.top, mid = (t + rc.bottom) / 2;
    NetworkLayout layout{MulDiv(r - l, 96, Theme.Dpi())};
    bool first = !index, last = index + 1 == group.Rows.size(), narrow = layout.Stacked();
    bool single = layout.SingleColumn();
    HFONT strong = Theme.Font(TextStyle::BodyStrong), caption = Theme.Font(TextStyle::Caption);
    COLORREF muted = c.TextSecondary, ink = row.Enabled ? c.Text : c.TextDisabled;
    COLORREF accent = row.Enabled ? Accent() : c.TextDisabled;
    COLORREF fill = pressed ? c.SubtlePressed : hot ? c.CardHover : c.Card;
    COLORREF line = Dark() ? RGB(61, 61, 61) : c.Divider;

    if (section == Section::Columns)
    {
        COLORREF background = Dark() ? RGB(50, 52, 52) : c.ControlFill;
        COLORREF color = hot ? ink : muted;
        RECT head = {l - (first ? 0 : Scale(6)), t, r + (last ? 0 : Scale(6)), rc.bottom + Scale(6)};
        Canvas.FillRound(head, Theme.ScaleF(6), pressed ? c.SubtlePressed : hot ? c.CardHover : background);
        int start = l + Scale(13);
        int arrow = min(r - Scale(18), start + (int)Canvas.MeasureText(row.Title.c_str(), caption).cx + Scale(5));
        Text(row.Title, start, arrow - Scale(2), mid, caption, color);
        Glyph(row.Icon, arrow, mid, 16, color);
        return;
    }
    if (section == Section::Device)
    {
        RECT tile = {l + Scale(1), t, l + Scale(42), rc.bottom};
        Canvas.FillRound(tile, Theme.ScaleF(11), Dark() ? RGB(56, 55, 64) : c.Selected);
        Glyph(row.Icon, l + Scale(11), mid, 20, Accent());
        int end = r - Scale(53), start = end - Canvas.MeasureText(row.Value.c_str(), Label).cx;
        Text(row.Title, l + Scale(55), start - Scale(10), t + Scale(11), Heading, c.Text);
        Text(row.Detail, l + Scale(55), start - Scale(10), t + Scale(32), caption, muted);
        Text(row.Value, start, end, mid, Label, muted, DT_RIGHT);
        return;
    }
    if (section == Section::Tabs)
    {
        if (last)
        {
            RECT button = {l, t + Scale(2), r, rc.bottom - Scale(2)};
            COLORREF fg = Dark() && row.Enabled ? RGB(23, 35, 42) : c.AccentText;
            Canvas.FillRound(button, Theme.ScaleF(6), row.Enabled ? (Dark() ? accent : c.Accent) : c.ControlFill);
            Glyph(row.Icon, l + Scale(13), mid, 20, fg);
            Text(row.Title, l + Scale(40), r - Scale(10), mid, Label, fg);
        }
        else
        {
            Text(row.Title, l, r, mid, Label, row.Checked || hot ? accent : muted);
            if (row.Checked)
                Canvas.Fill(RECT{l, rc.bottom - Scale(2), r, rc.bottom}, accent);
        }
        return;
    }

    bool joined = section == Section::Adapters || section == Section::Networks || section == Section::Facts ||
                  section == Section::Editor;
    bool border = section == Section::Adapters || section == Section::Configuration;
    bool tight = section == Section::Configuration || section == Section::Properties ||
                 section == Section::Adapters || section == Section::Services;
    float radius = Theme.ScaleF(tight ? 6 : 10);
    RECT panel = rc;
    if (joined)
    {
        if (!first || section == Section::Adapters)
            panel.top -= Scale(11);
        if (!last)
            panel.bottom += Scale(11);
    }
    auto &graphics = Canvas.Graphics();
    auto clip = graphics.Save();
    graphics.SetClip(Gdiplus::Rect(l, t, r - l, rc.bottom - t), Gdiplus::CombineModeIntersect);
    Canvas.FillRound(panel, radius, fill);
    if (border)
        Canvas.FrameRound(panel, radius, line);
    if (joined && (!first || section == Section::Adapters) && section != Section::Editor)
    {
        int pad = Scale(section == Section::Adapters ? 2 : section == Section::Facts ? 18 : 15);
        Canvas.Fill(RECT{l + pad, t, r - pad, t + Scale(1)}, line);
    }
    graphics.Restore(clip);
    if (row.Kind == RowKind::Text)
    {
        Text(row.Title, l + Scale(18), r - Scale(18), mid, Label, muted);
        return;
    }

    if (section == Section::Editor)
    {
        if (row.Kind != RowKind::Button)
        {
            int bottom = rc.bottom - Scale(10);
            Text(row.Title, l + Scale(22), r - Scale(22), bottom - Scale(58), Label, ink);
            if (row.Kind == RowKind::Info)
                Canvas.FrameRound(RECT{l + Scale(22), bottom - Scale(42), r - Scale(22), bottom}, Theme.ScaleF(5), c.ControlStroke);
        }
        return;
    }
    if (section == Section::Join)
    {
        RECT card = {l + Scale(19), t + Scale(17), r - Scale(19), t + Scale(89)};
        Canvas.FillRound(card, Theme.ScaleF(6), c.ControlFill);
        const UINT labels[] = {IDS_WIFI_SIGNAL, IDS_WIFI_SECURITY, IDS_WIFI_BAND};
        int width = (card.right - card.left) / 4;
        Glyph(row.Icon, card.left + width / 2 - Scale(12), t + Scale(53), 24, ink);
        for (int i = 0; i < 3; ++i)
        {
            int x = card.left + (i + 1) * width;
            Text(Str(labels[i]), x, x + width, t + Scale(42), caption, muted, DT_CENTER);
            Text(row.Options[i], x, x + width, t + Scale(65), strong, ink, DT_CENTER);
        }
        Text(row.Title, card.left, card.right, t + Scale(115), Label, muted);
        Text(row.Detail, card.left, card.right, t + Scale(140), Label, muted);
        return;
    }

    if (section == Section::Adapters)
    {
        AdapterRow(row, rc);
        return;
    }
    if (section == Section::Addresses)
    {
        int stateLeft = narrow ? l + (r - l) / 2 : l + (r - l) * 2 / 3;
        int end = State(row, stateLeft, r - Scale(17), narrow ? t + Scale(20) : mid);
        const wchar_t *names[] = {L"IPv4", L"MAC", L"IPv6"};
        const auto &a = row.Addresses;
        const std::wstring values[] = {AdapterAddresses::First(a.Ipv4), AdapterAddresses::First(a.Mac), AdapterAddresses::First(a.Ipv6)};
        int edge = narrow ? r - Scale(14) : end;
        int x[] = {l + Scale(17), l + (r - l) / 4, l + (r - l) * 9 / 16, edge};
        for (int i = 0; i < 3; ++i)
        {
            int left = narrow ? x[0] : x[i], y = narrow ? t + Scale(20 + 35 * i) : mid - Scale(10);
            Text(names[i], left, narrow ? l + Scale(72) : x[i + 1], y, narrow ? Label : strong, ink);
            Text(values[i], narrow ? l + Scale(74) : left, narrow ? (i ? edge : end) : x[i + 1] - Scale(6),
                 narrow ? y : mid + Scale(11), caption, muted);
        }
        return;
    }
    if (section == Section::Services)
    {
        Glyph(row.Icon, l + Scale(20), mid, 20, c.Glyph);
        Glyph(L"chevron_right_16_regular", r - Scale(35), mid, 16, muted);
        int end = r - Scale(61), start = end - Canvas.MeasureText(row.Value.c_str(), Label).cx;
        Text(row.Title, l + Scale(56), start - Scale(8), t + Scale(23), strong, ink);
        if (single)
        {
            RECT detail = {l + Scale(56), t + Scale(36), r - Scale(36), rc.bottom - Scale(4)};
            Canvas.Text(row.Detail.c_str(), detail, caption, muted, DT_WORDBREAK | DT_END_ELLIPSIS);
        }
        else
            Text(row.Detail, l + Scale(56), start - Scale(10), t + Scale(44), caption, muted);
        Text(row.Value, start, end, single ? t + Scale(23) : mid, Label, muted, DT_RIGHT);
    }
    else if (section == Section::Configuration)
    {
        int end = r - Scale(42);
        Text(row.Title, l + Scale(16), end, mid - Scale(10), strong, ink);
        Text(row.Detail, l + Scale(16), end, mid + Scale(11), caption, muted);
        Glyph(row.Icon, r - Scale(32), mid, 16, accent);
    }
    else if (section == Section::Properties)
    {
        Glyph(row.Icon, l + Scale(16), mid, 16, ink);
        Text(row.Title, l + Scale(40), r - Scale(44), mid, Label, ink);
        Glyph(L"chevron_right_16_regular", r - Scale(32), mid, 16, muted);
    }
    else if (section == Section::Facts)
    {
        int split = l + (r - l) * 36 / 100, y = t + Scale(first ? 23 : 19);
        Text(row.Title, l + Scale(18), single ? r - Scale(18) : split - Scale(6), y, Label, muted);
        if (single)
        {
            split = l + Scale(18);
            y += Scale(21);
        }
        for (const auto &value : row.Options)
        {
            Text(value, split, r - Scale(18), y, Label, ink, DT_RIGHT);
            y += Scale(21);
        }
    }
    else if (section == Section::Networks)
    {
        int width = max(Scale(82), (int)Canvas.MeasureText(row.Action.c_str(), Label).cx + Scale(24));
        RECT action = {r - Scale(19) - width, mid - Scale(15), r - Scale(19), mid + Scale(16)};
        int icon = row.Icon && !lstrcmpW(row.Icon, L"wifi_off_20_regular") ? 20 : 24;
        Glyph(row.Icon, l + Scale(single ? 11 : 23), single ? t + Scale(22) : mid, icon, row.Accent ? accent : c.Glyph);
        int start = l + Scale(65), split = l + (r - l) * 27 / 100;
        int end = action.left - Scale(row.Checked ? 38 : 10);
        int signal = end - Canvas.MeasureText(row.Value.c_str(), Label).cx;
        if (single)
        {
            OffsetRect(&action, 0, Scale(15));
            start = l + Scale(43);
            Text(row.Title, start, r - Scale(15), t + Scale(19), strong, ink);
            Text(row.Detail, start, action.left - Scale(5), t + Scale(40), caption, row.Accent ? Color(row.Status) : muted);
            Text(row.Value, start, action.left - Scale(5), t + Scale(62), caption, muted);
        }
        else
        {
            Text(row.Title, start, (narrow ? signal : split) - Scale(8), narrow ? mid - Scale(10) : mid, strong, ink);
            Text(row.Detail, narrow ? start : split, (narrow ? end : signal) - Scale(8), narrow ? mid + Scale(10) : mid,
                 Label, row.Accent ? Color(row.Status) : muted);
            Text(row.Value, signal, end, narrow ? mid - Scale(10) : mid, Label, muted, DT_RIGHT);
        }
        if (row.Checked)
            Glyph(L"lock_closed_16_regular", single ? l + Scale(15) : action.left - Scale(30), single ? t + Scale(62) : mid, 16, muted);
        Canvas.FillRound(action, Theme.ScaleF(6), Dark() ? RGB(54, 54, 54) : c.ControlFill);
        Canvas.FrameRound(action, Theme.ScaleF(6), Dark() ? RGB(79, 79, 79) : c.ControlStroke);
        Text(row.Action, action.left, action.right, (action.top + action.bottom) / 2, Label, row.Accent ? accent : ink, DT_CENTER);
    }
}
