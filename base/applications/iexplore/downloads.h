/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Downloads and the panel that lists them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WM_WB_DOWNLOAD (WM_APP + 2)
#define WM_WB_DOWNLOADED (WM_APP + 3)

typedef enum _DOWNLOAD_STATE
{
    DownloadRunning,
    DownloadDone,
    DownloadFailed,
    DownloadCancelled
} DOWNLOAD_STATE;

/* The thread that receives the file only uses Request, Received, TempFile and Error until it posts WM_WB_DOWNLOADED */
typedef struct _DOWNLOAD
{
    struct _DOWNLOAD *Next;
    LONG Sequence;
    HINTERNET Request;
    HANDLE Thread;
    volatile LONG64 Received;
    ULONG64 Total;
    DWORD Error;
    BOOL Arrived;
    BOOL Ask;
    BOOL Reserved;
    DOWNLOAD_STATE State;
    HICON Icon;
    WCHAR Name[MAX_PATH];
    WCHAR Target[MAX_PATH];
    WCHAR TempFile[MAX_PATH];
} DOWNLOAD;

BOOL DownloadsStartup(HINSTANCE Module, HWND Main, HWND Button, HFONT Font, int Dpi);
void DownloadsShutdown(void);
void DownloadReceive(DOWNLOAD *Download);
void DownloadStarted(DOWNLOAD *Download);
void DownloadArrived(DOWNLOAD *Download);
BOOL DownloadsRunning(void);
BOOL DownloadsProgress(int *Percent);
void DownloadsToggle(BOOL Keyboard);
void DownloadsPlace(void);
BOOL DownloadsFilter(const MSG *Message);
