/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WSL1 binfmt registration, request validation and queue transitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LX_REGISTRATION ":WSLInterop:M::MZ::/init:P"
#define LX_SLOTS 8
#define LX_PACKET_LIMIT 262144U
#define LX_SERVER_ENV "WSL_INTEROP=/run/WSL/%lu_interop"
#define LX_VECTOR_LIMIT 16384

enum { LxFormatRegister, LxFormatStatus, LxFormatEntry };

typedef struct _LX_FORMAT
{
    unsigned char Registered, Disabled, Stopped;
    char Magic[2];
} LX_FORMAT;

static inline int
LxServerPath(const char *Env, unsigned Length, const char *Server)
{
    int Found = 0;
    unsigned i;
    for (i = 0; i < Length; i += (unsigned)strlen(Env + i) + 1)
    {
        if (strncmp(Env + i, "WSL_INTEROP=", sizeof("WSL_INTEROP=") - 1) == 0)
        {
            if (Found || strcmp(Env + i, Server) != 0)
                return 0;
            Found = 1;
        }
    }
    return 1;
}

static inline int
LxHexNibble(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if ((c | 32) >= 'a' && (c | 32) <= 'f')
        return (c | 32) - 'a' + 10;
    return -1;
}

static inline int
LxRegister(LX_FORMAT *Format, const char *Text, size_t Length)
{
    static const char *const Fields[] = {"WSLInterop", "M", "", "MZ", "", "/init", "P"};
    size_t i, Start = 1, End;
    char Magic[2];

    if (Format->Registered || Length < 2 || Length > 192)
        return 0;
    if (Text[Length - 1] == '\n')
        Length--;
    for (i = 0; i < Length; i++)
        if (!Text[i] || Text[i] == '\n')
            return 0;
    for (i = 0; i < sizeof(Fields) / sizeof(*Fields); i++)
    {
        if (Start > Length)
            return 0;
        for (End = Start; End < Length && Text[End] != Text[0]; End++)
            continue;
        if (i == 3)
        {
            unsigned n;
            for (n = 0; n < sizeof(Magic); n++)
            {
                if (Start == End)
                    return 0;
                if (Text[Start] == '\\')
                {
                    int High, Low;
                    if (End - Start < 4 || Text[Start + 1] != 'x')
                        return 0;
                    High = LxHexNibble(Text[Start + 2]);
                    Low = LxHexNibble(Text[Start + 3]);
                    if (High < 0 || Low < 0)
                        return 0;
                    Magic[n] = (char)(High * 16 + Low);
                    Start += 4;
                }
                else
                    Magic[n] = Text[Start++];
                if (Magic[n] != Fields[i][n])
                    return 0;
            }
            if (Start != End)
                return 0;
        }
        else if (!(i == 2 && End == Start + 1 && Text[Start] == '0') &&
                 (End - Start != strlen(Fields[i]) || strncmp(Text + Start, Fields[i], End - Start)))
            return 0;
        Start = End + 1;
    }
    if (Start != Length + 1)
        return 0;
    Format->Magic[0] = Magic[0];
    Format->Magic[1] = Magic[1];
    Format->Registered = 1;
    Format->Disabled = 0;
    return 1;
}

static inline int
LxControl(LX_FORMAT *Format, int Global, const char *Text, size_t Length)
{
    if (!Global && !Format->Registered)
        return 0;
    if (Length && Text[Length - 1] == '\n')
        Length--;
    if (Length == 2 && Text[0] == '-' && Text[1] == '1')
        Format->Registered = 0;
    else if (Length == 1 && (Text[0] == '0' || Text[0] == '1'))
        *(Global ? &Format->Stopped : &Format->Disabled) = Text[0] == '0';
    else
        return 0;
    return 1;
}

static inline int
LxMatch(const LX_FORMAT *Format, const char *Bytes, size_t Count)
{
    return Format->Registered && !Format->Stopped && !Format->Disabled &&
           Count >= sizeof(Format->Magic) && Bytes[0] == Format->Magic[0] && Bytes[1] == Format->Magic[1];
}

static inline unsigned
LxArgPrefix(const char *Path, const char *First)
{
    const char *Slash;
    if (strcmp(Path, First) != 0)
        return 0;
    Slash = strrchr(First, '/');
    return Slash ? (unsigned)(Slash + 1 - First) : 0;
}

static inline int
LxStringsValid(const char *Data, unsigned Length, unsigned Count)
{
    unsigned i;
    if (!Length)
        return !Count;
    if (!Data || Count > Length || Data[Length - 1])
        return 0;
    for (i = 0; i < Length; i++)
        if (!Data[i] && !Count--)
            return 0;
    return !Count;
}

static inline int
LxPacked(const char *Data, unsigned Length, unsigned Count)
{
    return Length <= LX_PACKET_LIMIT && Count <= LX_VECTOR_LIMIT && LxStringsValid(Data, Length, Count);
}

static inline int
LxRange(unsigned Size, unsigned Offset, unsigned Length)
{
    return Offset <= Size && Length <= Size - Offset;
}

static inline int
LxField(unsigned Size, unsigned Offset, unsigned Length, unsigned Next)
{
    return LxRange(Size, Offset, Length) && Offset + Length == Next;
}

static inline int
LxAllowed(int Mount, int Pid, int User, int Root, int Filtered, int NoNewPrivileges)
{
    return Mount && Pid && User && Root && !Filtered && !NoNewPrivileges;
}

enum { LxFreeSlot, LxQueued, LxTaken, LxRunning, LxFinished, LxLost };

typedef struct _LX_QUEUE
{
    unsigned long long Sequence, Id[LX_SLOTS];
    unsigned State[LX_SLOTS];
    int Connected;
} LX_QUEUE;

static inline unsigned long long
LxReserve(LX_QUEUE *Queue)
{
    unsigned i;
    if (!Queue->Connected || Queue->Sequence >= (~0ULL / LX_SLOTS) - 1)
        return 0;
    for (i = 0; i < LX_SLOTS; i++)
    {
        if (Queue->State[i] == LxFreeSlot)
        {
            Queue->State[i] = LxQueued;
            Queue->Id[i] = ++Queue->Sequence * LX_SLOTS + i;
            return Queue->Id[i];
        }
    }
    return 0;
}

static inline int
LxAdvance(LX_QUEUE *Queue, unsigned long long Id, unsigned From, unsigned To)
{
    unsigned i = Id % LX_SLOTS;
    if (!Id || Queue->Id[i] != Id || Queue->State[i] != From || From == LxFreeSlot)
        return 0;
    if (To != LxFreeSlot && !(From < LxFinished && To == From + 1))
        return 0;
    Queue->State[i] = To;
    return 1;
}

static inline void
LxDisconnect(LX_QUEUE *Queue)
{
    unsigned i;
    Queue->Connected = 0;
    for (i = 0; i < LX_SLOTS; i++)
        if (Queue->State[i] >= LxQueued && Queue->State[i] <= LxRunning)
            Queue->State[i] = LxLost;
}
