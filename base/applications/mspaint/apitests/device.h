/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint window without a screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "resource.h"
#include "studio.h"
#include <apitest.h>

class FakeDevice : public Paint::Device
{
public:
    static int LastMenu, LastRun, LastField, LastNumber;

    virtual ~FakeDevice() {}
    int TextWidth(const wchar_t *, int Count, const Paint::Face &Face) { return (int)(Count * Face.Size / 2); }
    int LineHeight(const Paint::Face &Face) { return (int)(Face.Size * 1.25f); }
    void PaintText(const Paint::Surface &, const Paint::Box &, const Paint::Box &, const wchar_t *, int, const Paint::Face &, Paint::Align, Paint::Pixel) {}
    Paint::Mask *TextMask(const wchar_t *Text, int Count, const Paint::Face &Face, int Margin)
    {
        Paint::Mask *Result = Paint::Mask::Create(TextWidth(Text, Count, Face) + 2 * Margin, LineHeight(Face));
        for (int y = 0; Result && y < Result->Height; y++)
            memset(Result->Row(y) + Margin, 255, Result->Width - 2 * Margin);
        return Result;
    }
    const char *IconData(Paint::Icon, int *Size)
    {
        static const char Data[] = "<svg><path d=\"M0 0H20V20H0Z\"/></svg>";
        *Size = sizeof(Data) - 1;
        return Data;
    }
    void Text(int Id, wchar_t *Out, int Size)
    {
        const wchar_t *From = Id == IDS_LAYER_NAME ? L"Layer %d" : Id == IDS_COPY_NAME ? L"%s copy" : L"Text";
        lstrcpynW(Out, From, Size);
    }
    void Invalidate(const Paint::Box &) {}
    void Menu(int Id, const Paint::Box &) { LastMenu = Id; }
    static int LastName;
    void EditLayerName(int index, const Paint::Box &) { LastName = index; }
    void EditColorCode(const Paint::Box &) {}
    void EditNumber(const Paint::Box &, int Field, int Value)
    {
        LastField = Field;
        LastNumber = Value;
    }
    void Run(int Command) { LastRun = Command; }
    void TitleChanged() {}
};
