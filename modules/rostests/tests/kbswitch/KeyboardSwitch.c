#include <windows.h>

static HANDLE Report;
static HWND Editor;
static WNDPROC EditProcedure;
static unsigned Count;
static unsigned LastCharacter;
static BOOL ExportReady = TRUE;

static void Record(HWND window, const char *event, unsigned character)
{
    CHAR line[110];
    WCHAR title[100];
    DWORD written;
    DWORD layout = PtrToUlong(GetKeyboardLayout(0));
    int length = wsprintfA(line, "%s hkl=%08lX char=%04X count=%u\r\n",
                          event, layout, character, Count);

    ExportReady = WriteFile(Report, line, length, &written, NULL) &&
                  written == (DWORD)length && ExportReady;

    wsprintfW(title, L"Keyboard layout check - HKL %08lX - last U+%04X", layout, LastCharacter);
    SetWindowTextW(window, title);
}

static LRESULT CALLBACK EditWindow(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_CHAR && (wparam == L'@' || wparam == L'"'))
    {
        ++Count;
        LastCharacter = (unsigned)wparam;
        Record(GetParent(window), "char", LastCharacter);
    }
    return CallWindowProcW(EditProcedure, window, message, wparam, lparam);
}

static LRESULT CALLBACK MainWindow(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
        case WM_CREATE:
            Editor = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE,
                                     12, 12, 560, 96, window, NULL, GetModuleHandleW(NULL), NULL);
            if (!Editor)
                return -1;
            EditProcedure = (WNDPROC)SetWindowLongPtrW(Editor, GWLP_WNDPROC, (LONG_PTR)EditWindow);
            if (!EditProcedure)
                return -1;
            return 0;

        case WM_SETFOCUS:
            SetFocus(Editor);
            Record(window, "focus", 0);
            return 0;

        case WM_INPUTLANGCHANGE:
            Record(window, "layout", 0);
            break;

        case WM_DESTROY:
            Record(window, "end", 0);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void WINAPI ProbeEntry(void)
{
    static const WCHAR className[] = L"LiberNTLayoutFixture";
    WNDCLASSW windowClass = {0};
    HWND window;
    MSG message;
    WCHAR path[MAX_PATH];
    DWORD length;
    int status;

    length = GetEnvironmentVariableW(L"B806_CAPTURE", path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path))
        ExitProcess(64);
    Report = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                         CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Report == INVALID_HANDLE_VALUE)
        ExitProcess(65);
    windowClass.lpfnWndProc = MainWindow;
    windowClass.hInstance = GetModuleHandleW(NULL);
    windowClass.hCursor = LoadCursorW(NULL, IDC_ARROW);
    windowClass.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    windowClass.lpszClassName = className;
    if (!RegisterClassW(&windowClass))
        ExitProcess(66);
    window = CreateWindowExW(0, className, L"Keyboard layout check",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                             80, 80, 600, 160, NULL, NULL, windowClass.hInstance, NULL);
    if (!window)
        ExitProcess(67);
    Record(window, "start", 0);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    while ((status = GetMessageW(&message, NULL, 0, 0)) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    CloseHandle(Report);
    ExitProcess(status == 0 && ExportReady ? 0 : 68);
}
