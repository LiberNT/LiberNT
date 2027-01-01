/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     App state change notifications
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef _APISET_PSMAPPNOTIFY_H_
#define _APISET_PSMAPPNOTIFY_H_

#ifdef __cplusplus
extern "C" {
#endif

typedef VOID (*PAPPSTATE_CHANGE_ROUTINE)(_In_ BOOLEAN Quiesced, _In_ PVOID Context);
typedef struct _APPSTATE_REGISTRATION *PAPPSTATE_REGISTRATION;

ULONG NTAPI RegisterAppStateChangeNotification(_In_ PAPPSTATE_CHANGE_ROUTINE Routine, _In_opt_ PVOID Context, _Out_ PAPPSTATE_REGISTRATION *Registration);
VOID NTAPI UnregisterAppStateChangeNotification(_Inout_ PAPPSTATE_REGISTRATION Registration);

typedef VOID (*PAPPCONSTRAIN_CHANGE_ROUTINE)(_In_ BOOLEAN Constrained, _In_ PVOID Context);
typedef struct _APPCONSTRAIN_REGISTRATION *PAPPCONSTRAIN_REGISTRATION;

ULONG NTAPI RegisterAppConstrainedChangeNotification(_In_ PAPPCONSTRAIN_CHANGE_ROUTINE Routine, _In_opt_ PVOID Context, _Out_ PAPPCONSTRAIN_REGISTRATION *Registration);
VOID NTAPI UnregisterAppConstrainedChangeNotification(_Inout_ PAPPCONSTRAIN_REGISTRATION Registration);

#ifdef __cplusplus
}
#endif

#endif
