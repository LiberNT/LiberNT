/*
 * PROJECT:     LiberNT SMB Share
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Browse and transfer files over SMB from the command line
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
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
    puts("  smb-share cat  SERVER SHARE USER REMOTE-FILE");
    puts("  smb-share check SERVER");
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

static int download(struct smb2_context *ctx, const char *remote, const WCHAR *local)
{
    struct smb2_stat_64 info;
    if (smb2_stat(ctx, remote, &info) < 0 || info.smb2_type != SMB2_TYPE_FILE) return -1;
    if (GetFileAttributesW(local) != INVALID_FILE_ATTRIBUTES) {
        fputs("Local destination already exists. Choose a different name.\n", stderr);
        return 1;
    }
    char token[25];
    if (!smb_generate_token(token)) return 1;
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

static int print_file(struct smb2_context *ctx, const char *remote)
{
    struct smb2_stat_64 info;
    if (smb2_stat(ctx, remote, &info) < 0 || info.smb2_type != SMB2_TYPE_FILE) return -1;
    if (_setmode(_fileno(stdout), _O_BINARY) == -1) return 1;
    struct smb2fh *file = smb2_open(ctx, remote, O_RDONLY);
    if (!file) return -1;
    uint8_t block[BLOCK_SIZE];
    uint32_t size = smb2_get_max_read_size(ctx);
    if (size > sizeof(block)) size = sizeof(block);
    uint64_t offset = 0;
    int status = 0;
    for (;;) {
        int received = smb2_pread(ctx, file, block, size, offset);
        if (received < 0) { status = -1; break; }
        if (!received) break;
        if (fwrite(block, 1, received, stdout) != (size_t)received) { status = 1; break; }
        offset += received;
    }
    if (smb2_close(ctx, file) < 0 && !status) status = -1;
    return status;
}

static int upload(struct smb2_context *ctx, const WCHAR *local, const char *remote)
{
    BOOL temporary_left;
    HRESULT result = smb_upload_file(ctx, local, remote, &temporary_left);
    if (SUCCEEDED(result)) return 0;
    WCHAR message[256];
    if (FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, HRESULT_CODE(result), 0, message, ARRAYSIZE(message), NULL))
        fwprintf(stderr, L"SMB upload failed: %ls", message);
    else
        fprintf(stderr, "SMB upload failed (0x%08lx).\n", (unsigned long)result);
    if (temporary_left)
        fputs("The server did not remove the partial upload. Check the destination folder.\n", stderr);
    return 1;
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
    int cat = !wcscmp(verb, L"cat");
    if ((!list && !get && !put && !cat) || (list && count != 4 && count != 5) ||
        (cat && count != 5) || (!list && !cat && count != 6)) { usage(); return 2; }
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
    if (!cat) printf("Connected using SMB dialect 0x%04x.\n", smb2_get_dialect(ctx));
    status = list ? show_directory(ctx, path)
                  : get ? download(ctx, path, args[5])
                  : put ? upload(ctx, args[4], path) : print_file(ctx, path);
    if (status < 0) {
        fprintf(stderr, "SMB operation failed: %s\n", smb2_get_error(ctx));
        status = 1;
    } else if (!status && (get || put)) puts("Transfer complete.");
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

    while (read_line("\nCommand (list, get, put, cat, check, exit): ", fields[0], INPUT_SIZE, 0)) {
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
        } else if (!wcscmp(fields[0], L"cat")) {
            if (!read_line("Remote file: ", fields[4], INPUT_SIZE, 0)) break;
            status = run_command(args, 5, 0);
        } else puts("Choose list, get, put, cat, check, or exit.");
    }
    return status;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc == 2 && (!wcscmp(argv[1], L"--help") || !wcscmp(argv[1], L"-h"))) {
        usage();
        return 0;
    }
    int encrypt = argc > 1 && !wcscmp(argv[1], L"--encrypt");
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
