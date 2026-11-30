/*
 * PROJECT:     LiberNT SMB Share
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Browse and transfer files over SMB from the command line
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include "smb-session.h"

#define INPUT_SIZE 1024
#define BLOCK_SIZE 65536

static void usage(void)
{
    puts("SMB Share Client");
    puts("  smb-share list SERVER SHARE USER [FOLDER]");
    puts("  smb-share get  SERVER SHARE USER REMOTE-FILE LOCAL-FILE");
    puts("  smb-share put  SERVER SHARE USER LOCAL-FILE REMOTE-FILE");
    puts("  smb-share check SERVER");
    puts("  smb-share [--encrypt] explore SERVER SHARE [USER]");
    puts("  Add --encrypt before the command to require SMB3 encryption.");
    puts("  USER can be COMPUTER\\username or DOMAIN\\username.");
    puts("  Run without arguments for interactive prompts.");
}

static int read_line(const char *prompt, WCHAR *value, DWORD size, int secret)
{
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode, count = 0;
    int result = 0;
    fputs(prompt, stdout);
    fflush(stdout);
    if (GetConsoleMode(input, &mode)) {
        if (secret && !SetConsoleMode(input, mode & ~ENABLE_ECHO_INPUT)) return 0;
        result = ReadConsoleW(input, value, size - 1, &count, NULL) != 0;
        if (secret) {
            SetConsoleMode(input, mode);
            putchar('\n');
        }
        if (!result || !count || value[count - 1] != L'\n') return 0;
        value[count] = 0;
    } else {
        char text[INPUT_SIZE * 4];
        if (fgets(text, sizeof(text), stdin) && (strchr(text, '\n') || feof(stdin)))
            result = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, value, (int)size) != 0;
        if (secret) SecureZeroMemory(text, sizeof(text));
    }
    if (result) value[wcscspn(value, L"\r\n")] = 0;
    return result;
}

static int valid_remote_path(const WCHAR *path, int allow_root)
{
    if (!*path) return allow_root;
    if (*path == L'/' || *path == L'\\' || wcspbrk(path, L":\r\n")) return 0;
    const WCHAR *start = path;
    for (const WCHAR *p = path;; ++p) {
        if (*p && *p != L'/' && *p != L'\\') continue;
        size_t n = (size_t)(p - start);
        if (!n || (n == 1 && start[0] == L'.') ||
            (n == 2 && start[0] == L'.' && start[1] == L'.')) return 0;
        if (!*p) return 1;
        start = p + 1;
    }
}

static void print_name(const char *name)
{
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        if (*p < 32 || *p == 127) printf("\\x%02x", *p);
        else putchar(*p);
    }
    putchar('\n');
}

static int show_directory(struct smb2_context *ctx, const char *path)
{
    struct smb2dir *dir = smb2_opendir(ctx, path);
    if (!dir) return -1;
    for (struct smb2dirent *entry; (entry = smb2_readdir(ctx, dir));) {
        if (!strcmp(entry->name, ".") || !strcmp(entry->name, "..")) continue;
        if (entry->st.smb2_type == SMB2_TYPE_DIRECTORY) fputs("      <DIR>  ", stdout);
        else printf("%11llu  ", (unsigned long long)entry->st.smb2_size);
        print_name(entry->name);
    }
    smb2_closedir(ctx, dir);
    return 0;
}

static int nonce_hex(char suffix[25])
{
    unsigned char bytes[12];
    if (BCryptGenRandom(NULL, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return 0;
    for (size_t i = 0; i < sizeof(bytes); ++i) snprintf(suffix + 2 * i, 3, "%02x", bytes[i]);
    return 1;
}

static int download(struct smb2_context *ctx, const char *remote, const WCHAR *local)
{
    struct smb2_stat_64 info;
    if (smb2_stat(ctx, remote, &info) < 0 || info.smb2_type != SMB2_TYPE_FILE) return -1;
    if (GetFileAttributesW(local) != INVALID_FILE_ATTRIBUTES) {
        fputs("Local destination already exists. Choose a different name.\n", stderr);
        return 1;
    }
    char token[25];
    if (!nonce_hex(token)) return 1;
    size_t cap = wcslen(local) + 40;
    WCHAR *temporary = malloc(cap * sizeof(*temporary));
    if (!temporary) return 1;
    swprintf(temporary, cap, L"%ls.smb-part-%hs", local, token);
    int descriptor = _wopen(temporary, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (descriptor < 0) {
        fputs("Could not create the local destination.\n", stderr);
        free(temporary);
        return 1;
    }
    int success = 1;
    struct smb2fh *file = smb2_open(ctx, remote, O_RDONLY);
    if (!file) success = -1;
    else {
        uint8_t block[BLOCK_SIZE];
        uint32_t size = smb2_get_max_read_size(ctx);
        if (size > sizeof(block)) size = sizeof(block);
        for (;;) {
            int received = smb2_read(ctx, file, block, size);
            if (received < 0) { success = -1; break; }
            if (!received) { success = 0; break; }
            if (_write(descriptor, block, received) != received) break;
        }
        if (smb2_close(ctx, file) < 0 && !success) success = -1;
    }
    if (_close(descriptor) && !success) success = 1;
    if (!success && !MoveFileExW(temporary, local, MOVEFILE_WRITE_THROUGH)) success = 1;
    if (success) DeleteFileW(temporary);
    if (success == 1) fputs("Could not finish writing the local file.\n", stderr);
    free(temporary);
    return success;
}

static int upload(struct smb2_context *ctx, const WCHAR *local, const char *remote)
{
    FILE *file = _wfopen(local, L"rb");
    if (!file) {
        fputs("Could not read the local source file.\n", stderr);
        return 1;
    }
    char token[25];
    if (!nonce_hex(token)) { fclose(file); return 1; }
    size_t cap = strlen(remote) + 40;
    char *temporary = malloc(cap);
    if (!temporary) { fclose(file); return 1; }
    snprintf(temporary, cap, "%s.smb-part-%s", remote, token);
    struct smb2fh *output = smb2_open(ctx, temporary, O_WRONLY | O_CREAT | O_EXCL);
    if (!output) {
        free(temporary);
        fclose(file);
        return -1;
    }

    int success = 0;
    uint8_t block[BLOCK_SIZE];
    uint32_t size = smb2_get_max_write_size(ctx);
    if (size > sizeof(block)) size = sizeof(block);
    for (;;) {
        size_t count = fread(block, 1, size, file);
        if (!count) break;
        size_t offset = 0;
        while (offset < count) {
            int sent = smb2_write(ctx, output, block + offset, (uint32_t)(count - offset));
            if (sent <= 0) { success = -1; break; }
            offset += sent;
        }
        if (success) break;
    }
    if (ferror(file) && !success) { fputs("Could not read the whole local file.\n", stderr); success = 1; }
    fclose(file);
    if (!success && smb2_fsync(ctx, output) < 0) success = -1;
    if (smb2_close(ctx, output) < 0 && !success) success = -1;
    if (!success && smb2_rename(ctx, temporary, remote) < 0) success = -1;
    if (success) {
        if (success < 0) fprintf(stderr, "SMB upload failed: %s\n", smb2_get_error(ctx));
        if (smb2_unlink(ctx, temporary) < 0)
            fputs("The server did not remove the partial upload. Check the destination folder.\n", stderr);
        success = 1;
    }
    free(temporary);
    return success;
}

static int check_server(const WCHAR *server)
{
    if (!smb_valid_share_part(server)) {
        fputs("Enter a server name or IP address.\n", stderr);
        return 2;
    }
    char *host = smb_utf8(server);
    struct smb2_context *ctx = smb2_init_context();
    struct smb_connection_result connection = {0};
    int status = 1;
    if (host && ctx) {
        if (smb2_connect_async(ctx, host, smb_connection_finished, &connection) >= 0 &&
            !smb_wait_for_connection(ctx, &connection)) {
            puts("Connected to the server's SMB port. No credentials were sent.");
            status = 0;
        } else {
            fprintf(stderr, "Could not reach the SMB port: %s\n", smb2_get_error(ctx));
        }
    }
    if (ctx) smb2_destroy_context(ctx);
    free(host);
    return status;
}

static int run_command(const WCHAR **args, int count, int encrypt)
{
    const WCHAR *verb = args[0];
    int list = !wcscmp(verb, L"list");
    int get = !wcscmp(verb, L"get");
    int put = !wcscmp(verb, L"put");
    if ((!list && !get && !put) || (list && count != 4 && count != 5) ||
        (!list && count != 6)) { usage(); return 2; }
    const WCHAR *remote = list && count == 4 ? L"" : args[put ? 5 : 4];
    if (!smb_valid_share_part(args[1]) || !smb_valid_share_part(args[2]) ||
        !*args[3] || !valid_remote_path(remote, list)) {
        fputs("Enter a server, share, user, and a path relative to the share.\n", stderr);
        return 2;
    }
    char *path = smb_utf8(remote);
    struct smb2_context *ctx = NULL;
    WCHAR secret[INPUT_SIZE] = {0};
    int status = 1;
    if (!path) goto done;
    if (!read_line("SMB password: ", secret, INPUT_SIZE, 1) || !*secret) {
        fputs("A password is required.\n", stderr);
        goto done;
    }
    char error[512];
    ctx = smb_connect_share(args[1], args[2], args[3], secret, encrypt, error, sizeof(error));
    SecureZeroMemory(secret, sizeof(secret));
    if (!ctx) {
        fprintf(stderr, "SMB connection failed: %s\n", error);
        goto done;
    }
    printf("Connected using SMB dialect 0x%04x.\n", smb2_get_dialect(ctx));
    status = list ? show_directory(ctx, path)
                  : get ? download(ctx, path, args[5]) : upload(ctx, args[4], path);
    if (status < 0) {
        fprintf(stderr, "SMB operation failed: %s\n", smb2_get_error(ctx));
        status = 1;
    } else if (!status && !list) puts("Transfer complete.");
    smb2_disconnect_share(ctx);

done:
    if (ctx) smb2_destroy_context(ctx);
    SecureZeroMemory(secret, sizeof(secret));
    free(path);
    return status;
}

static int interactive(void)
{
    WCHAR fields[6][INPUT_SIZE];
    const WCHAR *args[6] = {fields[0],fields[1],fields[2],fields[3],fields[4],fields[5]};
    int status = 0;
    puts("SMB Share Client\n");
    if (!read_line("Server name or address: ", fields[1], INPUT_SIZE, 0) ||
        !read_line("Share name: ", fields[2], INPUT_SIZE, 0) ||
        !read_line("Share user: ", fields[3], INPUT_SIZE, 0)) return 1;

    while (read_line("\nCommand (list, get, put, check, exit): ", fields[0], INPUT_SIZE, 0)) {
        if (!wcscmp(fields[0], L"exit")) break;
        if (!wcscmp(fields[0], L"check")) {
            status = check_server(fields[1]);
        } else if (!wcscmp(fields[0], L"list")) {
            if (!read_line("Remote folder (Enter for share root): ", fields[4], INPUT_SIZE, 0)) break;
            status = run_command(args, 5, 0);
        } else if (!wcscmp(fields[0], L"get")) {
            if (!read_line("Remote file: ", fields[4], INPUT_SIZE, 0) ||
                !read_line("Save as local file: ", fields[5], INPUT_SIZE, 0)) break;
            status = run_command(args, 6, 0);
        } else if (!wcscmp(fields[0], L"put")) {
            if (!read_line("Local file: ", fields[4], INPUT_SIZE, 0) ||
                !read_line("Save as remote file: ", fields[5], INPUT_SIZE, 0)) break;
            status = run_command(args, 6, 0);
        } else puts("Choose list, get, put, check, or exit.");
    }
    return status;
}

static int create_shortcut(void)
{
    WCHAR desktop[MAX_PATH], shortcut[MAX_PATH], exe[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, exe, ARRAYSIZE(exe));
    if (!length || length >= ARRAYSIZE(exe) ||
        FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktop)))
        return 1;
    int chars = swprintf(shortcut, ARRAYSIZE(shortcut), L"%ls\\SMB Share Client.lnk", desktop);
    if (chars < 0 || chars >= (int)ARRAYSIZE(shortcut)) return 1;

    HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(result)) return 1;
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    result = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link);
    if (SUCCEEDED(result)) result = IShellLinkW_SetPath(link, exe);
    if (SUCCEEDED(result)) result = IShellLinkW_SetDescription(link, L"List and transfer files on SMB shares");
    if (SUCCEEDED(result)) result = IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file);
    if (SUCCEEDED(result)) result = IPersistFile_Save(file, shortcut, TRUE);
    if (file) IPersistFile_Release(file);
    if (link) IShellLinkW_Release(link);
    CoUninitialize();
    return FAILED(result);
}

static int open_explorer(const WCHAR **args, int count, int encrypt)
{
    if ((count != 2 && count != 3) || !smb_valid_share_part(args[0]) || !smb_valid_share_part(args[1]) ||
        (count == 3 && wcspbrk(args[2], L"\r\n"))) {
        usage();
        return 2;
    }
    WCHAR profile[2048];
    GUID identity;
    WCHAR id[39];
    if (FAILED(CoCreateGuid(&identity)) || !StringFromGUID2(&identity, id, ARRAYSIZE(id))) return 1;
    int length = swprintf(profile, ARRAYSIZE(profile), L"%ls\n%ls\n%ls\n%d\n%ls", args[0], args[1],
                         count == 3 ? args[2] : L"", encrypt, id);
    if (length < 0 || length >= (int)ARRAYSIZE(profile) - 1) return 2;
    static const WCHAR clsid[] = L"CLSID\\{47CF339F-7A55-47BE-A571-6529A07D9649}\\InprocServer32";
    HKEY key;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, clsid, 0, KEY_QUERY_VALUE, &key)) {
        fputs("Register smb-explorer.dll with regsvr32 before opening a share in Explorer.\n", stderr);
        return 1;
    }
    RegCloseKey(key);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNT\\SmbExplorer", 0, NULL, 0,
                       KEY_SET_VALUE, NULL, &key, NULL)) return 1;
    LONG status = RegSetValueExW(key, L"Target", 0, REG_SZ, (const BYTE *)profile,
                                 (length + 1) * sizeof(WCHAR));
    RegCloseKey(key);
    if (status) return 1;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE folder = NULL;
    if (FAILED(hr)) return 1;
    hr = SHParseDisplayName(L"::{47CF339F-7A55-47BE-A571-6529A07D9649}", NULL, &folder, 0, NULL);
    if (SUCCEEDED(hr)) {
        SHELLEXECUTEINFOW open = {0};
        open.cbSize = sizeof(open);
        open.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_NO_UI;
        open.lpVerb = L"open";
        open.lpIDList = folder;
        open.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&open)) {
            DWORD error = GetLastError();
            fprintf(stderr, "Explorer could not open the SMB folder (%lu).\n", error);
            hr = error ? HRESULT_FROM_WIN32(error) : E_FAIL;
        }
    } else fprintf(stderr, "Explorer could not find the SMB folder (0x%08lx).\n", (ULONG)hr);
    CoTaskMemFree(folder);
    CoUninitialize();
    return FAILED(hr);
}

int wmain(int argc, WCHAR **argv)
{
    if (argc == 2 && !wcscmp(argv[1], L"--create-shortcut")) return create_shortcut();
    if (argc == 2 && (!wcscmp(argv[1], L"--help") || !wcscmp(argv[1], L"-h"))) {
        usage();
        return 0;
    }
    int encrypt = argc > 1 && !wcscmp(argv[1], L"--encrypt");
    if (argc > encrypt + 1 && !wcscmp(argv[encrypt + 1], L"explore"))
        return open_explorer((const WCHAR **)(argv + encrypt + 2), argc - encrypt - 2, encrypt);
    SetConsoleOutputCP(CP_UTF8);
    WSADATA network;
    if (WSAStartup(MAKEWORD(2, 2), &network)) {
        fputs("Could not initialize Windows networking.\n", stderr);
        return 1;
    }
    int result = argc == 3 && !wcscmp(argv[1], L"check") ? check_server(argv[2]) :
                 argc == 1 ? interactive() : argc > encrypt + 1 ?
                 run_command((const WCHAR **)(argv + 1 + encrypt), argc - 1 - encrypt, encrypt) : 2;
    WSACleanup();
    return result;
}
