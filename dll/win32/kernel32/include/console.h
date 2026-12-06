/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS System Libraries
 * FILE:            dll/win32/kernel32/include/console.h
 * PURPOSE:         Console API Client Definitions
 * PROGRAMMERS:     Hermes Belusca-Maito (hermes.belusca@sfr.fr)
 */

#pragma once

/* CONSTANTS ******************************************************************/

#define CONSOLE_HANDLE_ALLOC            ((HANDLE)(LONG_PTR)-1)
#define CONSOLE_HANDLE_ALLOC_NO_WINDOW  ((HANDLE)(LONG_PTR)-2)

typedef struct _BASE_PSEUDO_CONSOLE
{
    HANDLE Signal;
    HANDLE Reference;
    HANDLE Process;
} BASE_PSEUDO_CONSOLE, *PBASE_PSEUDO_CONSOLE;

/* Private attribute 10 that conhost uses to start its client on a console it created (OpenConsole winbasep.h) */
#define PROC_THREAD_ATTRIBUTE_CONSOLE_REFERENCE (10 | PROC_THREAD_ATTRIBUTE_INPUT)


/* FUNCTION PROTOTYPES ********************************************************/

BOOLEAN
WINAPI
ConDllInitialize(IN ULONG Reason,
                 IN PWSTR SessionDir);

HANDLE
TranslateStdHandle(HANDLE hHandle);

/* EOF */
