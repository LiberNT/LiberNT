/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command line encoding, installation settings and WSL environment selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LX_ENV_COPY 1
#define LX_ENV_PATH 2
#define LX_ENV_LIST 4
#define LX_ENABLE_INTEROP 1
#define LX_APPEND_NT_PATH 2

static inline int
LxQuote(wchar_t *Buffer, size_t Capacity, size_t *Position, const wchar_t *Arg)
{
    size_t At = *Position, Slashes;
    if (At >= Capacity || Capacity - At < 3)
        return 0;
    Buffer[At++] = '"';
    for (;;)
    {
        for (Slashes = 0; *Arg == '\\'; Arg++)
            Slashes++;
        if (!*Arg || *Arg == '"')
            Slashes = Slashes * 2 + (*Arg == '"');
        if (Slashes >= Capacity - At || Capacity - At - Slashes < 2)
            return 0;
        while (Slashes--)
            Buffer[At++] = '\\';
        if (!*Arg)
            break;
        Buffer[At++] = *Arg++;
    }
    Buffer[At++] = '"';
    Buffer[At] = 0;
    *Position = At;
    return 1;
}

static inline int
LxBatchSafe(const wchar_t *Arg)
{
    if (!*Arg)
        return 0;
    for (; *Arg; Arg++)
    {
        if (!((*Arg >= 'a' && *Arg <= 'z') || (*Arg >= 'A' && *Arg <= 'Z') ||
              (*Arg >= '0' && *Arg <= '9') || *Arg == '_' || *Arg == '.' || *Arg == '/' || *Arg == ':' || *Arg == '\\' || *Arg == '-'))
            return 0;
    }
    return 1;
}

static inline int
LxEnvFlags(const char *List, const char *Name, size_t Length, int IntoLinux)
{
    const char *End, *Flags;
    if (!Length || !List)
        return 0;
    while (*List)
    {
        int Bits = LX_ENV_COPY;
        for (End = List; *End && *End != ':'; End++)
            continue;
        for (Flags = List; Flags < End && *Flags != '/'; Flags++)
            continue;
        if ((size_t)(Flags - List) == Length && !strncmp(List, Name, Length))
        {
            while (Flags < End && ++Flags < End)
            {
                switch (*Flags)
                {
                    case 'p': Bits |= LX_ENV_PATH; break;
                    case 'l': Bits |= LX_ENV_LIST; break;
                    case 'u': if (!IntoLinux) return 0; break;
                    case 'w': if (IntoLinux) return 0; break;
                    default: return 0;
                }
            }
            return Bits;
        }
        List = *End ? End + 1 : End;
    }
    return 0;
}

static inline char *
LxTrimSetting(char *Line)
{
    char *End;
    while (*Line == ' ' || *Line == '\t')
        Line++;
    End = Line + strlen(Line);
    while (End > Line && (End[-1] == ' ' || End[-1] == '\t' || End[-1] == '\r'))
        *--End = 0;
    return Line;
}

static inline unsigned
LxConfig(char *Data, unsigned Flags)
{
    int Active = 0;
    while (Data && *Data)
    {
        char *Line = Data, *Value, *p;
        unsigned Bit = 0;
        Data = strchr(Line, '\n');
        if (Data)
            *Data++ = 0;
        for (p = Line; *p && *p != '#' && *p != ';'; p++)
            if (*p >= 'A' && *p <= 'Z')
                *p += 'a' - 'A';
        *p = 0;
        Line = LxTrimSetting(Line);
        if (*Line == '[')
            Active = !strcmp(Line, "[interop]");
        else if (Active && (Value = strchr(Line, '=')) != NULL)
        {
            *Value++ = 0;
            Value = LxTrimSetting(Value);
            Line = LxTrimSetting(Line);
            if (!strcmp(Line, "enabled"))
                Bit = LX_ENABLE_INTEROP;
            if (!strcmp(Line, "appendwindowspath"))
                Bit = LX_APPEND_NT_PATH;
            if (strcmp(Value, "true") && strcmp(Value, "1") && strcmp(Value, "yes") && strcmp(Value, "on"))
                Flags &= ~Bit;
        }
    }
    return Flags & (LX_ENABLE_INTEROP | LX_APPEND_NT_PATH);
}

static inline int
LxDrivePath(char *Out, size_t Size, const char *Source, const char *Relative)
{
    size_t Length = strlen(Source), i;
    const char *Start, *p;
    if (Length < 2 || (Source[0] | 32) < 'a' || (Source[0] | 32) > 'z' || Source[1] != ':' ||
        (Length > 2 && Source[2] != '\\' && Source[2] != '/') || strchr(Source + 2, ':'))
        return 0;
    while (Length > 2 && (Source[Length - 1] == '\\' || Source[Length - 1] == '/'))
        Length--;
    if (Length >= Size || Size - Length < 2 || strlen(Relative) > Size - Length - 2)
        return 0;
    for (i = 0; i < Length; i++)
        Out[i] = Source[i] == '/' ? '\\' : Source[i];
    if (*Relative || Length == 2)
        Out[i++] = '\\';
    for (Start = p = Relative; ; p++)
    {
        if (*p == '\\' || *p == ':' || *p == '"')
            return 0;
        if (!*p || *p == '/')
        {
            if ((p > Start && (p[-1] == '.' || p[-1] == ' ')) || (p == Start && *p))
                return 0;
            if (!*p)
                break;
            Start = p + 1;
        }
        Out[i++] = *p == '/' ? '\\' : *p;
    }
    Out[i] = 0;
    return 1;
}

static inline int
LxMapValue(char *Out, size_t Size, const char *Value, const char *Maps, size_t Bytes, int IntoLinux)
{
    size_t Best = 0, Length, i;
    const char *End = Maps + Bytes, *Base = NULL, *Rest;
    int Root = 0;

    while (Maps < End)
    {
        const char *Target = Maps, *Source, *Key;

        while (Maps < End && *Maps)
            Maps++;
        if (Maps == End)
            return 0;
        Source = ++Maps;
        while (Maps < End && *Maps)
            Maps++;
        if (Maps == End)
            return 0;
        Maps++;
        Key = IntoLinux ? Source : Target;
        Length = strlen(Key);
        while (Length > 1 && (Key[Length - 1] == '/' || Key[Length - 1] == '\\'))
            Length--;
        if (!Length || Length < Best)
            continue;
        for (i = 0; i < Length && Value[i]; i++)
        {
            if (Value[i] == Key[i])
                continue;
            if (!IntoLinux)
                break;
            if ((Value[i] == '\\' || Value[i] == '/') && (Key[i] == '\\' || Key[i] == '/'))
                continue;
            if ((Key[i] | 32) < 'a' || (Key[i] | 32) > 'z' || (Value[i] | 32) != (Key[i] | 32))
                break;
        }
        if (i != Length || (Key[Length - 1] != '/' && Value[i] && Value[i] != '/' && (!IntoLinux || Value[i] != '\\')))
            continue;
        Root = !IntoLinux && Length == 1 && Key[0] == '/';
        Best = Length;
        Base = IntoLinux ? Target : Source;
    }
    if (!Base)
        return 0;
    Rest = Value + Best;
    if (!Root && *Rest)
        Rest++;
    if (!IntoLinux)
        return LxDrivePath(Out, Size, Base, Rest);
    Length = strlen(Base);
    if (Length >= Size || (*Rest && (Size - Length < 2 || strlen(Rest) > Size - Length - 2)))
        return 0;
    memcpy(Out, Base, Length);
    if (*Rest && Length && Base[Length - 1] != '/')
        Out[Length++] = '/';
    while (*Rest)
    {
        Out[Length++] = *Rest == '\\' ? '/' : *Rest;
        Rest++;
    }
    Out[Length] = 0;
    return 1;
}

static inline int
LxMapList(char *Out, size_t Size, char *Value, const char *Maps, size_t Bytes, int Flags, int IntoLinux)
{
    size_t Used = 0;
    char *Next;
    int Copied = 0;

    if (!Size)
        return 0;
    do
    {
        char *At = Out + Used;
        Next = (Flags & LX_ENV_LIST) ? strchr(Value, IntoLinux ? ';' : ':') : NULL;
        if (Next)
            *Next++ = 0;
        if (Copied)
        {
            if (Size - Used < 2)
                return 0;
            *At++ = IntoLinux ? ':' : ';';
        }
        if (Flags & LX_ENV_PATH)
        {
            if (!LxMapValue(At, Size - (At - Out), Value, Maps, Bytes, IntoLinux))
            {
                Value = Next;
                continue;
            }
        }
        else
        {
            if (strlen(Value) >= Size - (At - Out))
                return 0;
            memcpy(At, Value, strlen(Value) + 1);
        }
        Used = At - Out + strlen(At);
        Copied = 1;
        Value = Next;
    } while (Next);
    Out[Used] = 0;
    return Copied;
}
