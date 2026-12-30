/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Session information classes in Windows SDK 26100
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>
#include <wtsapi32.h>

#define SENTINEL 0xdeadbeef

typedef struct
{
    DWORD WideSize;
    DWORD AnsiSize;
    DWORD CurrentError;
    DWORD MissingError;
} QUERY_CASE;

static const QUERY_CASE Cases[] =
{
    {sizeof(WCHAR), 1},
    {sizeof(WCHAR), 1},
    {sizeof(WCHAR), 1},
    {sizeof(WCHAR), 1},
    {4, 4, SENTINEL, SENTINEL},
    {0, 0, ERROR_NO_TOKEN, ERROR_FILE_NOT_FOUND},
    {0, 0, ERROR_NO_TOKEN, ERROR_FILE_NOT_FOUND},
    {0, 0, ERROR_NO_TOKEN, ERROR_FILE_NOT_FOUND},
    {4, 4, ERROR_NO_TOKEN, ERROR_FILE_NOT_FOUND},
    {4, 4},
    {sizeof(WCHAR), 1},
    {sizeof(WCHAR), 1},
    {2, 2},
    {4, 4},
    {sizeof(WTS_CLIENT_ADDRESS), sizeof(WTS_CLIENT_ADDRESS)},
    {sizeof(WTS_CLIENT_DISPLAY), sizeof(WTS_CLIENT_DISPLAY)},
    {2, 2},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {sizeof(WTSCLIENTW), sizeof(WTSCLIENTA)},
    {sizeof(WTSINFOW), sizeof(WTSINFOA), ERROR_NO_TOKEN, ERROR_FILE_NOT_FOUND},
    {sizeof(WTSINFOEXW), sizeof(WTSINFOEXA), 0, RPC_S_INVALID_TAG},
    {sizeof(WTSCONFIGINFOW), sizeof(WTSCONFIGINFOA)},
    {0, 0, ERROR_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
    {0, 0, RPC_S_SERVER_UNAVAILABLE, RPC_S_SERVER_UNAVAILABLE},
    {1, 1, 0, ERROR_FILE_NOT_FOUND},
    {0, 0, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER},
    {0, 0, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER}
};

C_ASSERT(ARRAYSIZE(Cases) == WTSCapabilityCheck + 1);
C_ASSERT(sizeof(WTSINFOEXW) == 232);
C_ASSERT(sizeof(WTSINFOEXA) == 160);

static void *
Query(DWORD Session, DWORD Class, BOOL Wide, DWORD Id)
{
    const QUERY_CASE *Test = &Cases[Class];
    DWORD Expected = Wide ? Test->WideSize : Test->AnsiSize;
    DWORD Error = Session == WTS_CURRENT_SESSION ? Test->CurrentError : Test->MissingError;
    BOOL Success = !Error || Error == SENTINEL || Error == ERROR_NO_TOKEN;
    DWORD Size = SENTINEL, Last, i;
    char Marker;
    void *Buffer = &Marker;
    BOOL Result;

    SetLastError(SENTINEL);
    if (Wide)
        Result = WTSQuerySessionInformationW(NULL, Session, (WTS_INFO_CLASS)Class, (LPWSTR *)&Buffer, &Size);
    else
        Result = WTSQuerySessionInformationA(NULL, Session, (WTS_INFO_CLASS)Class, (LPSTR *)&Buffer, &Size);
    Last = GetLastError();
    ok(!!Result == Success, "%lu %lu%c: result %d, error %lu\n", Session, Class, Wide ? 'W' : 'A', Result, Last);
    ok(Last == Error, "%lu %lu%c: error %lu expected %lu\n", Session, Class, Wide ? 'W' : 'A', Last, Error);
    if (!Result)
    {
        ok(Buffer == &Marker, "%lu %lu: buffer modified\n", Session, Class);
        ok(Size == SENTINEL, "%lu %lu: size changed to %lu\n", Session, Class, Size);
        return NULL;
    }

    ok(Buffer && Buffer != &Marker, "%lu %lu: no output buffer\n", Session, Class);
    if (!Buffer || Buffer == &Marker)
        return NULL;
    if (Class >= WTSUserName && Class <= WTSDomainName)
    {
        DWORD Width = Wide ? sizeof(WCHAR) : 1;
        BOOL Valid = Size >= Width && Size % Width == 0 && Size <= (MAX_PATH + 1) * Width;
        if (Valid)
        {
            for (i = 0; i < Size / Width; ++i)
            {
                if (!(Wide ? ((WCHAR *)Buffer)[i] : ((char *)Buffer)[i]))
                    break;
            }
            Valid = i + 1 == Size / Width;
        }
        ok(Valid, "Class %lu: invalid string of %lu bytes\n", Class, Size);
        if (Valid)
            return Buffer;
    }
    else
    {
        ok(Size == Expected, "%lu %lu%c: size %lu expected %lu\n", Session, Class, Wide ? 'W' : 'A', Size, Expected);
        if (Size == Expected && Success)
        {
            if (Class == WTSSessionId)
                ok(*(DWORD *)Buffer == Id, "Session ID %lu expected %lu\n", *(DWORD *)Buffer, Id);
            else if (Class == WTSConnectState)
                ok(*(DWORD *)Buffer <= WTSInit, "Invalid state %lu\n", *(DWORD *)Buffer);
            else if (Class != WTSSessionInfo && Class != WTSSessionInfoEx)
            {
                DWORD Start = 0;
                if (Class == WTSConfigInfo)
                {
                    ok(*(DWORD *)Buffer == 1, "Config version %lu\n", *(DWORD *)Buffer);
                    Start = sizeof(DWORD);
                }
                for (i = Start; i < Size && !((BYTE *)Buffer)[i]; ++i)
                    ;
                ok(i == Size, "%lu %lu: nonzero byte at %lu\n", Session, Class, i);
            }
            return Buffer;
        }
    }
    WTSFreeMemory(Buffer);
    return NULL;
}

static void
CheckInfo(void **Wide, void **Ansi, DWORD Id)
{
    WTSINFOW *W = Wide[WTSSessionInfo];
    WTSINFOA *A = Ansi[WTSSessionInfo];
    WTSINFOEXW *ExW = Wide[WTSSessionInfoEx];
    WTSINFOEXA *ExA = Ansi[WTSSessionInfoEx];
    WTSINFOEX_LEVEL1_W *LevelW;
    WTSINFOEX_LEVEL1_A *LevelA;
    DWORD Class;

    for (Class = WTSUserName; Class <= WTSDomainName; ++Class)
    {
        char Text[4 * (MAX_PATH + 1)];
        if (Wide[Class] && Ansi[Class])
            ok(WideCharToMultiByte(CP_ACP, 0, Wide[Class], -1, Text, sizeof(Text), NULL, NULL) &&
               !strcmp(Text, Ansi[Class]), "Class %lu: different strings\n", Class);
    }
    if (!W || !A || !ExW || !ExA)
        return;
    ok(ExW->Level == 1 && ExA->Level == 1, "Levels %lu/%lu\n", ExW->Level, ExA->Level);
    LevelW = &ExW->Data.WTSInfoExLevel1;
    LevelA = &ExA->Data.WTSInfoExLevel1;
    ok(W->SessionId == Id && A->SessionId == Id, "Session IDs differ\n");
    ok(LevelW->SessionId == Id && LevelA->SessionId == Id, "Extended IDs differ\n");
    if (Wide[WTSConnectState] && Ansi[WTSConnectState])
    {
        DWORD State = *(DWORD *)Wide[WTSConnectState];
        ok(State == *(DWORD *)Ansi[WTSConnectState] && State == W->State && State == A->State, "State differs\n");
        ok(State == LevelW->SessionState && State == LevelA->SessionState, "Extended state differs\n");
    }
    ok(LevelW->SessionFlags == LevelA->SessionFlags && (DWORD)LevelW->SessionFlags == WTS_SESSIONSTATE_UNKNOWN,
       "Flags %ld/%ld\n", LevelW->SessionFlags, LevelA->SessionFlags);
    if (Wide[WTSWinStationName] && Ansi[WTSWinStationName])
    {
        ok(!wcsncmp(LevelW->WinStationName, Wide[WTSWinStationName], ARRAYSIZE(LevelW->WinStationName)), "Wide station differs\n");
        ok(!strncmp(LevelA->WinStationName, Ansi[WTSWinStationName], ARRAYSIZE(LevelA->WinStationName)), "ANSI station differs\n");
    }
    if (Wide[WTSUserName] && Ansi[WTSUserName])
    {
        ok(!wcsncmp(LevelW->UserName, Wide[WTSUserName], ARRAYSIZE(LevelW->UserName)), "Wide user differs\n");
        ok(!strncmp(LevelA->UserName, Ansi[WTSUserName], ARRAYSIZE(LevelA->UserName)), "ANSI user differs\n");
    }
    if (Wide[WTSDomainName] && Ansi[WTSDomainName])
    {
        ok(!wcsncmp(LevelW->DomainName, Wide[WTSDomainName], ARRAYSIZE(LevelW->DomainName)), "Wide domain differs\n");
        ok(!strncmp(LevelA->DomainName, Ansi[WTSDomainName], ARRAYSIZE(LevelA->DomainName)), "ANSI domain differs\n");
    }
    ok(LevelW->LogonTime.QuadPart == W->LogonTime.QuadPart && LevelA->LogonTime.QuadPart == W->LogonTime.QuadPart &&
       A->LogonTime.QuadPart == W->LogonTime.QuadPart, "Logon times differ\n");
    ok(LevelW->CurrentTime.QuadPart > 0 && LevelA->CurrentTime.QuadPart > 0, "No current time\n");
    ok(LevelW->ConnectTime.QuadPart == W->ConnectTime.QuadPart && LevelA->ConnectTime.QuadPart == A->ConnectTime.QuadPart,
       "Connection times differ\n");
    ok(LevelW->DisconnectTime.QuadPart == W->DisconnectTime.QuadPart && LevelA->DisconnectTime.QuadPart == A->DisconnectTime.QuadPart,
       "Disconnect times differ\n");
    ok(!memcmp(&LevelW->IncomingBytes, &W->IncomingBytes, 6 * sizeof(DWORD)), "Wide counters differ\n");
    ok(!memcmp(&LevelA->IncomingBytes, &A->IncomingBytes, 6 * sizeof(DWORD)), "ANSI counters differ\n");
}

START_TEST(QuerySession)
{
    void *Wide[ARRAYSIZE(Cases)], *Ansi[ARRAYSIZE(Cases)];
    DWORD Id, Index, Class;

    if (!ProcessIdToSessionId(GetCurrentProcessId(), &Id))
    {
        ok(0, "Session lookup failed %lu\n", GetLastError());
        return;
    }
    for (Index = 0; Index < 2; ++Index)
    {
        DWORD Session = Index ? 12345 : WTS_CURRENT_SESSION;
        for (Class = 0; Class < ARRAYSIZE(Cases); ++Class)
        {
            Wide[Class] = Query(Session, Class, TRUE, Index ? Session : Id);
            Ansi[Class] = Query(Session, Class, FALSE, Index ? Session : Id);
        }
        if (!Index)
            CheckInfo(Wide, Ansi, Id);
        for (Class = 0; Class < ARRAYSIZE(Cases); ++Class)
        {
            if (Wide[Class])
                WTSFreeMemory(Wide[Class]);
            if (Ansi[Class])
                WTSFreeMemory(Ansi[Class]);
        }
    }
}
