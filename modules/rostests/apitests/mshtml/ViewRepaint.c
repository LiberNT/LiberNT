/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A changed page is painted again where it looks different, and looks as if all of it was painted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

#define WIDTH 400
#define HEIGHT 300

#define STEPS 22

static int Step = -1;
static char Said[256];

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    if (*Text >= '0' && *Text <= '9')
        Step = atoi(Text);
    else
        lstrcpynA(Said, Text, sizeof(Said));
}

static HBITMAP
Picture(HDC Dc, DWORD **Pixels)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), WIDTH, -HEIGHT, 1, 32, BI_RGB } };

    return CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)Pixels, NULL, 0);
}

/* Counts the pixels of the window that differ from the page as a whole */
static int
Wrong(HWND View, PRECT Where)
{
    HDC Window = GetDC(View), Memory = CreateCompatibleDC(Window);
    DWORD *Shown = NULL, *Whole = NULL;
    HBITMAP First = Picture(Window, &Shown), Second = Picture(Window, &Whole);
    HGDIOBJ Old = SelectObject(Memory, First);
    int Count = 0, X, Y;
    RECT Client;

    GetClientRect(View, &Client);
    SetRect(Where, WIDTH, HEIGHT, 0, 0);
    BitBlt(Memory, 0, 0, Client.right, Client.bottom, Window, 0, 0, SRCCOPY);
    SelectObject(Memory, Second);
    SendMessageW(View, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT);
    GdiFlush();
    for (Y = 0; Y < Client.bottom && Y < HEIGHT; Y++)
    {
        for (X = 0; X < Client.right && X < WIDTH; X++)
        {
            if (((Shown[Y * WIDTH + X] ^ Whole[Y * WIDTH + X]) & 0xFFFFFF) == 0)
                continue;
            Count++;
            Where->left = min(Where->left, X);
            Where->top = min(Where->top, Y);
            Where->right = max(Where->right, X + 1);
            Where->bottom = max(Where->bottom, Y + 1);
        }
    }
    SelectObject(Memory, Old);
    DeleteObject(First);
    DeleteObject(Second);
    DeleteDC(Memory);
    ReleaseDC(View, Window);
    return Count;
}

START_TEST(ViewRepaint)
{
    static const char Page[] =
        "<!DOCTYPE html><html><head><style>body { margin: 0; font: 16px Arial } div { height: 20px }"
        "#e { width: 60px; box-shadow: 4px 4px 6px black } #f { transform: rotate(10deg); width: 80px; background: yellow }"
        "#g { width: 40px; height: 30px; background: green; mask-image: linear-gradient(black, transparent) }"
        "#h { height: 40px; width: 90px; overflow: auto } #i { position: absolute; left: 200px; top: 150px; width: 50px; background: aqua }"
        "</style></head><body><div id=a>first</div><div id=b>second</div><div id=c>third</div><div id=d style='opacity: .5'>fourth</div>"
        "<div id=e>fifth</div><div id=f>sixth</div><div id=g></div><div id=h>1<br>2<br>3<br>4<br>5</div><div id=i>nine</div>"
        "<svg id=j width=20 height=20><rect width=10 height=10 fill=red /></svg><script>"
        "const $ = id => document.getElementById(id), steps = ["
        " () => $('b').textContent = 'other', () => $('c').style.color = 'red', () => $('c').style.background = 'silver',"
        " () => $('d').textContent = 'half', () => $('d').style.opacity = '.8', () => $('e').style.boxShadow = '0 0 9px blue',"
        " () => $('e').style.boxShadow = 'none', () => $('f').textContent = 'turned', () => $('f').style.transform = 'rotate(-10deg)',"
        " () => $('g').style.background = 'blue', () => $('g').style.maskImage = 'linear-gradient(transparent, black)',"
        " () => $('h').scrollTop = 30, () => $('h').firstChild.data = 'one', () => $('i').style.left = '230px',"
        " () => $('i').style.border = '3px dotted red', () => $('i').style.fontStyle = 'italic', () => $('i').style.textShadow = '5px 5px 2px red',"
        " () => $('j').innerHTML = '<circle cx=9 cy=9 r=8 fill=blue />', () => $('a').style.display = 'none',"
        " () => $('b').innerHTML = '<ul><li>dot</ul>', () => $('i').remove(), () => $('b').textContent = 'last'];"
        "let at = 0; addEventListener('keydown', () => { console.log(at + 1); steps[at++](); }); onload = () => console.log(0);"
        "</script></body></html>";
    LNTWEB_HOST Host = { sizeof(Host) };
    PFN_LNTWEB_CREATE Create;
    PFN_LNTWEB_LOAD Load;
    HMODULE Module = LoadLibraryW(L"lntweb.dll");
    ULONGLONG End;
    HWND Parent, View;
    RECT Again, Client, Where;
    int Parts = 0, Wholes = 0, Differs = 0, Asked = 0, Pixels;
    BOOL Done = FALSE;
    MSG Message;

    if (!Module)
    {
        skip("no lntweb.dll\n");
        return;
    }
    Create = (PFN_LNTWEB_CREATE)GetProcAddress(Module, "LntWebCreate");
    Load = (PFN_LNTWEB_LOAD)GetProcAddress(Module, "LntWebLoad");
    ok(Create != NULL && Load != NULL, "the view functions are missing\n");
    if (!Create || !Load)
        return;
    Host.Console = Console;
    SetCursorPos(0, 0);
    Parent = CreateWindowExW(WS_EX_TOPMOST, L"static", L"repaint", WS_POPUP | WS_VISIBLE, 100, 100, WIDTH, HEIGHT, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    MoveWindow(View, 0, 0, WIDTH, HEIGHT, TRUE);
    ShowWindow(View, SW_SHOW);
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/"), "the page did not load: %lu\n", GetLastError());
    End = GetTickCount64() + 30000;
    while (!Done && GetTickCount64() < End)
    {
        if (Step == 0 && Asked == 0)
        {
            Asked++;
            PostMessageW(View, WM_KEYDOWN, 'A', 1);
        }
        BOOL Posted = PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE | PM_QS_POSTMESSAGE | PM_QS_SENDMESSAGE | PM_QS_INPUT);

        if (Posted)
            DispatchMessageW(&Message);
        if (!GetUpdateRect(View, &Again, FALSE))
        {
            if (!Posted)
                MsgWaitForMultipleObjects(0, NULL, FALSE, 100, QS_ALLINPUT & ~QS_PAINT);
            continue;
        }
        GetClientRect(View, &Client);
        if (Step > 0)
        {
            if (EqualRect(&Again, &Client))
                Wholes++;
            else
                Parts++;
        }
        RedrawWindow(View, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
        Pixels = Wrong(View, &Where);
        if (Pixels && Differs++ < 5)
        {
            ok(FALSE, "after step %d %d pixels are wrong in %ld,%ld-%ld,%ld, painted was %ld,%ld-%ld,%ld\n", Step, Pixels, Where.left,
               Where.top, Where.right, Where.bottom, Again.left, Again.top, Again.right, Again.bottom);
        }
        /* The next change is asked for when this one is painted */
        if (Asked > 0 && Step == Asked)
        {
            Done = Step == STEPS;
            Asked++;
            PostMessageW(View, WM_KEYDOWN, 'A', 1);
        }
    }
    ok(Done, "the page did not finish, it is at step %d and said %s\n", Step, Said);
    ok(Differs == 0, "%d of %d paintings are wrong\n", Differs, Parts + Wholes);
    ok(Parts >= 12, "only %d of %d paintings are of a part of the window\n", Parts, Parts + Wholes);
    DestroyWindow(Parent);
}
