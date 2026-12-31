/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Address, character set, title and generated page helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "browser.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BROWSER_META_SCAN 4096

static int
StartsWithNoCase(const char *Text, const char *Prefix)
{
    for (; *Prefix; Text++, Prefix++)
    {
        if (tolower((unsigned char)*Text) != tolower((unsigned char)*Prefix))
            return 0;
    }
    return 1;
}

static const char *
FindNoCase(const char *Text, size_t Length, const char *Needle)
{
    size_t NeedleLength = strlen(Needle);

    for (size_t Index = 0; NeedleLength <= Length && Index <= Length - NeedleLength; Index++)
    {
        size_t Match = 0;
        while (Match < NeedleLength &&
               tolower((unsigned char)Text[Index + Match]) == tolower((unsigned char)Needle[Match]))
        {
            Match++;
        }
        if (Match == NeedleLength)
            return Text + Index;
    }
    return NULL;
}

static int
Copy(char *Target, size_t Size, const char *Source, size_t Length)
{
    if (!Size || Length >= Size)
        return 0;
    memcpy(Target, Source, Length);
    Target[Length] = 0;
    return 1;
}

static int
Compose(char *Url, size_t Size, const char *Scheme, const char *Host, const char *End)
{
    size_t SchemeLength = strlen(Scheme), Length = (size_t)(End - Host), Authority = 0;
    int Slash;

    while (Authority < Length && Host[Authority] != '/' && Host[Authority] != '?' && Host[Authority] != '#')
        Authority++;
    Slash = Authority == Length || Host[Authority] != '/';
    if (!Authority || SchemeLength + Length + (size_t)Slash + 1 > Size)
        return 0;
    memcpy(Url, Scheme, SchemeLength);
    memcpy(Url + SchemeLength, Host, Authority);
    if (Slash)
        Url[SchemeLength + Authority] = '/';
    memcpy(Url + SchemeLength + Authority + Slash, Host + Authority, Length - Authority);
    Url[SchemeLength + Length + Slash] = 0;
    return 1;
}

static int
Append(char *Target, size_t Size, size_t *Used, char Character)
{
    if (*Used + 1 >= Size)
        return 0;
    Target[(*Used)++] = Character;
    return 1;
}

static int
HexValue(char Character)
{
    if (Character >= '0' && Character <= '9')
        return Character - '0';
    if (Character >= 'a' && Character <= 'f')
        return Character - 'a' + 10;
    if (Character >= 'A' && Character <= 'F')
        return Character - 'A' + 10;
    return -1;
}

static int
ComposeFileUrl(char *Url, size_t Size, const char *Prefix, const char *Start, const char *End)
{
    static const char Hex[] = "0123456789ABCDEF";
    size_t Used = 0;

    for (; *Prefix; Prefix++)
    {
        if (!Append(Url, Size, &Used, *Prefix))
            return 0;
    }
    for (; Start < End; Start++)
    {
        unsigned char Character = (unsigned char)*Start;

        if (Character < 0x20 || Character == 0x7F)
            return 0;
        if (Character == '\\')
            Character = '/';
        if (Character == ' ' || Character == '#' || Character == '%' || Character == '?' || Character > 0x7F)
        {
            if (!Append(Url, Size, &Used, '%') || !Append(Url, Size, &Used, Hex[Character >> 4]) ||
                !Append(Url, Size, &Used, Hex[Character & 15]))
            {
                return 0;
            }
        }
        else if (!Append(Url, Size, &Used, (char)Character))
        {
            return 0;
        }
    }
    Url[Used] = 0;
    return 1;
}

static int
DecodeFilePath(const char *Url, char *Path, size_t Size)
{
    const char *Scan, *End;
    size_t Used = 0;

    if (!StartsWithNoCase(Url, "file://"))
        return 0;
    Scan = Url + 7;
    End = Scan + strcspn(Scan, "?#");
    if (StartsWithNoCase(Scan, "localhost/"))
        Scan += 9;
    if (*Scan == '/')
    {
        Scan++;
        if (End - Scan < 3 || !isalpha((unsigned char)Scan[0]) || Scan[1] != ':' || Scan[2] != '/')
            return 0;
    }
    else
    {
        const char *Slash = memchr(Scan, '/', (size_t)(End - Scan));
        if (!Slash || Slash == Scan || Slash + 1 == End)
            return 0;
        if (Size < 3)
            return 0;
        Path[Used++] = '\\';
        Path[Used++] = '\\';
    }
    for (; Scan < End; Scan++)
    {
        char Character = *Scan;

        if (Character == '%')
        {
            int High = HexValue(Scan[1]), Low = High < 0 ? -1 : HexValue(Scan[2]);
            if (Low < 0 || (!High && !Low))
                return 0;
            Character = (char)(High * 16 + Low);
            Scan += 2;
        }
        if (Character == '/')
            Character = '\\';
        if (!Append(Path, Size, &Used, Character))
            return 0;
    }
    Path[Used] = 0;
    return 1;
}

int
BrowserFilePath(const char *Url, char *Path, size_t Size)
{
    if (!Path || !Size)
        return 0;
    if (!Url || !DecodeFilePath(Url, Path, Size))
    {
        Path[0] = 0;
        return 0;
    }
    return 1;
}

static int
NormalizeFileUrl(char *Url, size_t Size, const char *Start, size_t Length)
{
    char *Path;
    int Valid;

    if (!Copy(Url, Size, Start, Length))
        return 0;
    memcpy(Url, "file:", 5);
    Path = malloc(Size);
    Valid = Path && DecodeFilePath(Url, Path, Size);
    free(Path);
    if (!Valid)
        Url[0] = 0;
    return Valid;
}

static int
IsDrivePath(const char *Start, size_t Length)
{
    return Length >= 3 && isalpha((unsigned char)Start[0]) && Start[1] == ':' && (Start[2] == '\\' || Start[2] == '/');
}

static int
IsUncPath(const char *Start, size_t Length)
{
    return Length >= 3 && Start[0] == '\\' && Start[1] == '\\' && Start[2] != '\\' && Start[2] != '/' &&
           Start[2] != '?' && Start[2] != '.';
}

int
BrowserNormalizeUrl(const char *Input, char *Url, size_t Size)
{
    const char *Start = Input, *End;
    size_t Length;

    if (!Input || !Url || !Size)
        return 0;
    Url[0] = 0;
    while (*Start && isspace((unsigned char)*Start))
        Start++;
    if (StartsWithNoCase(Start, "view-source:"))
    {
        if (Size <= 12 || StartsWithNoCase(Start + 12, "view-source:") || StartsWithNoCase(Start + 12, "about:") ||
            !BrowserNormalizeUrl(Start + 12, Url + 12, Size - 12))
        {
            Url[0] = 0;
            return 0;
        }
        memcpy(Url, "view-source:", 12);
        return 1;
    }
    End = Start + strlen(Start);
    while (End > Start && isspace((unsigned char)End[-1]))
        End--;
    Length = (size_t)(End - Start);
    if (!Length)
        return 0;
    if (IsDrivePath(Start, Length) && ComposeFileUrl(Url, Size, "file:///", Start, End))
        return 1;
    if (IsUncPath(Start, Length) && ComposeFileUrl(Url, Size, "file://", Start + 2, End))
        return 1;
    Url[0] = 0;
    for (const char *Scan = Start; Scan < End; Scan++)
    {
        if (isspace((unsigned char)*Scan))
            return 0;
    }

    if (Length == 11 && StartsWithNoCase(Start, "about:blank"))
        return Copy(Url, Size, "about:blank", 11);
    if (StartsWithNoCase(Start, "file:"))
        return NormalizeFileUrl(Url, Size, Start, Length);
    if (StartsWithNoCase(Start, "http://") || StartsWithNoCase(Start, "https://"))
    {
        size_t SchemeLength = tolower((unsigned char)Start[4]) == 's' ? 8 : 7;
        char Scheme[9];
        memcpy(Scheme, Start, SchemeLength);
        Scheme[SchemeLength] = 0;
        return Compose(Url, Size, Scheme, Start + SchemeLength, End);
    }

    {
        const char *Colon = memchr(Start, ':', Length);
        const char *Slash = memchr(Start, '/', Length);
        if (Colon && (!Slash || Colon < Slash))
        {
            const char *Port = Colon + 1;
            const char *PortEnd = Slash ? Slash : End;
            if (Port == PortEnd)
                return 0;
            for (; Port < PortEnd; Port++)
            {
                if (!isdigit((unsigned char)*Port))
                    return 0;
            }
        }
        if (*Start == '/' || *Start == '.' || *Start == '\\')
            return 0;
        return Compose(Url, Size, "http://", Start, End);
    }
}

char *
BrowserSearchPage(const char *Html, size_t Length, const char *Url, size_t *PageLength)
{
    static const char Style[] =
        "<style>"
        "@media (min-width:720px){"
        ".header--html .header__form{float:none!important;width:590px!important;max-width:590px!important;"
        "margin-left:auto!important;margin-right:auto!important;padding-left:0!important;padding-right:0!important}"
        "}"
        ".search--header .search__button,.search--header:hover .search__button{"
        "background-color:transparent!important;background-image:url(/assets/loupe_gray.png)!important;"
        "box-sizing:border-box!important;height:44px!important}"
        "</style>";
    const char *Head;
    size_t Index;
    char *Page;

    *PageLength = 0;
    if (!Html || !Url || !StartsWithNoCase(Url, "https://html.duckduckgo.com/"))
        return NULL;
    Head = FindNoCase(Html, Length, "</head>");
    if (!Head)
        return NULL;
    Index = (size_t)(Head - Html);
    Page = malloc(Length + sizeof(Style));
    if (!Page)
        return NULL;
    memcpy(Page, Html, Index);
    memcpy(Page + Index, Style, sizeof(Style) - 1);
    memcpy(Page + Index + sizeof(Style) - 1, Html + Index, Length - Index);
    *PageLength = Length + sizeof(Style) - 1;
    Page[*PageLength] = 0;
    return Page;
}

int
BrowserSearchUrl(BROWSER_SEARCH Engine, const char *Input, char *Url, size_t Size)
{
    static const char Digits[] = "0123456789ABCDEF";
    static const char *const Schemes[] = { "http:", "https:", "file:", "about:", "view-source:", "javascript:",
                                           "vbscript:", "data:", "mailto:" };
    const char *Start = Input, *End;
    const char *Address = Engine == BrowserSearchDuckDuckGo ? "https://html.duckduckgo.com/html/?q="
                                                            : "https://www.google.com/search?q=";
    size_t Used = strlen(Address);

    if (!Input || !Url || !Size)
        return 0;
    Url[0] = 0;
    while (*Start && isspace((unsigned char)*Start))
        Start++;
    End = Start + strlen(Start);
    while (End > Start && isspace((unsigned char)End[-1]))
        End--;
    if (*Start == '?')
    {
        Start++;
        while (Start < End && isspace((unsigned char)*Start))
            Start++;
    }
    else
    {
        size_t Length = (size_t)(End - Start);
        int Word = 1, Spaces = 0;

        for (size_t Index = 0; Index < sizeof(Schemes) / sizeof(Schemes[0]); Index++)
        {
            if (StartsWithNoCase(Start, Schemes[Index]))
                return 0;
        }
        if (*Start == '/' || *Start == '\\' || IsDrivePath(Start, Length))
            return 0;
        for (const char *Scan = Start; Scan < End; Scan++)
        {
            if (isspace((unsigned char)*Scan))
                Spaces = 1;
            else if (strchr(".:/\\?#[", *Scan))
                Word = 0;
        }
        if (!Spaces && (!Word || (Length == 9 && StartsWithNoCase(Start, "localhost"))))
            return 0;
    }
    if (Start == End || Size <= Used)
        return 0;
    memcpy(Url, Address, Used);
    for (; Start < End; Start++)
    {
        unsigned char Character = (unsigned char)*Start;

        if (Size - Used < 4)
        {
            Url[0] = 0;
            return 0;
        }
        if (isspace(Character))
        {
            Url[Used++] = '+';
        }
        else if (Character < 0x80 && (isalnum(Character) || strchr("-_.~", Character)))
        {
            Url[Used++] = (char)Character;
        }
        else
        {
            Url[Used++] = '%';
            Url[Used++] = Digits[Character >> 4];
            Url[Used++] = Digits[Character & 15];
        }
    }
    Url[Used] = 0;
    return 1;
}

static void
MediaType(const char *ContentType, char *Type, size_t Size)
{
    size_t Length = 0;

    if (!Size)
        return;
    while (ContentType && *ContentType && isspace((unsigned char)*ContentType))
        ContentType++;
    while (ContentType && ContentType[Length] && ContentType[Length] != ';' && Length + 1 < Size)
    {
        Type[Length] = (char)tolower((unsigned char)ContentType[Length]);
        Length++;
    }
    while (Length && isspace((unsigned char)Type[Length - 1]))
        Length--;
    Type[Length] = 0;
}

BROWSER_CONTENT
BrowserContentKind(const char *ContentType)
{
    static const char *const Html[] = { "text/html", "application/xhtml+xml" };
    static const char *const Text[] = { "text/plain", "text/css", "text/javascript", "text/xml", "text/csv",
                                        "application/javascript", "application/json", "application/xml" };
    static const char *const Images[] = { "image/png", "image/jpeg", "image/gif", "image/bmp", "image/svg+xml",
                                          "image/x-icon", "image/vnd.microsoft.icon" };
    char Type[128];

    MediaType(ContentType, Type, sizeof(Type));
    if (!Type[0])
        return BrowserContentHtml;
    for (size_t Index = 0; Index < sizeof(Html) / sizeof(Html[0]); Index++)
    {
        if (!strcmp(Type, Html[Index]))
            return BrowserContentHtml;
    }
    for (size_t Index = 0; Index < sizeof(Text) / sizeof(Text[0]); Index++)
    {
        if (!strcmp(Type, Text[Index]))
            return BrowserContentText;
    }
    for (size_t Index = 0; Index < sizeof(Images) / sizeof(Images[0]); Index++)
    {
        if (!strcmp(Type, Images[Index]))
            return BrowserContentImage;
    }
    return BrowserContentDownload;
}

static int
TakeValue(const char *Value, const char *End, char *Charset, size_t Size)
{
    size_t Length = 0;

    while (Value < End && (isspace((unsigned char)*Value) || *Value == '"' || *Value == '\''))
        Value++;
    while (Value + Length < End &&
           (isalnum((unsigned char)Value[Length]) || (Value[Length] && strchr("-_.:", Value[Length]))))
        Length++;
    return Length && Copy(Charset, Size, Value, Length);
}

int
BrowserCharset(const char *ContentType, const char *Body, size_t Length, char *Charset, size_t Size)
{
    const char *Found;
    size_t Scan = Length < BROWSER_META_SCAN ? Length : BROWSER_META_SCAN;

    if (!Size)
        return 0;
    Charset[0] = 0;
    if (ContentType && (Found = FindNoCase(ContentType, strlen(ContentType), "charset=")))
        return TakeValue(Found + 8, ContentType + strlen(ContentType), Charset, Size);
    if (Body && Length >= 3 && (unsigned char)Body[0] == 0xEF && (unsigned char)Body[1] == 0xBB &&
        (unsigned char)Body[2] == 0xBF)
    {
        return Copy(Charset, Size, "utf-8", 5);
    }
    for (const char *Meta = Body; Body && (Meta = FindNoCase(Meta, Scan - (size_t)(Meta - Body), "<meta"));)
    {
        const char *Close = memchr(Meta, '>', Scan - (size_t)(Meta - Body));
        const char *End = Close ? Close : Body + Scan;
        if ((Found = FindNoCase(Meta, (size_t)(End - Meta), "charset=")))
            return TakeValue(Found + 8, End, Charset, Size);
        Meta += 5;
    }
    return 0;
}

unsigned
BrowserCodePage(const char *Charset)
{
    static const struct
    {
        const char *Name;
        unsigned CodePage;
    } Names[] = {
        { "utf-8", 0 },           { "utf8", 0 },          { "us-ascii", 1252 },      { "ascii", 1252 },
        { "iso-8859-1", 1252 },   { "iso_8859-1", 1252 }, { "latin1", 1252 },        { "l1", 1252 },
        { "cp1252", 1252 },       { "iso-8859-13", 28603 }, { "iso-8859-15", 28605 }, { "shift_jis", 932 },
        { "shift-jis", 932 },     { "sjis", 932 },        { "windows-31j", 932 },    { "euc-jp", 20932 },
        { "gb2312", 936 },        { "gbk", 936 },         { "gb18030", 54936 },      { "big5", 950 },
        { "euc-kr", 949 },        { "ks_c_5601-1987", 949 }, { "koi8-r", 20866 },    { "koi8-u", 21866 },
    };
    char Lower[32];
    size_t Length = 0;

    if (!Charset)
        return 0;
    while (Charset[Length] && Length + 1 < sizeof(Lower))
    {
        Lower[Length] = (char)tolower((unsigned char)Charset[Length]);
        Length++;
    }
    Lower[Length] = 0;
    for (size_t Index = 0; Index < sizeof(Names) / sizeof(Names[0]); Index++)
    {
        if (!strcmp(Lower, Names[Index].Name))
            return Names[Index].CodePage;
    }
    if (!strncmp(Lower, "windows-125", 11) && Lower[11] >= '0' && Lower[11] <= '8' && !Lower[12])
        return 1250 + (unsigned)(Lower[11] - '0');
    if (!strncmp(Lower, "iso-8859-", 9) && Lower[9] >= '2' && Lower[9] <= '9' && !Lower[10])
        return 28590 + (unsigned)(Lower[9] - '0');
    return 0;
}

static size_t
PutUtf8(char *Target, unsigned long Code)
{
    if (Code < 0x80)
    {
        Target[0] = (char)Code;
        return 1;
    }
    if (Code < 0x800)
    {
        Target[0] = (char)(0xC0 | (Code >> 6));
        Target[1] = (char)(0x80 | (Code & 0x3F));
        return 2;
    }
    if (Code < 0x10000)
    {
        Target[0] = (char)(0xE0 | (Code >> 12));
        Target[1] = (char)(0x80 | ((Code >> 6) & 0x3F));
        Target[2] = (char)(0x80 | (Code & 0x3F));
        return 3;
    }
    Target[0] = (char)(0xF0 | (Code >> 18));
    Target[1] = (char)(0x80 | ((Code >> 12) & 0x3F));
    Target[2] = (char)(0x80 | ((Code >> 6) & 0x3F));
    Target[3] = (char)(0x80 | (Code & 0x3F));
    return 4;
}

size_t
BrowserTitle(const char *Html, size_t Length, char *Title, size_t Size)
{
    static const struct
    {
        const char *Name;
        unsigned long Code;
    } Entities[] = { { "amp;", '&' }, { "lt;", '<' }, { "gt;", '>' }, { "quot;", '"' }, { "apos;", '\'' },
                     { "nbsp;", ' ' } };
    const char *Open, *Start, *Stop;
    size_t Out = 0;
    int Space = 0, Truncated = 0;

    if (!Size)
        return 0;
    Title[0] = 0;
    if (!Html || !(Open = FindNoCase(Html, Length, "<title")))
        return 0;
    Start = memchr(Open, '>', Length - (size_t)(Open - Html));
    if (!Start)
        return 0;
    Start++;
    Stop = FindNoCase(Start, Length - (size_t)(Start - Html), "</title");
    if (!Stop)
        return 0;

    for (const char *Scan = Start; Scan < Stop;)
    {
        char Encoded[4];
        size_t Bytes = 1;
        unsigned long Code = (unsigned char)*Scan;
        size_t Advance = 1;

        if (*Scan == '&')
        {
            size_t Left = (size_t)(Stop - Scan - 1);
            if (Left > 1 && Scan[1] == '#')
            {
                char *Next;
                int Hex = Left > 2 && (Scan[2] == 'x' || Scan[2] == 'X');
                unsigned long Value = strtoul(Scan + (Hex ? 3 : 2), &Next, Hex ? 16 : 10);
                if (Next < Stop && *Next == ';' && Value && Value <= 0x10FFFF)
                {
                    Code = Value;
                    Advance = (size_t)(Next - Scan) + 1;
                }
            }
            else
            {
                for (size_t Index = 0; Index < sizeof(Entities) / sizeof(Entities[0]); Index++)
                {
                    size_t NameLength = strlen(Entities[Index].Name);
                    if (NameLength <= Left && !strncmp(Scan + 1, Entities[Index].Name, NameLength))
                    {
                        Code = Entities[Index].Code;
                        Advance = NameLength + 1;
                        break;
                    }
                }
            }
            Bytes = PutUtf8(Encoded, Code);
        }
        else
        {
            Encoded[0] = *Scan;
        }
        Scan += Advance;

        if (Bytes == 1 && isspace((unsigned char)Encoded[0]))
        {
            Space = Out != 0;
            continue;
        }
        if (Out + Space + Bytes >= Size)
        {
            Truncated = 1;
            break;
        }
        if (Space)
        {
            Title[Out++] = ' ';
            Space = 0;
        }
        memcpy(Title + Out, Encoded, Bytes);
        Out += Bytes;
    }
    if (Truncated && Out)
    {
        size_t Lead = Out - 1, Expected;
        while (Lead && ((unsigned char)Title[Lead] & 0xC0) == 0x80)
            Lead--;
        unsigned char First = (unsigned char)Title[Lead];
        Expected = First < 0x80 ? 1 : First >= 0xF0 ? 4 : First >= 0xE0 ? 3 : 2;
        if (Out - Lead < Expected)
            Out = Lead;
    }
    Title[Out] = 0;
    return Out;
}

static size_t
PercentDecode(const char *Text, size_t Length, char *Target, size_t Size)
{
    size_t Out = 0;

    for (size_t Index = 0; Index < Length && Out + 1 < Size; Index++)
    {
        if (Text[Index] == '%' && Index + 2 < Length && isxdigit((unsigned char)Text[Index + 1]) &&
            isxdigit((unsigned char)Text[Index + 2]))
        {
            char Hex[3] = { Text[Index + 1], Text[Index + 2], 0 };
            Target[Out++] = (char)strtoul(Hex, NULL, 16);
            Index += 2;
        }
        else
        {
            Target[Out++] = Text[Index];
        }
    }
    Target[Out] = 0;
    return Out;
}

static size_t
CleanFileName(char *Name, size_t Length)
{
    for (size_t Index = 0; Index < Length; Index++)
    {
        unsigned char Character = (unsigned char)Name[Index];
        if (Character < 0x20 || strchr("\\/:*?\"<>|", Character))
            Name[Index] = '_';
    }
    while (Length && (Name[Length - 1] == '.' || Name[Length - 1] == ' '))
        Name[--Length] = 0;
    return Length;
}

void
BrowserFileName(const char *Disposition, const char *Url, char *Name, size_t Size)
{
    const char *Found;
    size_t Length = 0;

    if (!Size)
        return;
    Name[0] = 0;
    if (Disposition && (Found = FindNoCase(Disposition, strlen(Disposition), "filename*=")))
    {
        const char *Value = strstr(Found, "''");
        if (Value)
        {
            Value += 2;
            Length = PercentDecode(Value, strcspn(Value, "; \t"), Name, Size);
        }
    }
    if (!Length && Disposition && (Found = FindNoCase(Disposition, strlen(Disposition), "filename=")))
    {
        const char *Value = Found + 9;
        size_t ValueLength;
        if (*Value == '"')
        {
            Value++;
            ValueLength = strcspn(Value, "\"");
        }
        else
        {
            ValueLength = strcspn(Value, "; \t");
        }
        Length = ValueLength < Size ? ValueLength : Size - 1;
        memcpy(Name, Value, Length);
        Name[Length] = 0;
    }
    if (!Length && Url)
    {
        const char *Path = strstr(Url, "://");
        const char *Stop, *Slash;
        Path = Path ? strchr(Path + 3, '/') : NULL;
        if (Path)
        {
            Stop = Path + strcspn(Path, "?#");
            Slash = Stop;
            while (Slash > Path && Slash[-1] != '/')
                Slash--;
            Length = PercentDecode(Slash, (size_t)(Stop - Slash), Name, Size);
        }
    }

    if (!CleanFileName(Name, Length))
        Copy(Name, Size, "download", 8);
}

void
BrowserSuggestedName(const char *Suggested, const char *Url, char *Name, size_t Size)
{
    size_t Length = Suggested ? strlen(Suggested) : 0;

    if (!Size)
        return;
    if (Length >= Size)
    {
        Length = Size - 1;
        while (Length && ((unsigned char)Suggested[Length] & 0xC0) == 0x80)
            Length--;
    }
    if (!Length || !Copy(Name, Size, Suggested, Length) || !CleanFileName(Name, Length))
        BrowserFileName(NULL, Url, Name, Size);
}

static char *
Escape(const char *Text, size_t Length, size_t *Escaped)
{
    char *Result = Length < ((size_t)-1 - 1) / 6 ? malloc(Length * 6 + 1) : NULL;
    size_t Out = 0;

    if (!Result)
        return NULL;
    for (size_t Index = 0; Index < Length; Index++)
    {
        const char *Entity = NULL;
        switch (Text[Index])
        {
            case '&': Entity = "&amp;"; break;
            case '<': Entity = "&lt;"; break;
            case '>': Entity = "&gt;"; break;
            case '"': Entity = "&quot;"; break;
        }
        if (Entity)
        {
            memcpy(Result + Out, Entity, strlen(Entity));
            Out += strlen(Entity);
        }
        else
        {
            Result[Out++] = Text[Index];
        }
    }
    Result[Out] = 0;
    *Escaped = Out;
    return Result;
}

static char *
Wrap(const char *Before, const char *Text, size_t Length, const char *After, size_t *PageLength)
{
    size_t Escaped = 0, Total;
    char *Inner = Escape(Text, Length, &Escaped), *Page;

    if (!Inner)
        return NULL;
    Total = strlen(Before) + Escaped + strlen(After);
    Page = malloc(Total + 1);
    if (Page)
    {
        size_t BeforeLength = strlen(Before);
        memcpy(Page, Before, BeforeLength);
        memcpy(Page + BeforeLength, Inner, Escaped);
        memcpy(Page + BeforeLength + Escaped, After, strlen(After) + 1);
        *PageLength = Total;
    }
    free(Inner);
    return Page;
}

char *
BrowserTextPage(const char *Text, size_t Length, size_t *PageLength)
{
    return Wrap("<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head><body style=\"margin:8px\">"
                "<pre style=\"white-space:pre-wrap\">",
                Text, Length, "</pre></body></html>", PageLength);
}

char *
BrowserImagePage(const char *Url, size_t *PageLength)
{
    return Wrap("<!DOCTYPE html><html><body style=\"margin:0;background-color:#0e0e0e;text-align:center\"><img src=\"",
                Url, strlen(Url), "\" style=\"max-width:100%\"></body></html>", PageLength);
}

char *
BrowserMessagePage(const char *Heading, const char *Detail, size_t *PageLength)
{
    size_t HeadingLength = 0, DetailLength = 0;
    char *EscapedHeading = Escape(Heading, strlen(Heading), &HeadingLength);
    char *EscapedDetail = Escape(Detail, strlen(Detail), &DetailLength);
    char *Page = NULL;
    static const char Format[] = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head>"
                                 "<body style=\"font-family:sans-serif;margin:32px;color:#202020\">"
                                 "<h2 style=\"font-weight:normal\">%s</h2><p style=\"color:#606060\">%s</p></body></html>";

    if (EscapedHeading && EscapedDetail)
    {
        size_t Size = sizeof(Format) + HeadingLength + DetailLength;
        Page = malloc(Size);
        if (Page)
        {
            int Written = snprintf(Page, Size, Format, EscapedHeading, EscapedDetail);
            *PageLength = Written > 0 ? (size_t)Written : 0;
        }
    }
    free(EscapedHeading);
    free(EscapedDetail);
    return Page;
}

const char *
BrowserFileType(const char *Path)
{
    static const struct
    {
        const char *Extension;
        const char *Type;
    } Types[] = {
        { "html", "text/html" },  { "htm", "text/html" },       { "xhtml", "application/xhtml+xml" },
        { "xht", "application/xhtml+xml" },                      { "txt", "text/plain" },
        { "log", "text/plain" },  { "ini", "text/plain" },      { "csv", "text/csv" },
        { "css", "text/css" },    { "js", "text/javascript" },  { "json", "application/json" },
        { "xml", "text/xml" },    { "png", "image/png" },       { "jpg", "image/jpeg" },
        { "jpeg", "image/jpeg" }, { "gif", "image/gif" },       { "bmp", "image/bmp" },
        { "ico", "image/x-icon" }, { "svg", "image/svg+xml" },
    };
    const char *Name = Path, *Extension;

    if (!Path)
        return "application/octet-stream";
    for (const char *Scan = Path; *Scan; Scan++)
    {
        if (*Scan == '\\' || *Scan == '/')
            Name = Scan + 1;
    }
    Extension = strrchr(Name, '.');
    if (!Extension || !Extension[1])
        return "application/octet-stream";
    Extension++;
    for (size_t Index = 0; Index < sizeof(Types) / sizeof(Types[0]); Index++)
    {
        if (strlen(Extension) == strlen(Types[Index].Extension) && StartsWithNoCase(Extension, Types[Index].Extension))
            return Types[Index].Type;
    }
    return "application/octet-stream";
}

int
BrowserAllowedTarget(const char *PageUrl, const char *Target)
{
    if (!PageUrl || !Target)
        return 0;
    if (StartsWithNoCase(Target, "http://") || StartsWithNoCase(Target, "https://"))
        return 1;
    return StartsWithNoCase(Target, "file:") && StartsWithNoCase(PageUrl, "file:");
}

int
BrowserCommandLineAddress(const char *Tail, char *Address, size_t Size)
{
    const char *Start = Tail, *End;

    if (!Address || !Size)
        return 0;
    Address[0] = 0;
    if (!Tail)
        return 0;
    for (;;)
    {
        while (*Start && isspace((unsigned char)*Start))
            Start++;
        if (*Start != '-' && *Start != '/')
            break;
        while (*Start && !isspace((unsigned char)*Start))
            Start++;
    }
    End = Start + strlen(Start);
    while (End > Start && isspace((unsigned char)End[-1]))
        End--;
    if (End - Start >= 2 && *Start == '"' && End[-1] == '"')
    {
        Start++;
        End--;
    }
    if (Start == End)
        return 0;
    return Copy(Address, Size, Start, (size_t)(End - Start));
}

/* setup.exe, setup (1).exe, setup (2).exe; the two endings of source.tar.gz stay together */
int
BrowserNumberedName(const char *Name, unsigned Number, char *Result, size_t Size)
{
    size_t Length = strlen(Name), Stem = Length;
    int Written;

    while (Stem > 1 && Name[Stem - 1] != '.')
        Stem--;
    Stem = Stem > 1 ? Stem - 1 : Length;
    if (Stem > 4 && Stem < Length && Name[Stem - 4] == '.' && (Name[Stem - 3] | 0x20) == 't' &&
        (Name[Stem - 2] | 0x20) == 'a' && (Name[Stem - 1] | 0x20) == 'r')
    {
        Stem -= 4;
    }
    if (Number)
        Written = snprintf(Result, Size, "%.*s (%u)%s", (int)Stem, Name, Number, Name + Stem);
    else
        Written = snprintf(Result, Size, "%s", Name);
    return Written >= 0 && (size_t)Written < Size;
}

/* The file of a bookmark: its title, or the host when there is none */
int
BrowserBookmarkFile(const char *Title, const char *Url, char *Name, size_t Size)
{
    char Stem[121];
    size_t Length;
    int Written;

    while (Title && isspace((unsigned char)*Title))
        Title++;
    Length = Title ? strlen(Title) : 0;
    if (Length >= sizeof(Stem))
    {
        Length = sizeof(Stem) - 1;
        while (Length && ((unsigned char)Title[Length] & 0xC0) == 0x80)
            Length--;
    }
    if (Length)
        memcpy(Stem, Title, Length);
    Stem[Length] = 0;
    if (!CleanFileName(Stem, Length))
    {
        char Clean[4096];
        const char *Host = BrowserWithoutLogin(Url, Clean, sizeof(Clean)) ? strstr(Clean, "://") : NULL;

        Host = Host ? Host + 3 : "";
        Length = strcspn(Host, "/?#");
        if (Host[0] != '[' && memchr(Host, ':', Length))
            Length = strcspn(Host, ":");
        if (!Length || !Copy(Stem, sizeof(Stem), Host, Length) || !CleanFileName(Stem, Length))
            Copy(Stem, sizeof(Stem), "Bookmark", 8);
    }
    Written = snprintf(Name, Size, "%s.url", Stem);
    return Written >= 0 && (size_t)Written < Size;
}

int
BrowserWithoutLogin(const char *Url, char *Result, size_t Size)
{
    const char *Host = strstr(Url, "://"), *End, *Start;
    size_t Head;

    Host = Host ? Host + 3 : Url;
    End = Host + strcspn(Host, "/?#");
    for (Start = End; Host != Url && Start > Host && Start[-1] != '@'; Start--)
        ;
    Head = (size_t)(Host - Url);
    if (Head + strlen(Start) >= Size)
        return 0;
    memcpy(Result, Url, Head);
    memcpy(Result + Head, Start, strlen(Start) + 1);
    return 1;
}

int
BrowserShortcutText(const char *Url, char *Text, size_t Size)
{
    static const char Head[] = "[InternetShortcut]\r\nURL=", Digits[] = "0123456789ABCDEF";
    size_t Out = sizeof(Head) - 1;
    char Clean[4096];

    if (Size < sizeof(Head) || !BrowserWithoutLogin(Url, Clean, sizeof(Clean)))
        return 0;
    memcpy(Text, Head, Out);
    for (Url = Clean; *Url; Url++)
    {
        unsigned char Character = (unsigned char)*Url;

        if (Out + 6 > Size)
            return 0;
        if (Character > 0x20 && Character < 0x7F)
        {
            Text[Out++] = (char)Character;
            continue;
        }
        Text[Out++] = '%';
        Text[Out++] = Digits[Character >> 4];
        Text[Out++] = Digits[Character & 15];
    }
    if (Out + 3 > Size)
        return 0;
    memcpy(Text + Out, "\r\n", 3);
    return 1;
}

/* FIXME: shortcuts written as UTF-16 are not read */
int
BrowserShortcutUrl(const char *Text, size_t Length, char *Url, size_t Size)
{
    const char *End = Text + Length;
    int Section = 0;

    while (Text < End)
    {
        const char *Line = Text, *Stop = memchr(Text, '\n', (size_t)(End - Text)), *Equals;

        Stop = Stop ? Stop : End;
        Text = Stop < End ? Stop + 1 : End;
        while (Line < Stop && isspace((unsigned char)*Line))
            Line++;
        while (Stop > Line && isspace((unsigned char)Stop[-1]))
            Stop--;
        if (Line < Stop && *Line == '[')
        {
            Section = Stop - Line == 18 && FindNoCase(Line, 18, "[internetshortcut]") != NULL;
            continue;
        }
        Equals = Section && Line < Stop ? memchr(Line, '=', (size_t)(Stop - Line)) : NULL;
        if (!Equals || Equals - Line < 3 || FindNoCase(Line, 3, "url") != Line)
            continue;
        Line += 3;
        while (Line < Equals && isspace((unsigned char)*Line))
            Line++;
        if (Line != Equals)
            continue;
        for (Line++; Line < Stop && isspace((unsigned char)*Line); Line++)
            ;
        return Line < Stop && Copy(Url, Size, Line, (size_t)(Stop - Line));
    }
    return 0;
}

/* -1 when the size is not known */
int
BrowserDownloadPercent(unsigned long long Received, unsigned long long Total)
{
    int Percent;

    if (!Total || Received > Total)
        return -1;
    if (Received == Total)
        return 100;
    Percent = (int)((double)Received * 100 / (double)Total);
    return Percent > 99 ? 99 : Percent;
}

int
BrowserDownloadComplete(unsigned long long Received, unsigned long long Total)
{
    return Received >= Total;
}
