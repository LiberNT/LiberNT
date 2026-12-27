/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Picture files and the clipboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "layerfile.h"

#include <windows.h>

namespace Paint
{

enum class LoadResult
{
    Good,
    Failed,
    TooLarge,
    Empty
};

LoadResult LoadPicture(const wchar_t *path, const wchar_t *layerName, Document **document);
bool SavePicture(const Document *document, const wchar_t *path);
bool SaveImage(const Image *image, const wchar_t *path);
bool KeepsLayers(const wchar_t *path);
bool IsPsdName(const wchar_t *path);
bool CopyImage(HWND owner, const Image *image);
Image *PasteClipboard(HWND owner);
HBITMAP MakeSection(HDC dc, int width, int height, void **bits);

}
