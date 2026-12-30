/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Pictures and recordings from the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "command.h"
#include "resource.h"
#include "ui.h"

#include <shlwapi.h>
#include <strsafe.h>

namespace Capture
{

static const wchar_t StopName[] = L"LiberNTCaptureStop", BusyName[] = L"LiberNTCaptureRecording";
static const int Done = 0, Failed = 1, Wrong = 2, NotMine = -1;

static const wchar_t *ValueOf(const wchar_t *word, const wchar_t *name)
{
    size_t length = wcslen(name);

    if (_wcsnicmp(word, name, length) || (word[length] && word[length] != L':'))
        return NULL;
    return word + length + (word[length] ? 1 : 0);
}

static bool Number(const wchar_t *text, DWORD low, DWORD high, DWORD *value)
{
    wchar_t *end;
    unsigned long number = wcstoul(text, &end, 10);

    if (text[0] < L'0' || text[0] > L'9' || *end || number < low || number > high)
        return false;
    *value = number;
    return true;
}

static bool Region(const wchar_t *text, RECT *area)
{
    const long limit = 100000;
    long at[4];

    for (int i = 0; i < 4; i++)
    {
        wchar_t *end;
        at[i] = wcstol(text, &end, 10);
        if (end == text || *end != (i < 3 ? L',' : 0) || at[i] < (i < 2 ? -limit : 1) || at[i] > limit)
            return false;
        text = end + 1;
    }
    SetRect(area, at[0], at[1], at[0] + at[2], at[1] + at[3]);
    return true;
}

bool IsOrder(int count, wchar_t **words)
{
    if (count < 2)
        return false;
    if (!lstrcmpiW(words[1], L"/stop") || !lstrcmpiW(words[1], L"/?"))
        return true;
    return count > 2 && (!lstrcmpiW(words[1], L"/photo") || !lstrcmpiW(words[1], L"/record"));
}

bool ReadOrder(int count, wchar_t **words, Order *order)
{
    static const wchar_t *const names[] = { L"/sound", L"/mic", L"/pointer", L"/clicks", L"/keys" };
    DWORD *switches[] = { &order->How.System, &order->How.Microphone, &order->How.Pointer, &order->How.Clicks, &order->How.Keys };
    const wchar_t *value;

    ZeroMemory(order, sizeof(*order));
    order->How = Options;
    order->How.Delay = 0;
    order->What.From = Source::Screen;
    order->What.Area = ScreenArea();
    order->Act = !lstrcmpiW(words[1], L"/photo") ? Act::Photo : !lstrcmpiW(words[1], L"/record") ? Act::Record :
                 !lstrcmpiW(words[1], L"/stop") ? Act::Stop : Act::Help;
    if (order->Act == Act::Stop || order->Act == Act::Help)
        return count == 2;
    for (int i = 2; i < count; i++)
    {
        const wchar_t *word = words[i];
        bool good = false;
        if ((value = ValueOf(word, L"/screen")) != NULL)
        {
            good = !*value;
            order->What.From = Source::Screen;
        }
        else if ((value = ValueOf(word, L"/region")) != NULL)
        {
            good = Region(value, &order->What.Area);
            order->What.From = Source::Region;
        }
        else if ((value = ValueOf(word, L"/window")) != NULL)
        {
            good = true;
            order->Title = value;
            order->What.From = Source::Window;
        }
        else if ((value = ValueOf(word, L"/out")) != NULL)
        {
            DWORD length = GetFullPathNameW(value, ARRAYSIZE(order->Out), order->Out, NULL);
            good = length && length < ARRAYSIZE(order->Out);
        }
        else if ((value = ValueOf(word, L"/delay")) != NULL)
            good = Number(value, 0, 3600, &order->How.Delay);
        else if ((value = ValueOf(word, L"/time")) != NULL)
            good = Number(value, 1, 86400, &order->Seconds);
        else if ((value = ValueOf(word, L"/rate")) != NULL)
            good = Number(value, 5, 60, &order->How.Rate);
        else if ((value = ValueOf(word, L"/quality")) != NULL)
            good = Number(value, 0, 100, &order->How.Quality);
        for (size_t k = 0; k < ARRAYSIZE(names); k++)
        {
            if ((value = ValueOf(word, names[k])) == NULL)
                continue;
            good = !lstrcmpiW(value, L"on") || !lstrcmpiW(value, L"off");
            *switches[k] = !lstrcmpiW(value, L"on");
        }
        if (!good)
            return false;
    }
    return true;
}

static void Say(const wchar_t *text)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE), console = INVALID_HANDLE_VALUE;
    UINT page;
    char line[3 * MAX_PATH + 1024];
    DWORD done;
    int length;

    if ((!out || out == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
        out = console = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (!out || out == INVALID_HANDLE_VALUE)
        return;
    page = GetConsoleOutputCP();
    length = WideCharToMultiByte(page ? page : CP_OEMCP, 0, text, -1, line, sizeof(line), NULL, NULL);
    if (length > 1)
        WriteFile(out, line, (DWORD)length - 1, &done, NULL);
    WriteFile(out, "\r\n", 2, &done, NULL);
    if (console != INVALID_HANDLE_VALUE)
        CloseHandle(console);
}

static bool FindTarget(Order *order)
{
    if (order->What.From != Source::Window)
        return true;
    if (!order->Title[0])
        order->What.Window = GetForegroundWindow();
    else
    {
        for (const TopWindow &window : ListWindows())
        {
            if (!order->What.Window && StrStrIW(window.Title, order->Title))
                order->What.Window = window.Handle;
        }
    }
    return order->What.Window != NULL;
}

static int StopOther()
{
    HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, StopName), busy;

    if (!stop)
        return NotMine;
    busy = OpenMutexW(SYNCHRONIZE, FALSE, BusyName);
    SetEvent(stop);
    CloseHandle(stop);
    if (busy)
    {
        WaitForSingleObject(busy, INFINITE);
        CloseHandle(busy);
    }
    return Done;
}

static bool Record(Order *order)
{
    HANDLE busy = CreateMutexW(NULL, TRUE, BusyName), stop = NULL;
    Capture::Recorder recorder;
    bool good = busy && GetLastError() != ERROR_ALREADY_EXISTS;

    if (good)
    {
        stop = CreateEventW(NULL, TRUE, FALSE, StopName);
        good = stop && recorder.Start(order->What, order->How, NULL, 0, order->Out);
        if (good)
        {
            recorder.WaitFor(stop, order->Seconds ? order->Seconds * 1000 : INFINITE);
            recorder.Stop();
            recorder.Wait();
            good = SUCCEEDED(recorder.Result());
            StringCchCopyW(order->Out, ARRAYSIZE(order->Out), recorder.Path());
        }
        CloseHandle(stop);
        ReleaseMutex(busy);
    }
    CloseHandle(busy);
    return good;
}

int CarryOut(int count, wchar_t **words)
{
    Order order;
    Bitmap picture;
    bool good;

    if (!IsOrder(count, words))
        return NotMine;
    good = ReadOrder(count, words, &order);
    if (!good || order.Act == Act::Help)
    {
        Say(Str(IDS_HELP));
        return good ? Done : Wrong;
    }
    if (order.Act == Act::Stop)
        return StopOther();
    Sleep(order.How.Delay * 1000);
    good = FindTarget(&order);
    if (good && order.Act == Act::Record)
        good = Record(&order);
    else if (good)
        good = Shoot(order.What, picture) && (order.Out[0] || order.How.NewPath(Str(IDS_PICTURE), L"png", order.Out)) &&
               SavePicture(order.Out, picture);
    Say(good ? order.Out : Str(IDS_NO_START));
    return good ? Done : Failed;
}

}
