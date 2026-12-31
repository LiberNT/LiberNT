/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The start page and the list of recently viewed sites it shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>

#define START_SITES 8
#define START_URL_LENGTH 2048
#define START_TITLE_LENGTH 256
#define START_ADDRESS "http://start.invalid/"
#define START_REMOVE START_ADDRESS "remove?u="

typedef struct _START_TEXTS
{
    const char *Logo;
    const char *Hint;
    const char *Heading;
    const char *RemoveIcon;
    const char *Remove;
} START_TEXTS;

/* A list has a line for each site, the newest first: address, tab, title */
int StartNext(const char **List, char *Url, size_t UrlSize, char *Title, size_t TitleSize);
int StartSite(const char *Url, char *Site, size_t Size);
int StartListed(const char *Url);
char *StartAdd(const char *List, const char *Url, const char *Title);
char *StartRemove(const char *List, const char *Url);
int StartQuery(const char *Url, char *Text, size_t Size);
int StartRemoval(const char *Url, char *Text, size_t Size);
int StartIconLink(const char *Html, size_t Length, char *Href, size_t Size);
unsigned char *StartIcon(const unsigned char *Data, size_t Length, size_t *IconLength);
char *StartDataUrl(const unsigned char *Data, size_t Length);
char *StartHtml(const START_TEXTS *Texts, const char *List, char *const *Icons, size_t *PageLength);
