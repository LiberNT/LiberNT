/*
 * PROJECT:     LiberNT
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Kernel debugger boot selection
 */

#pragma once

typedef enum _KD_BOOT_DEBUGGER
{
    KdBootDefault,
    KdBootLibernt,
    KdBootWinDbgSerial,
    KdBootWinDbgNet,
    KdBootInvalid
} KD_BOOT_DEBUGGER;

static inline KD_BOOT_DEBUGGER
KdBootDebugger(PCSTR Options)
{
    KD_BOOT_DEBUGGER Debugger = KdBootDefault, Port = KdBootDefault;
    PCSTR End, Value;
    SIZE_T Length, i;

    while (Options && *Options)
    {
        while (*Options == ' ' || *Options == '\t' || *Options == '/')
            Options++;
        End = Options;
        while (*End && *End != ' ' && *End != '\t' && *End != '/')
            End++;
        Length = End - Options;
        if (Length == 7 && !_strnicmp(Options, "NODEBUG", 7))
            return KdBootDefault;
        if (Length >= 9 && !_strnicmp(Options, "DEBUGGER=", 9))
        {
            if (Debugger != KdBootDefault)
                Debugger = KdBootInvalid;
            else if (Length == 15 && !_strnicmp(Options + 9, "WINDBG", 6))
                Debugger = KdBootWinDbgSerial;
            else if (Length == 16 && !_strnicmp(Options + 9, "LIBERNT", 7))
                Debugger = KdBootLibernt;
            else
                Debugger = KdBootInvalid;
        }
        else if (Length >= 10 && !_strnicmp(Options, "DEBUGPORT=", 10))
        {
            Value = Options + 10;
            if (Port != KdBootDefault)
                Port = KdBootInvalid;
            else if (Length == 13 && !_strnicmp(Value, "NET", 3))
                Port = KdBootWinDbgNet;
            else if (Length > 13 && !_strnicmp(Value, "COM", 3) && Value[3] >= '1' && Value[3] <= '9')
            {
                Port = KdBootWinDbgSerial;
                for (i = 14; i < Length; i++)
                    if (Options[i] < '0' || Options[i] > '9')
                        Port = KdBootInvalid;
            }
            else
                Port = KdBootInvalid;
        }
        Options = End;
    }

    return Debugger == KdBootWinDbgSerial ? (Port == KdBootDefault ? KdBootInvalid : Port) : Debugger;
}
