/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Small HTML, CSS and JavaScript view used by the web browser
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef BOOL (CALLBACK *LNTWEB_FETCH_ROUTINE)(PVOID Context, PCSTR Url, PSTR *Data, SIZE_T *Length);
typedef VOID (CALLBACK *LNTWEB_FREE_ROUTINE)(PVOID Context, PSTR Data);
typedef VOID (CALLBACK *LNTWEB_NAVIGATE_ROUTINE)(PVOID Context, PCSTR Url, PCSTR Body, SIZE_T BodyLength,
                                                 PCSTR ContentType);
typedef BOOL (CALLBACK *LNTWEB_REQUEST_ROUTINE)(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body,
                                                SIZE_T BodyLength, ULONG *Status, PSTR *ResponseHeaders, PSTR *Data,
                                                SIZE_T *Length);
/* The first call brings the status and the headers, the later ones the data; FALSE ends the request */
typedef BOOL (CALLBACK *LNTWEB_RECEIVE_ROUTINE)(PVOID Receiver, ULONG Status, PCSTR Headers, PCSTR Data, SIZE_T Length);
/* The request must not send or keep cookies or other credentials */
#define LNTWEB_REQUEST_NO_COOKIES 0x1

/* Returns when the request has ended, with TRUE for a complete answer. A synchronous request is
   sent from the thread of the scripts, every other one from a thread of its own.
   A redirect is received like any other answer: the host must not follow it, because the view checks its target first */
typedef BOOL (CALLBACK *LNTWEB_STREAM_ROUTINE)(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body,
                                               SIZE_T BodyLength, ULONG Flags, LNTWEB_RECEIVE_ROUTINE Receive,
                                               PVOID Receiver);
typedef VOID (CALLBACK *LNTWEB_HOVER_ROUTINE)(PVOID Context, PCSTR Url);
typedef VOID (CALLBACK *LNTWEB_SAVE_ROUTINE)(PVOID Context, PCSTR Url, PCSTR Name);
typedef VOID (CALLBACK *LNTWEB_MENU_ROUTINE)(PVOID Context, PCSTR Link, PCSTR Image);

#define LNTWEB_CONSOLE_LOG 0
#define LNTWEB_CONSOLE_WARNING 1
#define LNTWEB_CONSOLE_ERROR 2

/* Called on the thread that runs the scripts */
typedef VOID (CALLBACK *LNTWEB_CONSOLE_ROUTINE)(PVOID Context, ULONG Level, PCSTR Text);

typedef struct _LNTWEB_HOST
{
    ULONG Size;
    PVOID Context;
    LNTWEB_FETCH_ROUTINE Fetch;
    LNTWEB_FREE_ROUTINE Free;
    LNTWEB_NAVIGATE_ROUTINE Navigate;
    LNTWEB_REQUEST_ROUTINE Request;
    PCSTR UserAgent;
    LNTWEB_HOVER_ROUTINE Hover;
    LNTWEB_SAVE_ROUTINE Save;
    LNTWEB_MENU_ROUTINE Menu;
    LNTWEB_CONSOLE_ROUTINE Console;
    LNTWEB_STREAM_ROUTINE Stream;
} LNTWEB_HOST, *PLNTWEB_HOST;

typedef HWND (WINAPI *PFN_LNTWEB_CREATE)(HWND Parent, INT Id, const LNTWEB_HOST *Host);
typedef BOOL (WINAPI *PFN_LNTWEB_LOAD)(HWND View, PCSTR Html, SIZE_T Length, PCSTR Url);

HWND WINAPI LntWebCreate(HWND Parent, INT Id, const LNTWEB_HOST *Host);
BOOL WINAPI LntWebLoad(HWND View, PCSTR Html, SIZE_T Length, PCSTR Url);

#ifdef __cplusplus
}
#endif
