/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The start page and the list of recently viewed sites it shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "browser.h"
#include "startpage.h"

typedef struct _TEXT
{
    char *Data;
    size_t Length;
    size_t Size;
    int Failed;
} TEXT;

static void
Append(TEXT *Text, const char *Data, size_t Length)
{
    if (Text->Failed)
        return;
    if (Text->Size - Text->Length <= Length)
    {
        size_t Size = (Text->Length + Length + 1) * 2;
        char *Grown = realloc(Text->Data, Size);

        if (!Grown)
        {
            Text->Failed = 1;
            return;
        }
        Text->Data = Grown;
        Text->Size = Size;
    }
    memcpy(Text->Data + Text->Length, Data, Length);
    Text->Length += Length;
    Text->Data[Text->Length] = 0;
}

static void
AppendText(TEXT *Text, const char *Data)
{
    Append(Text, Data, strlen(Data));
}

static void
AppendEscaped(TEXT *Text, const char *Data)
{
    for (; *Data; Data++)
    {
        switch (*Data)
        {
            case '&': AppendText(Text, "&amp;"); break;
            case '<': AppendText(Text, "&lt;"); break;
            case '>': AppendText(Text, "&gt;"); break;
            case '"': AppendText(Text, "&quot;"); break;
            default: Append(Text, Data, 1); break;
        }
    }
}

static void
AppendEncoded(TEXT *Text, const char *Data)
{
    static const char Digits[] = "0123456789ABCDEF";

    for (; *Data; Data++)
    {
        unsigned char Character = (unsigned char)*Data;
        char Code[3] = { '%', Digits[Character >> 4], Digits[Character & 15] };

        if (Character < 0x80 && isalnum(Character))
            Append(Text, Data, 1);
        else
            Append(Text, Code, sizeof(Code));
    }
}

static char *
Finish(TEXT *Text, size_t *Length)
{
    if (Text->Failed)
    {
        free(Text->Data);
        return NULL;
    }
    if (Length)
        *Length = Text->Length;
    return Text->Data;
}

static int
SameStart(const char *Text, const char *Prefix)
{
    for (; *Prefix; Text++, Prefix++)
    {
        if (tolower((unsigned char)*Text) != *Prefix)
            return 0;
    }
    return 1;
}

int
StartNext(const char **List, char *Url, size_t UrlSize, char *Title, size_t TitleSize)
{
    while (*List && **List)
    {
        const char *Line = *List, *Tab;
        size_t Length = strcspn(Line, "\r\n"), UrlLength;

        *List = Line + Length + strspn(Line + Length, "\r\n");
        Tab = memchr(Line, '\t', Length);
        if (!Tab)
            continue;
        UrlLength = (size_t)(Tab - Line);
        Length -= UrlLength + 1;
        if (!UrlLength || UrlLength >= UrlSize || Length >= TitleSize)
            continue;
        memcpy(Url, Line, UrlLength);
        Url[UrlLength] = 0;
        memcpy(Title, Tab + 1, Length);
        Title[Length] = 0;
        return 1;
    }
    return 0;
}

/* The host and port, without a leading www. */
int
StartSite(const char *Url, char *Site, size_t Size)
{
    size_t Length;

    if (SameStart(Url, "http://"))
        Url += 7;
    else if (SameStart(Url, "https://"))
        Url += 8;
    else
        return 0;
    Length = strcspn(Url, "/?#");
    for (size_t Index = Length; Index; Index--)
    {
        if (Url[Index - 1] == '@')
        {
            Url += Index;
            Length -= Index;
            break;
        }
    }
    if (Length > 4 && SameStart(Url, "www."))
    {
        Url += 4;
        Length -= 4;
    }
    if (!Length || Length >= Size)
        return 0;
    for (size_t Index = 0; Index < Length; Index++)
        Site[Index] = (char)tolower((unsigned char)Url[Index]);
    Site[Length] = 0;
    return 1;
}

static int
HasParameter(const char *Path, const char *Name)
{
    size_t Length = strlen(Name);

    for (Path = strpbrk(Path, "?&#"); Path; Path = strpbrk(Path + 1, "?&#"))
    {
        if (SameStart(Path + 1, Name) && Path[1 + Length] == '=')
            return 1;
    }
    return 0;
}

static int
IsSearch(const char *Path)
{
    static const char *const Names[] = { "q", "query", "search_query", "wd" };
    size_t Length = strcspn(Path, "?#");

    for (size_t Index = 0; Index < sizeof(Names) / sizeof(Names[0]); Index++)
    {
        if (HasParameter(Path, Names[Index]))
            return 1;
    }
    if (Path[Length] != '?')
        return 0;
    if (Length && Path[Length - 1] == '/')
        Length--;
    return Length >= 7 && SameStart(Path + Length - 7, "/search");
}

int
StartListed(const char *Url)
{
    char Site[START_TITLE_LENGTH];
    const char *Path;

    if (strlen(Url) >= START_URL_LENGTH || strpbrk(Url, "\t\r\n") || !StartSite(Url, Site, sizeof(Site)))
        return 0;
    Path = strstr(Url, "://") + 3;
    Path += strcspn(Path, "/?#");
    if (!strncmp(Site, "google.", 7) && SameStart(Path, "/sorry"))
        return 0;
    return strcmp(Site, "html.duckduckgo.com") && !IsSearch(Path);
}

static char *
Change(const char *List, const char *Url, const char *Title, int Add)
{
    char Site[START_TITLE_LENGTH], Other[START_TITLE_LENGTH], OldUrl[START_URL_LENGTH], OldTitle[START_TITLE_LENGTH];
    char Clean[START_URL_LENGTH];
    TEXT Text = { 0 };
    int Count = 0;

    if (!StartSite(Url, Site, sizeof(Site)) || !BrowserWithoutLogin(Url, Clean, sizeof(Clean)))
        return NULL;
    AppendText(&Text, "");
    if (Add)
    {
        size_t Length = strlen(Title);

        if (Length >= START_TITLE_LENGTH)
        {
            Length = START_TITLE_LENGTH - 1;
            while (Length && ((unsigned char)Title[Length] & 0xC0) == 0x80)
                Length--;
        }
        AppendText(&Text, Clean);
        AppendText(&Text, "\t");
        for (size_t Index = 0; Index < Length; Index++)
            Append(&Text, (unsigned char)Title[Index] < 0x20 ? " " : Title + Index, 1);
        AppendText(&Text, "\n");
        Count++;
    }
    while (Count < START_SITES && StartNext(&List, OldUrl, sizeof(OldUrl), OldTitle, sizeof(OldTitle)))
    {
        if (!StartSite(OldUrl, Other, sizeof(Other)) || !strcmp(Site, Other))
            continue;
        AppendText(&Text, OldUrl);
        AppendText(&Text, "\t");
        AppendText(&Text, OldTitle);
        AppendText(&Text, "\n");
        Count++;
    }
    return Finish(&Text, NULL);
}

char *
StartAdd(const char *List, const char *Url, const char *Title)
{
    return StartListed(Url) ? Change(List, Url, Title, 1) : NULL;
}

char *
StartRemove(const char *List, const char *Url)
{
    return Change(List, Url, "", 0);
}

static int
Hex(char Digit)
{
    if (isdigit((unsigned char)Digit))
        return Digit - '0';
    return isxdigit((unsigned char)Digit) ? (Digit | 0x20) - 'a' + 10 : -1;
}

static int
Decode(const char *Url, const char *Prefix, char *Text, size_t Size)
{
    size_t Length = 0;

    if (strncmp(Url, Prefix, strlen(Prefix)))
        return 0;
    for (Url += strlen(Prefix); *Url && *Url != '&' && *Url != '#'; Url++)
    {
        char Character = *Url == '+' ? ' ' : *Url;

        if (*Url == '%' && Hex(Url[1]) >= 0 && Hex(Url[2]) >= 0)
        {
            Character = (char)(Hex(Url[1]) << 4 | Hex(Url[2]));
            Url += 2;
        }
        if (!Character || Length + 1 >= Size)
            return 0;
        Text[Length++] = Character;
    }
    Text[Length] = 0;
    return Length != 0;
}

/* What was typed in the box of the start page */
int
StartQuery(const char *Url, char *Text, size_t Size)
{
    return Decode(Url, START_ADDRESS "?q=", Text, Size);
}

/* The site whose delete button was clicked */
int
StartRemoval(const char *Url, char *Text, size_t Size)
{
    return Decode(Url, START_REMOVE, Text, Size);
}

static int
Attribute(const char *Tag, const char *End, const char *Name, const char **Value, size_t *Length)
{
    while (Tag < End)
    {
        const char *Start, *Data = NULL;
        size_t NameLength, DataLength = 0;

        while (Tag < End && (isspace((unsigned char)*Tag) || *Tag == '/'))
            Tag++;
        Start = Tag;
        while (Tag < End && !isspace((unsigned char)*Tag) && *Tag != '=' && *Tag != '/')
            Tag++;
        NameLength = (size_t)(Tag - Start);
        while (Tag < End && isspace((unsigned char)*Tag))
            Tag++;
        if (Tag < End && *Tag == '=')
        {
            Tag++;
            while (Tag < End && isspace((unsigned char)*Tag))
                Tag++;
            if (Tag < End && (*Tag == '"' || *Tag == '\''))
            {
                char Quote = *Tag++;
                Data = Tag;
                while (Tag < End && *Tag != Quote)
                    Tag++;
                DataLength = (size_t)(Tag - Data);
                if (Tag < End)
                    Tag++;
            }
            else
            {
                Data = Tag;
                while (Tag < End && !isspace((unsigned char)*Tag))
                    Tag++;
                DataLength = (size_t)(Tag - Data);
            }
        }
        else if (!NameLength)
        {
            break;
        }
        if (Data && NameLength == strlen(Name) && SameStart(Start, Name))
        {
            *Value = Data;
            *Length = DataLength;
            return 1;
        }
    }
    return 0;
}

static int
IconSize(const char *Rel, size_t RelLength, const char *Sizes, size_t SizesLength)
{
    int Size = 0;

    for (size_t Index = 0; Index < RelLength;)
    {
        size_t Start = Index;

        while (Index < RelLength && !isspace((unsigned char)Rel[Index]))
            Index++;
        if (Index - Start == 4 && SameStart(Rel + Start, "icon"))
            Size = 16;
        else if (Index - Start == 16 && SameStart(Rel + Start, "apple-touch-icon"))
            Size = 180;
        while (Index < RelLength && isspace((unsigned char)Rel[Index]))
            Index++;
    }
    if (Size && SizesLength && isdigit((unsigned char)*Sizes))
    {
        Size = 0;
        for (size_t Index = 0; Index < SizesLength && Index < 4 && isdigit((unsigned char)Sizes[Index]); Index++)
            Size = Size * 10 + Sizes[Index] - '0';
    }
    return Size;
}

/* The smallest icon with at least 32 pixels, or else the largest */
int
StartIconLink(const char *Html, size_t Length, char *Href, size_t Size)
{
    const char *End = Html + Length;
    int Best = 0;

    for (; Html < End; Html++)
    {
        const char *Tag, *Rel, *Link, *Sizes = "";
        size_t RelLength, LinkLength, SizesLength = 0, Out = 0;
        char Quote = 0;
        int Icon;

        if (*Html != '<' || End - Html < 7)
            continue;
        if (SameStart(Html, "<body"))
            break;
        if (!SameStart(Html, "<link") || !isspace((unsigned char)Html[5]))
            continue;
        Tag = Html + 5;
        for (Html = Tag; Html < End && (Quote || *Html != '>'); Html++)
        {
            if (Quote ? *Html == Quote : *Html == '"' || *Html == '\'')
                Quote = Quote ? 0 : *Html;
        }
        if (!Attribute(Tag, Html, "rel", &Rel, &RelLength) || !Attribute(Tag, Html, "href", &Link, &LinkLength))
            continue;
        Attribute(Tag, Html, "sizes", &Sizes, &SizesLength);
        Icon = IconSize(Rel, RelLength, Sizes, SizesLength);
        if (!Icon || !LinkLength || LinkLength >= Size || (Best && (Best < 32 ? Icon <= Best : Icon < 32 || Icon >= Best)))
            continue;
        Best = Icon;
        for (size_t Index = 0; Index < LinkLength; Index++)
        {
            Href[Out++] = Link[Index];
            if (LinkLength - Index >= 5 && SameStart(Link + Index, "&amp;"))
                Index += 4;
        }
        Href[Out] = 0;
    }
    return Best != 0;
}

static int
IsPicture(const unsigned char *Data, size_t Length)
{
    if (Length >= 4 && (!memcmp(Data, "\x89PNG", 4) || !memcmp(Data, "GIF8", 4) || !memcmp(Data, "\xFF\xD8\xFF", 3)))
        return 1;
    for (size_t Index = 0; Index + 4 <= Length && Index < 1024; Index++)
    {
        if (!memcmp(Data + Index, "<svg", 4))
            return 1;
    }
    return 0;
}

/* The web view shows the first picture of an icon file, so this leaves only the one that fits best */
unsigned char *
StartIcon(const unsigned char *Data, size_t Length, size_t *IconLength)
{
    static const unsigned char Magic[] = { 0, 0, 1, 0 };
    size_t Entry = 0, Bytes = Length, Offset = 0;
    unsigned char *Icon;

    if (Length >= 22 && !memcmp(Data, Magic, sizeof(Magic)))
    {
        size_t Count = Data[4] | (size_t)Data[5] << 8;
        int Best = 0, BestDepth = 0;

        for (size_t Index = 0; Index < Count && 6 + (Index + 1) * 16 <= Length; Index++)
        {
            const unsigned char *Item = Data + 6 + Index * 16;
            size_t ItemBytes = Item[8] | (size_t)Item[9] << 8 | (size_t)Item[10] << 16 | (size_t)Item[11] << 24;
            size_t ItemOffset = Item[12] | (size_t)Item[13] << 8 | (size_t)Item[14] << 16 | (size_t)Item[15] << 24;
            int Width = Item[0] ? Item[0] : 256, Depth = Item[6];

            if (!ItemBytes || ItemOffset > Length || ItemBytes > Length - ItemOffset)
                continue;
            if (Best && (Width == Best ? Depth <= BestDepth : Best < 32 ? Width < Best : Width < 32 || Width > Best))
                continue;
            Best = Width;
            BestDepth = Depth;
            Entry = 6 + Index * 16;
            Bytes = ItemBytes;
            Offset = ItemOffset;
        }
        if (!Best)
            return NULL;
    }
    else if (!IsPicture(Data, Length))
    {
        return NULL;
    }
    Icon = malloc(Bytes + 22);
    if (!Icon)
        return NULL;
    if (!Entry)
    {
        memcpy(Icon, Data, Bytes);
        *IconLength = Bytes;
        return Icon;
    }
    memcpy(Icon, Magic, sizeof(Magic));
    Icon[4] = 1;
    Icon[5] = 0;
    memcpy(Icon + 6, Data + Entry, 12);
    Icon[18] = 22;
    Icon[19] = Icon[20] = Icon[21] = 0;
    memcpy(Icon + 22, Data + Offset, Bytes);
    *IconLength = Bytes + 22;
    return Icon;
}

char *
StartDataUrl(const unsigned char *Data, size_t Length)
{
    static const char Digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    TEXT Text = { 0 };

    AppendText(&Text, "data:;base64,");
    for (size_t Index = 0; Index < Length; Index += 3)
    {
        unsigned Bits = (unsigned)Data[Index] << 16 | (Index + 1 < Length ? Data[Index + 1] << 8 : 0) |
                        (Index + 2 < Length ? Data[Index + 2] : 0);
        char Four[4] = { Digits[Bits >> 18], Digits[Bits >> 12 & 63], '=', '=' };

        if (Index + 1 < Length)
            Four[2] = Digits[Bits >> 6 & 63];
        if (Index + 2 < Length)
            Four[3] = Digits[Bits & 63];
        Append(&Text, Four, sizeof(Four));
    }
    return Finish(&Text, NULL);
}

char *
StartHtml(const START_TEXTS *Texts, const char *List, char *const *Icons, size_t *PageLength)
{
    static const char Head[] =
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>"
        "body{margin:0;background:#fff;color:#212121;font:12px 'Segoe UI',sans-serif}"
        "form{display:flex;align-items:center;box-sizing:border-box;max-width:600px;height:50px;margin:110px auto 0;"
        "padding:0 20px;border:1px solid #ccc;border-radius:25px}"
        "form img{width:20px;height:20px;margin-right:12px}"
        "input{flex:1;height:30px;border:0;padding:0;outline:0;background:#fff;font:15px 'Segoe UI',sans-serif}"
        "h2{margin:56px 0 18px;text-align:center;font-size:13px;font-weight:600}"
        ".sites{display:flex;flex-wrap:wrap;justify-content:center;max-width:800px;margin:0 auto}"
        ".card{position:relative;width:88px;margin:0 6px 16px}"
        ".site{display:block;color:#212121;text-decoration:none;text-align:center}"
        ".tile{display:flex;align-items:center;justify-content:center;width:64px;height:64px;margin:0 auto 8px;"
        "border-radius:12px;background:#f0f0f0;font-size:26px}"
        ".tile img{width:32px;height:32px}"
        ".name{display:block;height:32px;line-height:16px;overflow:hidden}"
        ".remove{display:flex;visibility:hidden;align-items:center;justify-content:center;box-sizing:border-box;"
        "position:absolute;top:-8px;right:2px;width:24px;height:24px;border:1px solid #ccc;border-radius:12px;background:#fff}"
        ".remove img{width:12px;height:12px}"
        ".card:hover .remove{visibility:visible}.remove:hover{background:#dedede}"
        "</style></head><body><form action=\"" START_ADDRESS "\">";
    char Url[START_URL_LENGTH], Title[START_TITLE_LENGTH], Site[START_TITLE_LENGTH];
    TEXT Text = { 0 };
    int Index;

    AppendText(&Text, Head);
    if (Texts->Logo)
    {
        AppendText(&Text, "<img src=\"");
        AppendEscaped(&Text, Texts->Logo);
        AppendText(&Text, "\">");
    }
    AppendText(&Text, "<input name=\"q\" placeholder=\"");
    AppendEscaped(&Text, Texts->Hint);
    AppendText(&Text, "\"></form>");
    for (Index = 0; Index < START_SITES && StartNext(&List, Url, sizeof(Url), Title, sizeof(Title)); Index++)
    {
        if (!StartSite(Url, Site, sizeof(Site)))
            strcpy(Site, "?");
        if (!Index)
        {
            AppendText(&Text, "<h2>");
            AppendEscaped(&Text, Texts->Heading);
            AppendText(&Text, "</h2><div class=\"sites\">");
        }
        AppendText(&Text, "<div class=\"card\"><a class=\"site\" href=\"");
        AppendEscaped(&Text, Url);
        AppendText(&Text, "\"><span class=\"tile\">");
        if (Icons && Icons[Index])
        {
            AppendText(&Text, "<img src=\"");
            AppendEscaped(&Text, Icons[Index]);
            AppendText(&Text, "\">");
        }
        else
        {
            char Letter[2] = { (char)toupper((unsigned char)Site[0]), 0 };
            AppendEscaped(&Text, Letter);
        }
        AppendText(&Text, "</span><span class=\"name\">");
        AppendEscaped(&Text, Title[0] ? Title : Site);
        AppendText(&Text, "</span></a><a class=\"remove\" title=\"");
        AppendEscaped(&Text, Texts->Remove);
        AppendText(&Text, "\" href=\"" START_REMOVE);
        AppendEncoded(&Text, Url);
        AppendText(&Text, "\"><img src=\"");
        AppendEscaped(&Text, Texts->RemoveIcon);
        AppendText(&Text, "\"></a></div>");
    }
    if (Index)
        AppendText(&Text, "</div>");
    AppendText(&Text, "</body></html>");
    return Finish(&Text, PageLength);
}
