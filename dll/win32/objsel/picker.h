/*
 * PROJECT:     LiberNT Object Picker
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The "Select Users or Groups" window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#include <stdarg.h>
#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winnls.h>
#include <winreg.h>
#include <commctrl.h>
#include <richedit.h>
#include <objbase.h>
#include <oleauto.h>
#include <lm.h>
#include <strsafe.h>
#include <objsel.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>

#define PICK_USERS 1
#define PICK_GROUPS 2
#define PICK_WELL_KNOWN 4

typedef struct _PICKER_ACCOUNT {
    LIST_ENTRY Entry;
    ULONG Kind;                 /* one of PICK_* */
    PWSTR Name;
    PWSTR Folder;               /* empty for a built-in principal */
    PWSTR Description;          /* NULL when there is none */
    BYTE Sid[SECURITY_MAX_SID_SIZE]; /* the revision is 0 until the account is looked up */
} PICKER_ACCOUNT, *PPICKER_ACCOUNT;

typedef struct _PICKER_PLACE {
    PWSTR Server;               /* NULL for this computer */
    PWSTR Name;
    ULONG Filter;               /* DSOP_DOWNLEVEL_FILTER_* */
} PICKER_PLACE, *PPICKER_PLACE;

typedef struct _PICKER {
    PICKER_PLACE Place;
    BOOL Ready;
    ULONG Options;
    ULONG Kinds;                /* what there is to choose from */
    ULONG Chosen;
    ULONG AttributeCount;
    PWSTR *Attributes;
} PICKER, *PPICKER;

typedef struct _PICKER_QUESTION {
    PWSTR Name;                 /* NULL: every account */
    ULONG Kinds;
    DWORD Error;                /* ERROR_NO_SUCH_DOMAIN: the name belongs to another place */
    LIST_ENTRY Found;
} PICKER_QUESTION, *PPICKER_QUESTION;

typedef struct _PICKER_JOB PICKER_JOB, *PPICKER_JOB;

extern HINSTANCE PickerInstance;

/* find.c */
PPICKER_ACCOUNT AccountCopy(const PICKER_ACCOUNT *Account);
VOID AccountFree(PPICKER_ACCOUNT Account);
VOID AccountsFree(PLIST_ENTRY List);
PWSTR TextCopy(PCWSTR Text);
/* Message is posted once with the job as wParam, unless the job is closed before */
PPICKER_JOB JobStart(HWND Window, UINT Message, const PICKER_PLACE *Place, const PICKER_QUESTION *Questions, UINT Count);
/* only after its message came */
PPICKER_QUESTION JobAnswers(PPICKER_JOB Job);
VOID JobClose(PPICKER_JOB Job);

/* selection.c */
HRESULT SelectionCreate(const PICKER *Picker, PLIST_ENTRY Accounts, IDataObject **Data);

/* window.c */
HRESULT PickerShow(PPICKER Picker, HWND Owner, PLIST_ENTRY Accounts);

/* picker.c */
HRESULT PickerInitialize(PPICKER Picker, const DSOP_INIT_INFO *Info);
HRESULT PickerInvoke(PPICKER Picker, HWND Owner, IDataObject **Data);
VOID PickerClear(PPICKER Picker);
