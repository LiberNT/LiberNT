/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for pictures and recordings from the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "command.h"
#include <dwmapi.h>
#include <shellapi.h>

static bool Read(const wchar_t *line, Order *order)
{
    wchar_t whole[256];
    int count;

    swprintf(whole, ARRAYSIZE(whole), L"capture.exe %ls", line);
    wchar_t **words = CommandLineToArgvW(whole, &count);
    bool good = IsOrder(count, words) && ReadOrder(count, words, order);
    order->Title = NULL;
    LocalFree(words);
    return good;
}

static int Start(const wchar_t *line, HANDLE *running)
{
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    wchar_t path[MAX_PATH], whole[MAX_PATH * 3];
    DWORD code = 99;

    GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    swprintf(whole, ARRAYSIZE(whole), L"\"%ls\" %ls", path, line);
    if (!CreateProcessW(path, whole, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
        return 98;
    CloseHandle(process.hThread);
    if (running)
    {
        *running = process.hProcess;
        return 0;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return (int)code;
}

static void TestWords()
{
    static const wchar_t *const wrong[] =
    {
        L"/photo /region:1,2,3", L"/photo /region:1,2,3,4,5", L"/photo /region:1,2,0,4", L"/photo /region:1,2,3,-4",
        L"/photo /region:1,2,3,99999999999", L"/photo /region", L"/photo /screen:2", L"/photo /out:", L"/photo /delay:-1",
        L"/photo /delay:x", L"/record /time:0", L"/record /time:5s", L"/record /rate:61", L"/record /quality:101",
        L"/record /sound", L"/record /sound:yes", L"/record /timer:5", L"/record picture.png", L"/stop now", L"/? now"
    };
    static const wchar_t *const windows[] = { L"", L"/photo", L"/record", L"/flyout", L"film.mp4", L"/regions /screen" };
    Order order;

    for (size_t i = 0; i < ARRAYSIZE(wrong); i++)
        ok(!Read(wrong[i], &order), "%ls is accepted\n", wrong[i]);
    for (size_t i = 0; i < ARRAYSIZE(windows); i++)
        ok(!Read(windows[i], &order), "%ls does not open a window\n", windows[i]);
    ok(Read(L"/stop", &order) && order.Act == Act::Stop, "/stop is not read\n");
    ok(Read(L"/?", &order) && order.Act == Act::Help, "/? is not read\n");
    ok(Read(L"/PHOTO /Region:-10,20,300,200 /delay:3 /out:C:\\a.png", &order) && order.Act == Act::Photo, "A picture is not read\n");
    ok(order.What.From == Source::Region && order.What.Area.left == -10 && order.What.Area.top == 20 &&
       order.What.Area.right == 290 && order.What.Area.bottom == 220, "The region is %ld, %ld, %ld, %ld\n", order.What.Area.left,
       order.What.Area.top, order.What.Area.right, order.What.Area.bottom);
    ok(order.How.Delay == 3 && !wcscmp(order.Out, L"C:\\a.png"), "The delay is %lu, the file %ls\n", order.How.Delay, order.Out);
    ok(Read(L"/record /time:12 /rate:15 /quality:0 /sound:off /mic:on /pointer:off /clicks:ON /keys:off", &order) &&
       order.Act == Act::Record, "A recording is not read\n");
    ok(order.What.From == Source::Screen && order.Seconds == 12 && order.How.Rate == 15 && !order.How.Quality && !order.How.System &&
       order.How.Microphone && !order.How.Pointer && order.How.Clicks && !order.How.Keys && !order.How.Delay,
       "The options of a recording are wrong\n");
    ok(Read(L"/photo \"/window:My title\"", &order) && order.What.From == Source::Window, "A window is not read\n");
}

START_TEST(Command)
{
    const Pixel color = Rgb(200, 60, 30);
    wchar_t folder[MAX_PATH], picture[MAX_PATH], movie[MAX_PATH], line[MAX_PATH * 2];
    HANDLE running = NULL;
    DWORD code = 99;
    HWND window;
    HDC dc;
    RECT all;
    int result;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    TestWords();
    GetTempPathW(ARRAYSIZE(folder), folder);
    swprintf(picture, ARRAYSIZE(picture), L"%lscapture_command.png", folder);
    swprintf(movie, ARRAYSIZE(movie), L"%lscapture_command.mp4", folder);
    DeleteFileW(picture);
    DeleteFileW(movie);
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Static", L"Captured window", WS_POPUP | WS_VISIBLE, 40, 40, 400,
                             300, NULL, NULL, NULL, NULL);
    dc = GetDC(window);
    GetClientRect(window, &all);
    SetDCBrushColor(dc, RGB(200, 60, 30));
    FillRect(dc, &all, (HBRUSH)GetStockObject(DC_BRUSH));
    ReleaseDC(window, dc);
    DwmFlush();

    ok(Start(L"/?", NULL) == 0, "The help failed\n");
    ok(Start(L"/photo /what", NULL) == 2, "A wrong command does not return 2\n");
    ok(Start(L"/stop", NULL) == 1, "Something was stopped\n");
    ok(Start(L"/photo \"/window:There is no such window\"", NULL) == 1, "A missing window was captured\n");
    swprintf(line, ARRAYSIZE(line), L"/photo /region:60,60,120,90 \"/out:%ls\"", picture);
    result = Start(line, NULL);
    ok(result == 0, "The picture returned %d\n", result);
    {
        Film film;
        Decoder decoder;
        Bitmap seen;
        ok(film.Open(picture) && film.Width == 120 && film.Height == 90, "The picture is %d x %d\n", film.Width, film.Height);
        ok(decoder.Open(film) && decoder.Get(0, seen) && seen.Row(45)[60] == color, "The picture shows another color\n");
    }

    swprintf(line, ARRAYSIZE(line), L"/record /region:60,60,320,180 /rate:30 /sound:off /pointer:off \"/out:%ls\"", movie);
    ok(Start(line, &running) == 0, "The recording did not start\n");
    while (WaitForSingleObject(running, 0) == WAIT_TIMEOUT)
    {
        result = Start(L"/stop", NULL);
        if (!result)
            break;
    }
    ok(result == 0, "The recording was not stopped, %d\n", result);
    {
        Film film;
        ok(film.Open(movie), "The film is not finished when /stop returns\n");
        ok(film.Width == 320 && film.Height == 180 && film.Frames > 0, "The film is %d x %d, %d frames\n", film.Width, film.Height,
           film.Frames);
    }
    WaitForSingleObject(running, INFINITE);
    ok(GetExitCodeProcess(running, &code) && code == 0, "The stopped recording returned %lu\n", code);
    CloseHandle(running);

    swprintf(line, ARRAYSIZE(line), L"/record /region:60,60,320,180 /rate:30 /sound:off /time:1 \"/out:%ls\"", movie);
    result = Start(line, NULL);
    ok(result == 0, "The timed recording returned %d\n", result);
    {
        Film film;
        ok(film.Open(movie) && film.Frames > 0, "The timed recording has %d frames\n", film.Frames);
    }
    DestroyWindow(window);
    ok(DeleteFileW(picture) && DeleteFileW(movie), "A file is still open, error %lu\n", GetLastError());
    MFShutdown();
    CoUninitialize();
}
