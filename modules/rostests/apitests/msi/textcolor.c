#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <ole2.h>
#include <shellapi.h>
#include <strsafe.h>
#include <string.h>
#include <wchar.h>

#define TITLE L"msi_apitest opaque textcolor"
#define DEFAULT_TEXT L"MMMMMMMMMM default"
#define NULL_TEXT L"MMMMMMMMMM null"

static const WCHAR *queries[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`,`Value`) VALUES ('ProductName','msi_apitest opaque textcolor')",
    L"INSERT INTO `Property` (`Property`,`Value`) VALUES ('ProductCode','{8C102A4E-033B-44A6-BDC6-361D31EC1E43}')",
    L"INSERT INTO `Property` (`Property`,`Value`) VALUES ('ProductVersion','1.0.0')",
    L"INSERT INTO `Property` (`Property`,`Value`) VALUES ('ProductLanguage','1033')",
    L"INSERT INTO `Property` (`Property`,`Value`) VALUES ('Manufacturer','LiberNT')",
    L"INSERT INTO `Property` (`Property`,`Value`) VALUES ('DefaultUIFont','Default')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`,`DefaultDir`) VALUES ('TARGETDIR','SourceDir')",
    L"CREATE TABLE `Dialog` (`Dialog` CHAR(72) NOT NULL, `HCentering` SHORT NOT NULL, `VCentering` SHORT NOT NULL, `Width` SHORT NOT NULL, `Height` SHORT NOT NULL, `Attributes` LONG, `Title` CHAR(128), `Control_First` CHAR(50) NOT NULL, `Control_Default` CHAR(50), `Control_Cancel` CHAR(50) PRIMARY KEY `Dialog`)",
    L"INSERT INTO `Dialog` (`Dialog`,`HCentering`,`VCentering`,`Width`,`Height`,`Attributes`,`Title`,`Control_First`,`Control_Default`,`Control_Cancel`) VALUES ('Probe',50,50,360,100,3,'msi_apitest opaque textcolor','ZCancel','ZCancel','ZCancel')",
    L"CREATE TABLE `Control` (`Dialog_` CHAR(72) NOT NULL, `Control` CHAR(50) NOT NULL, `Type` CHAR(20) NOT NULL, `X` SHORT NOT NULL, `Y` SHORT NOT NULL, `Width` SHORT NOT NULL, `Height` SHORT NOT NULL, `Attributes` LONG, `Property` CHAR(50), `Text` CHAR(0), `Control_Next` CHAR(50), `Help` CHAR(255) PRIMARY KEY `Dialog_`,`Control`)",
    L"CREATE TABLE `ControlEvent` (`Dialog_` CHAR(72) NOT NULL, `Control_` CHAR(50) NOT NULL, `Event` CHAR(50) NOT NULL, `Argument` CHAR(255) NOT NULL, `Condition` CHAR(255), `Ordering` SHORT PRIMARY KEY `Dialog_`,`Control_`,`Event`,`Argument`,`Condition`)",
    L"INSERT INTO `ControlEvent` (`Dialog_`,`Control_`,`Event`,`Argument`,`Condition`,`Ordering`) VALUES ('Probe','ZCancel','EndDialog','Exit','1',1)",
    L"CREATE TABLE `TextStyle` (`TextStyle` CHAR(72) NOT NULL, `FaceName` CHAR(32) NOT NULL, `Size` SHORT NOT NULL, `Color` LONG, `StyleBits` SHORT PRIMARY KEY `TextStyle`)",
    L"INSERT INTO `TextStyle` (`TextStyle`,`FaceName`,`Size`,`StyleBits`) VALUES ('Default','Segoe UI',12,1)",
    L"INSERT INTO `TextStyle` (`TextStyle`,`FaceName`,`Size`,`StyleBits`) VALUES ('NullStyle','Segoe UI',12,1)",
    L"INSERT INTO `Control` (`Dialog_`,`Control`,`Type`,`X`,`Y`,`Width`,`Height`,`Attributes`,`Text`) VALUES ('Probe','DefaultText','Text',12,8,260,20,3,'MMMMMMMMMM default')",
    L"INSERT INTO `Control` (`Dialog_`,`Control`,`Type`,`X`,`Y`,`Width`,`Height`,`Attributes`,`Text`) VALUES ('Probe','NullText','Text',12,32,260,20,3,'{&NullStyle}MMMMMMMMMM null')",
    L"INSERT INTO `Control` (`Dialog_`,`Control`,`Type`,`X`,`Y`,`Width`,`Height`,`Attributes`,`Text`,`Control_Next`) VALUES ('Probe','ZCancel','PushButton',280,72,70,18,3,'Cancel','ZCancel')"
};

typedef struct
{
    HWND dialog, default_text, null_text, cancel;
    HANDLE process;
    DWORD process_id, control_count;
    BOOL seen, ready, usable, cancelled;
    DWORD default_pixels, null_pixels;
    COLORREF foreground, default_background, null_background;
} WATCH;

static BOOL create_package(const WCHAR *path)
{
    MSIHANDLE db = 0, summary = 0, view = 0;
    UINT r;
    unsigned int i;

    r = MsiOpenDatabaseW(path, (LPCWSTR)MSIDBOPEN_CREATE, &db);
    if (r != ERROR_SUCCESS) goto done;
    r = MsiGetSummaryInformationW(db, NULL, 4, &summary);
    if (r != ERROR_SUCCESS) goto done;
    r = MsiSummaryInfoSetPropertyW(summary, 7, VT_LPSTR, 0, NULL, L";1033");
    if (r == ERROR_SUCCESS) r = MsiSummaryInfoSetPropertyW(summary, 9, VT_LPSTR, 0, NULL, L"{89D43E9D-E179-46CB-BE43-7DA2A6F07DB8}");
    if (r == ERROR_SUCCESS) r = MsiSummaryInfoSetPropertyW(summary, 14, VT_I4, 200, NULL, NULL);
    if (r == ERROR_SUCCESS) r = MsiSummaryInfoPersist(summary);
    for (i = 0; i < ARRAYSIZE(queries) && r == ERROR_SUCCESS; i++)
    {
        r = MsiDatabaseOpenViewW(db, queries[i], &view);
        if (r == ERROR_SUCCESS) r = MsiViewExecute(view, 0);
        if (view) MsiCloseHandle(view);
        view = 0;
    }
    if (r == ERROR_SUCCESS) r = MsiDatabaseCommit(db);
done:
    if (view) MsiCloseHandle(view);
    if (summary) MsiCloseHandle(summary);
    if (db) MsiCloseHandle(db);
    if (r != ERROR_SUCCESS) trace("package creation failed %u\n", r);
    return r == ERROR_SUCCESS;
}

static BOOL CALLBACK find_controls(HWND hwnd, LPARAM param)
{
    WATCH *watch = (WATCH *)param;
    WCHAR name[64], text[64];
    DWORD pid = 0;
    DWORD_PTR result;

    if (++watch->control_count > 32) return FALSE;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != watch->process_id) return TRUE;
    if (!GetClassNameW(hwnd, name, ARRAYSIZE(name))) return TRUE;
    if (lstrcmpiW(name, L"Static") && lstrcmpiW(name, L"Button")) return TRUE;
    memset(text, 0, sizeof(text));
    if (!SendMessageTimeoutW(hwnd, WM_GETTEXT, ARRAYSIZE(text), (LPARAM)text,
                             SMTO_BLOCK | SMTO_ABORTIFHUNG, 250, &result)) return TRUE;
    text[ARRAYSIZE(text) - 1] = 0;
    if (!lstrcmpiW(name, L"Button"))
    {
        if (!lstrcmpW(text, L"Cancel")) watch->cancel = hwnd;
        return TRUE;
    }
    if (!lstrcmpW(text, DEFAULT_TEXT)) watch->default_text = hwnd;
    if (!lstrcmpW(text, NULL_TEXT)) watch->null_text = hwnd;
    return TRUE;
}

static BOOL screen_region(HWND control, HWND dialog, COLORREF target, DWORD *target_count, COLORREF *background)
{
    RECT rect;
    POINT point;
    BITMAPINFO info = {0};
    HDC screen = NULL, memory = NULL;
    HBITMAP first = NULL, second = NULL;
    HGDIOBJ old = NULL, selected;
    DWORD *first_bits = NULL, *second_bits = NULL, color, background_pixel, target_pixel;
    SIZE_T count, pos;
    DWORD background_count = 0;
    int x, y, width, height;
    BOOL stable = FALSE;

    if (!IsWindowVisible(control) || !GetWindowRect(control, &rect)) return FALSE;
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;
    if (rect.left < GetSystemMetrics(SM_XVIRTUALSCREEN) || rect.top < GetSystemMetrics(SM_YVIRTUALSCREEN) ||
        rect.right > GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) ||
        rect.bottom > GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN) ||
        width < 2 || height < 2 || width > 2048 || height > 512) return FALSE;
    for (y = 1; y <= 5; y++) for (x = 1; x <= 5; x++)
    {
        point.x = rect.left + width * x / 6;
        point.y = rect.top + height * y / 6;
        if (GetAncestor(WindowFromPoint(point), GA_ROOT) != dialog) return FALSE;
    }
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    count = (SIZE_T)width * height;
    screen = GetDC(NULL);
    if (!screen) goto done;
    memory = CreateCompatibleDC(screen);
    if (!memory) goto done;
    first = CreateDIBSection(screen, &info, DIB_RGB_COLORS, (void **)&first_bits, NULL, 0);
    second = CreateDIBSection(screen, &info, DIB_RGB_COLORS, (void **)&second_bits, NULL, 0);
    if (!first || !second || !first_bits || !second_bits) goto done;
    old = SelectObject(memory, first);
    if (!old || old == HGDI_ERROR) { old = NULL; goto done; }
    if (!BitBlt(memory, 0, 0, width, height, screen, rect.left, rect.top, SRCCOPY) || !GdiFlush()) goto done;
    Sleep(500);
    selected = SelectObject(memory, second);
    if (!selected || selected == HGDI_ERROR) goto done;
    if (!BitBlt(memory, 0, 0, width, height, screen, rect.left, rect.top, SRCCOPY) || !GdiFlush()) goto done;
    background_pixel = first_bits[(SIZE_T)(height - 2) * width + width - 2] & 0xffffff;
    *background = RGB((background_pixel >> 16) & 0xff, (background_pixel >> 8) & 0xff, background_pixel & 0xff);
    target_pixel = ((target & 0xff) << 16) | (target & 0xff00) | ((target >> 16) & 0xff);
    *target_count = 0;
    stable = TRUE;
    for (pos = 0; pos < count; pos++)
    {
        color = first_bits[pos] & 0xffffff;
        if (color == target_pixel) ++*target_count;
        if (color == background_pixel) ++background_count;
        if (color != (second_bits[pos] & 0xffffff)) stable = FALSE;
    }
done:
    if (old) SelectObject(memory, old);
    if (second) DeleteObject(second);
    if (first) DeleteObject(first);
    if (memory) DeleteDC(memory);
    if (screen) ReleaseDC(NULL, screen);
    if (GetForegroundWindow() != dialog) stable = FALSE;
    for (y = 1; y <= 5; y++) for (x = 1; x <= 5; x++)
    {
        point.x = rect.left + width * x / 6;
        point.y = rect.top + height * y / 6;
        if (GetAncestor(WindowFromPoint(point), GA_ROOT) != dialog) stable = FALSE;
    }
    return stable && background_count > count / 2;
}

static void observe(WATCH *watch)
{
    DWORD start = GetTickCount(), pid = 0;
    HWND dialog;

    while ((DWORD)(GetTickCount() - start) < 30000 && WaitForSingleObject(watch->process, 0) == WAIT_TIMEOUT)
    {
        dialog = FindWindowW(NULL, TITLE);
        if (dialog && IsWindowVisible(dialog))
        {
            GetWindowThreadProcessId(dialog, &pid);
            if (pid == watch->process_id)
            {
                watch->seen = TRUE;
                watch->dialog = dialog;
                watch->control_count = 0;
                EnumChildWindows(dialog, find_controls, (LPARAM)watch);
                if (watch->default_text && watch->null_text && watch->cancel) break;
            }
        }
        Sleep(100);
    }
    watch->ready = watch->default_text && watch->null_text && watch->cancel;
    if (watch->ready)
    {
        Sleep(1000);
        watch->foreground = GetSysColor(COLOR_WINDOWTEXT);
        watch->usable = GetForegroundWindow() == watch->dialog &&
            screen_region(watch->default_text, watch->dialog, watch->foreground, &watch->default_pixels, &watch->default_background) &&
            screen_region(watch->null_text, watch->dialog, watch->foreground, &watch->null_pixels, &watch->null_background) &&
            watch->foreground == GetSysColor(COLOR_WINDOWTEXT);
    }
    if (watch->dialog)
    {
        pid = 0;
        if (watch->cancel) GetWindowThreadProcessId(watch->cancel, &pid);
        watch->cancelled = pid == watch->process_id && PostMessageW(watch->cancel, BM_CLICK, 0, 0);
        if (!watch->cancelled)
        {
            pid = 0;
            GetWindowThreadProcessId(watch->dialog, &pid);
            if (pid == watch->process_id) PostMessageW(watch->dialog, WM_CLOSE, 0, 0);
        }
    }
}

static void run_child(void)
{
    WCHAR path[MAX_PATH];
    WCHAR **argv;
    int argc;
    MSIHANDLE package;
    UINT r;

    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc != 4 || lstrcmpW(argv[2], L"child") || FAILED(StringCchCopyW(path, ARRAYSIZE(path), argv[3])))
    {
        if (argv) LocalFree(argv);
        ExitProcess(ERROR_INVALID_PARAMETER);
        return;
    }
    LocalFree(argv);
    MsiSetInternalUI(INSTALLUILEVEL_FULL, NULL);
    r = MsiOpenPackageW(path, &package);
    if (r == ERROR_SUCCESS)
    {
        r = MsiDoActionW(package, L"Probe");
        MsiCloseHandle(package);
    }
    ExitProcess(r);
}

START_TEST(textcolor)
{
    WCHAR temp[MAX_PATH], directory[MAX_PATH] = {0}, package[MAX_PATH] = {0}, executable[MAX_PATH], command[MAX_PATH * 2 + 40];
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION process = {0};
    WATCH watch = {0};
    DWORD wait, result = 0, length, pid = 0;
    BOOL directory_created = FALSE, temp_file_created = FALSE;
    char **args;

    if (winetest_get_mainargs(&args) >= 3 && !strcmp(args[2], "child")) run_child();
    length = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!length || length >= ARRAYSIZE(temp) || !GetTempFileNameW(temp, L"mct", 0, directory))
    {
        skip("Cannot create temporary file\n");
        goto done;
    }
    temp_file_created = TRUE;
    if (!DeleteFileW(directory))
    {
        ok(FALSE, "Cannot remove temporary file: %lu\n", GetLastError());
        goto done;
    }
    temp_file_created = FALSE;
    if (!CreateDirectoryW(directory, NULL))
    {
        ok(FALSE, "Cannot create fixture directory: %lu\n", GetLastError());
        goto done;
    }
    directory_created = TRUE;
    if (FAILED(StringCchPrintfW(package, ARRAYSIZE(package), L"%ls\\fixture.msi", directory)))
    {
        package[0] = 0;
        ok(FALSE, "Cannot form fixture path\n");
        goto done;
    }
    if (!create_package(package))
    {
        ok(FALSE, "Cannot create MSI fixture\n");
        goto done;
    }
    length = GetModuleFileNameW(NULL, executable, ARRAYSIZE(executable));
    if (!length || length >= ARRAYSIZE(executable) ||
        FAILED(StringCchPrintfW(command, ARRAYSIZE(command), L"\"%ls\" textcolor child \"%ls\"", executable, package)))
    {
        ok(FALSE, "Cannot form child command\n");
        goto done;
    }
    startup.cb = sizeof(startup);
    if (!CreateProcessW(executable, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
    {
        ok(FALSE, "CreateProcessW failed %lu\n", GetLastError());
        goto done;
    }
    watch.process = process.hProcess;
    watch.process_id = process.dwProcessId;
    observe(&watch);
    wait = WaitForSingleObject(process.hProcess, 10000);
    if (wait == WAIT_TIMEOUT && watch.dialog)
    {
        GetWindowThreadProcessId(watch.dialog, &pid);
        if (pid == process.dwProcessId) PostMessageW(watch.dialog, WM_CLOSE, 0, 0);
        wait = WaitForSingleObject(process.hProcess, 5000);
    }
    if (wait != WAIT_OBJECT_0)
    {
        ok(FALSE, "MSI fixture did not terminate, wait %lu\n", wait);
        ok(TerminateProcess(process.hProcess, ERROR_TIMEOUT), "TerminateProcess failed %lu\n", GetLastError());
        wait = WaitForSingleObject(process.hProcess, 5000);
        ok(wait == WAIT_OBJECT_0, "Terminated process wait returned %lu\n", wait);
    }
    else
    {
        ok(GetExitCodeProcess(process.hProcess, &result), "GetExitCodeProcess failed %lu\n", GetLastError());
    }
    ok(watch.seen, "Fixture dialog did not appear\n");
    if (watch.seen) ok(watch.ready, "Expected text and cancel controls did not appear\n");
    ok(watch.cancelled && result == ERROR_INSTALL_USEREXIT, "Cancel %d, action result %lu\n", watch.cancelled, result);
    if (watch.ready)
    {
        if (!watch.usable)
            skip("Cannot observe a stable, unobscured desktop\n");
        else if (watch.foreground == watch.default_background || watch.default_pixels < 16)
            skip("Cannot distinguish the default text foreground\n");
        else
        {
            trace("foreground %#lx, default background %#lx, null background %#lx, default pixels %lu, null pixels %lu\n",
                  watch.foreground, watch.default_background, watch.null_background, watch.default_pixels, watch.null_pixels);
            ok(watch.null_background == watch.default_background, "Opaque backgrounds differ: %#lx and %#lx\n", watch.default_background, watch.null_background);
            ok(watch.null_pixels >= 16, "NULL-color opaque text had only %lu default foreground pixels\n", watch.null_pixels);
        }
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
done:
    if (*package) DeleteFileW(package);
    if (directory_created) RemoveDirectoryW(directory);
    if (temp_file_created) DeleteFileW(directory);
}
