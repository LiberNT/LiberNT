/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Address, character set, title and generated page helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <stddef.h>

typedef enum _BROWSER_CONTENT
{
    BrowserContentDownload,
    BrowserContentHtml,
    BrowserContentText,
    BrowserContentImage
} BROWSER_CONTENT;

typedef enum _BROWSER_SEARCH
{
    BrowserSearchGoogle,
    BrowserSearchDuckDuckGo
} BROWSER_SEARCH;

int BrowserNormalizeUrl(const char *Input, char *Url, size_t Size);
int BrowserSearchUrl(BROWSER_SEARCH Engine, const char *Input, char *Url, size_t Size);
char *BrowserSearchPage(const char *Html, size_t Length, const char *Url, size_t *PageLength);
BROWSER_CONTENT BrowserContentKind(const char *ContentType);
int BrowserCharset(const char *ContentType, const char *Body, size_t Length, char *Charset, size_t Size);
unsigned BrowserCodePage(const char *Charset);
size_t BrowserTitle(const char *Html, size_t Length, char *Title, size_t Size);
void BrowserSuggestedName(const char *Suggested, const char *Url, char *Name, size_t Size);
void BrowserFileName(const char *Disposition, const char *Url, char *Name, size_t Size);
int BrowserNumberedName(const char *Name, unsigned Number, char *Result, size_t Size);
int BrowserBookmarkFile(const char *Title, const char *Url, char *Name, size_t Size);
int BrowserWithoutLogin(const char *Url, char *Result, size_t Size);
int BrowserShortcutText(const char *Url, char *Text, size_t Size);
int BrowserShortcutUrl(const char *Text, size_t Length, char *Url, size_t Size);
int BrowserDownloadPercent(unsigned long long Received, unsigned long long Total);
int BrowserDownloadComplete(unsigned long long Received, unsigned long long Total);
char *BrowserTextPage(const char *Text, size_t Length, size_t *PageLength);
char *BrowserImagePage(const char *Url, size_t *PageLength);
char *BrowserMessagePage(const char *Heading, const char *Detail, size_t *PageLength);
int BrowserFilePath(const char *Url, char *Path, size_t Size);
const char *BrowserFileType(const char *Path);
int BrowserAllowedTarget(const char *PageUrl, const char *Target);
int BrowserCommandLineAddress(const char *Tail, char *Address, size_t Size);
