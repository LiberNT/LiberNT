/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     JSON manifests of drivers and layers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"
#include <string.h>

#define VK_JSON_MAX_SIZE  0x100000
#define VK_JSON_MAX_DEPTH 32

static void vk_json_skip(const char **Text)
{
    while (**Text == ' ' || **Text == '\t' || **Text == '\r' || **Text == '\n')
        (*Text)++;
}

static BOOL vk_json_hex(const char **Text, ULONG *Unit)
{
    ULONG i;
    char c;

    for (*Unit = 0, i = 0; i < 4; i++)
    {
        c = *(*Text)++;
        if (c >= '0' && c <= '9')
            *Unit = *Unit << 4 | (c - '0');
        else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'f')
            *Unit = *Unit << 4 | ((c | 0x20) - 'a' + 10);
        else
            return FALSE;
    }
    return TRUE;
}

static char *vk_json_put(char *Out, ULONG Character)
{
    if (Character < 0x80)
    {
        *Out++ = (char)Character;
    }
    else if (Character < 0x800)
    {
        *Out++ = (char)(0xC0 | Character >> 6);
        *Out++ = (char)(0x80 | (Character & 0x3F));
    }
    else if (Character < 0x10000)
    {
        *Out++ = (char)(0xE0 | Character >> 12);
        *Out++ = (char)(0x80 | (Character >> 6 & 0x3F));
        *Out++ = (char)(0x80 | (Character & 0x3F));
    }
    else
    {
        *Out++ = (char)(0xF0 | Character >> 18);
        *Out++ = (char)(0x80 | (Character >> 12 & 0x3F));
        *Out++ = (char)(0x80 | (Character >> 6 & 0x3F));
        *Out++ = (char)(0x80 | (Character & 0x3F));
    }
    return Out;
}

/* An escaped character is never shorter than its UTF-8 form. */
static char *vk_json_text(const char **Text)
{
    const char *End;
    char *Result, *Out;
    ULONG Unit, Low;

    if (*(*Text)++ != '"')
        return NULL;
    for (End = *Text; *End && *End != '"'; End++)
    {
        if (*End == '\\' && !*++End)
            return NULL;
    }
    if (!*End)
        return NULL;
    Result = Out = vk_alloc(End - *Text + 1);
    if (!Result)
        return NULL;

    while (*Text < End)
    {
        if (**Text != '\\')
        {
            *Out++ = *(*Text)++;
            continue;
        }
        (*Text)++;
        switch (*(*Text)++)
        {
            case '"':  *Out++ = '"';  break;
            case '\\': *Out++ = '\\'; break;
            case '/':  *Out++ = '/';  break;
            case 'b':  *Out++ = '\b'; break;
            case 'f':  *Out++ = '\f'; break;
            case 'n':  *Out++ = '\n'; break;
            case 'r':  *Out++ = '\r'; break;
            case 't':  *Out++ = '\t'; break;
            case 'u':
                if (!vk_json_hex(Text, &Unit) || !Unit)
                    goto Fail;
                if (Unit >= 0xD800 && Unit < 0xDC00)
                {
                    if ((*Text)[0] != '\\' || (*Text)[1] != 'u')
                        goto Fail;
                    *Text += 2;
                    if (!vk_json_hex(Text, &Low) || Low < 0xDC00 || Low > 0xDFFF)
                        goto Fail;
                    Unit = 0x10000 + ((Unit - 0xD800) << 10) + (Low - 0xDC00);
                }
                Out = vk_json_put(Out, Unit);
                break;
            default:
                goto Fail;
        }
    }
    if (*Text != End)
        goto Fail;
    *Text = End + 1;
    *Out = 0;
    return Result;

Fail:
    vk_free(Result);
    return NULL;
}

static struct vk_json *vk_json_parse(const char **Text, ULONG Depth)
{
    static const struct { const char *Word; enum vk_json_type Type; } Words[] =
    {
        { "true", VK_JSON_BOOLEAN }, { "false", VK_JSON_BOOLEAN }, { "null", VK_JSON_NULL }
    };
    struct vk_json *Value, **Link;
    const char *Start;
    SIZE_T Length;
    char Closing;
    ULONG i;

    Value = Depth < VK_JSON_MAX_DEPTH ? vk_alloc(sizeof(*Value)) : NULL;
    if (!Value)
        return NULL;
    vk_json_skip(Text);

    if (**Text == '{' || **Text == '[')
    {
        Value->Type = **Text == '{' ? VK_JSON_OBJECT : VK_JSON_ARRAY;
        Closing = *(*Text)++ == '{' ? '}' : ']';
        Link = &Value->Child;
        vk_json_skip(Text);
        if (**Text == Closing)
        {
            (*Text)++;
            return Value;
        }
        for (;;)
        {
            char *Name = NULL;

            if (Closing == '}')
            {
                vk_json_skip(Text);
                Name = vk_json_text(Text);
                if (!Name)
                    goto Fail;
                vk_json_skip(Text);
                if (*(*Text)++ != ':')
                {
                    vk_free(Name);
                    goto Fail;
                }
            }
            *Link = vk_json_parse(Text, Depth + 1);
            if (!*Link)
            {
                vk_free(Name);
                goto Fail;
            }
            (*Link)->Name = Name;
            Link = &(*Link)->Next;
            vk_json_skip(Text);
            if (**Text == Closing)
            {
                (*Text)++;
                return Value;
            }
            if (*(*Text)++ != ',')
                goto Fail;
        }
    }

    if (**Text == '"')
    {
        Value->Type = VK_JSON_STRING;
        Value->Text = vk_json_text(Text);
        if (Value->Text)
            return Value;
        goto Fail;
    }

    Start = *Text;
    if (*Start == '-' || (*Start >= '0' && *Start <= '9'))
    {
        Value->Type = VK_JSON_NUMBER;
        Length = strspn(Start, "+-.0123456789eE");
    }
    else
    {
        for (i = 0; i < ARRAYSIZE(Words) && strncmp(Start, Words[i].Word, strlen(Words[i].Word)); i++) ;
        if (i == ARRAYSIZE(Words))
            goto Fail;
        Value->Type = Words[i].Type;
        Length = strlen(Words[i].Word);
    }
    Value->Text = vk_alloc(Length + 1);
    if (!Value->Text)
        goto Fail;
    memcpy(Value->Text, Start, Length);
    *Text += Length;
    return Value;

Fail:
    vk_json_free(Value);
    return NULL;
}

void vk_json_free(struct vk_json *Value)
{
    struct vk_json *Next;

    for (; Value; Value = Next)
    {
        Next = Value->Next;
        vk_json_free(Value->Child);
        vk_free(Value->Name);
        vk_free(Value->Text);
        vk_free(Value);
    }
}

struct vk_json *vk_json_read(const WCHAR *Path)
{
    struct vk_json *Value = NULL;
    DWORD Size, Read = 0;
    const char *At;
    HANDLE File;
    char *Text;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    Size = GetFileSize(File, NULL);
    Text = Size < VK_JSON_MAX_SIZE ? vk_alloc((SIZE_T)Size + 1) : NULL;
    if (Text && ReadFile(File, Text, Size, &Read, NULL) && Read == Size)
    {
        At = Text;
        Value = vk_json_parse(&At, 0);
        vk_json_skip(&At);
        if (Value && *At)
        {
            vk_json_free(Value);
            Value = NULL;
        }
    }
    vk_free(Text);
    CloseHandle(File);
    return Value;
}

struct vk_json *vk_json_member(const struct vk_json *Object, const char *Name)
{
    struct vk_json *Value;

    if (!Object || Object->Type != VK_JSON_OBJECT)
        return NULL;
    for (Value = Object->Child; Value && strcmp(Value->Name, Name); Value = Value->Next) ;
    return Value;
}

const char *vk_json_string(const struct vk_json *Object, const char *Name)
{
    const struct vk_json *Value = vk_json_member(Object, Name);

    return Value && Value->Type == VK_JSON_STRING ? Value->Text : NULL;
}
