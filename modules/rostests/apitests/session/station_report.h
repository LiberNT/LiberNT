/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Share interactive window station observations with the session API test
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

#define STATION_NONCE_LENGTH 32

typedef struct _STATION_REPORT
{
    DWORD Sequence;
    DWORD Stage;
    DWORD ProcessId;
    DWORD SiblingPid;
    BOOL Registered;
    BOOL ProcessStation;
    BOOL Created;
    BOOL Visible;
    BOOL DesktopCreated;
    BOOL SwitchEvent;
    BOOL Closed;
    BOOL SwitchEventAfterClose;
    BOOL Recreated;
    BOOL RecreatedVisible;
    BOOL SwitchEventAfterRecreate;
    BOOL Opened;
    BOOL OpenedVisible;
    DWORD ReopenError;
    BOOL ReopenVisible;
    BOOL OtherCreated;
    BOOL OtherVisible;
    BOOL SwitchEventAfterOther;
    DWORD Value[96];
} STATION_REPORT;

enum
{
    SV_DEREGISTERED,
    SV_VISIBLE_AFTER,
    SV_SWITCH_EVENT_AFTER,
    SV_REREGISTERED,
    SV_AGAIN_CREATED,
    SV_AGAIN_VISIBLE,
    SV_FOREIGN_DEREGISTER,
    SV_FOREIGN_DEREGISTER_ERROR,
    SV_FOREIGN_REGISTER,
    SV_FOREIGN_REGISTER_ERROR,
    SV_UNTRUSTED_REGISTER,
    SV_UNTRUSTED_REGISTER_ERROR,
    SV_UNTRUSTED_CREATE,
    SV_UNTRUSTED_CREATE_ERROR,
    SV_SWITCHED,
    SV_INPUT_OPENED,
    SV_INPUT_IS_DEFAULT,
    SV_FOREGROUND,
    SV_INPUT_OPENED_AFTER,
    SV_SWITCHED_AFTER,
    SV_FOREGROUND_AFTER,
    SV_FRESH_RAN,
    SV_FRESH_STATION,
    SV_FRESH_DESKTOP,
    SV_FIRST_CREATED,
    SV_FIRST_ERROR,
    SV_FIRST_SWITCH_EVENT,
    SV_FIRST_REOPEN_ERROR,
    SV_RETRY_CREATED,
    SV_RETRY_VISIBLE,
    SV_RETRY_SWITCH_EVENT,
    SV_RACE_CREATED,
    SV_RACE_ERROR,
    SV_RACE_VISIBLE,
    SV_SEAM_CREATED,
    SV_SEAM_VISIBLE,
    SV_SPAWNED,
    SV_SPAWN_ERROR,
    SV_TOKEN_SESSION,
    SV_PROCESS_SESSION,
    SV_OPEN_DURING,
    SV_OPEN_DURING_ERROR,
    SV_OPEN_AFTER_ERROR,
    SV_FIRST_VISIBLE,
    SV_DEREGISTER_ERROR,
    SV_DUP_CANDIDATES,
    SV_DUP_DURING,
    SV_DUP_DURING_ERROR,
    SV_DUP_AFTER,
    SV_INHERIT_PRESENT,
    SV_INHERIT_DURING,
    SV_INHERIT_AFTER,
    SV_INHERIT_SPAWNED,
    SV_INHERIT_HANDLE,
    SV_INHERIT_TOKEN,
    SV_CHILD_STATION,
    SV_CHILD_DESKTOP,
    SV_CHILD_WINDOW,
    SV_GUI_DURING,
    SV_GUI_DURING_EXIT,
    SV_GUI_AFTER,
    SV_CONSOLE_DURING,
    SV_CONSOLE_DURING_EXIT,
    SV_CONSOLE_AFTER,
    SV_GUARD_DURING,
    SV_GUARD_DURING_EXIT,
    SV_UNRELATED_CREATED,
    SV_UNRELATED_GUI,
    SV_UNRELATED_EXIT,
    SV_GUI_DURING_MS,
    SV_COMMIT_SETUP,
    SV_COMMIT_MOVED_SESSION,
    SV_COMMIT_MOVED_STATION,
    SV_COMMIT_MOVED_DESKTOP,
    SV_COMMIT_STAY_STATION,
    SV_COMMIT_STAY_DESKTOP,
    SV_COMMIT_RUN_MOVED_STATION,
    SV_COMMIT_RUN_MOVED_DESKTOP,
    SV_COMMIT_RUN_STAY_STATION,
    SV_COMMIT_RUN_STAY_DESKTOP,
    SV_COMMIT_RAW_MOVED,
    SV_COMMIT_RAW_STAY,
    SV_COMMIT_STAGED_FOUND,
    SV_COMMIT_STAGED_DUP,
    SV_COMMIT_STAGED_AFTER,
    SV_COMMIT_STAGED_THREAD,
    SV_COMMIT_FAILED_CREATE,
    SV_COMMIT_FAILED_CREATOR_COUNT,
    SV_COMMIT_FAILED_CREATOR_DUP,
    SV_COMMIT_FAILED_OTHER_COUNT,
    SV_COMMIT_FAILED_OTHER_DUP,
    SV_COMMIT_FAILED_GONE,
    SV_OPEN_AGAIN_ERROR,
    SV_PARSE_SETUP,
    SV_PARSE_OWNER_OPEN,
    SV_COUNT
};
C_ASSERT(SV_COUNT <= 96);

enum
{
    INHERIT_ABSENT,
    INHERIT_PRESENT,
    INHERIT_NO_CANDIDATE = 0x100,
    INHERIT_FLAG_FAILED,
    INHERIT_SPAWN_FAILED,
    INHERIT_WAIT_FAILED,
    INHERIT_EXIT_FAILED,
    INHERIT_NO_REPORT,
    INHERIT_WRONG_REPORT,
    CHILD_READY = 0x200,
    CHILD_NOT_READY
};

static BOOL
StationNonceValid(PCWSTR Nonce)
{
    UINT Index;

    for (Index = 0; Index < STATION_NONCE_LENGTH; ++Index)
    {
        WCHAR Digit = Nonce[Index];

        if ((Digit < L'0' || Digit > L'9') && (Digit < L'a' || Digit > L'f'))
            return FALSE;
    }
    return TRUE;
}

static BOOL
StationReportPath(WCHAR Path[MAX_PATH], PCWSTR Nonce, WCHAR Role)
{
    UINT DirectoryLength;

    if (!StationNonceValid(Nonce))
        return FALSE;
    DirectoryLength = GetSystemWindowsDirectoryW(Path, MAX_PATH);
    if (!DirectoryLength || DirectoryLength >= MAX_PATH)
        return FALSE;
    return _snwprintf(Path + DirectoryLength, MAX_PATH - DirectoryLength, L"\\Temp\\lnt_station_%.32ls_%lc.bin",
                      Nonce, Role) > 0;
}

static VOID
StationEventName(WCHAR Name[96], PCWSTR Nonce, PCWSTR Step)
{
    _snwprintf(Name, 96, L"Global\\LntStation-%.32ls-%ls", Nonce, Step);
    Name[95] = 0;
}
