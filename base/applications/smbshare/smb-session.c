/*
 * PROJECT:     LiberNT SMB Share
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Open authenticated SMB connections
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#define WIN32_LEAN_AND_MEAN
#include "smb-session.h"
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>

char *smb_utf8(const WCHAR *text)
{
    int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, NULL, 0, NULL, NULL);
    if (!bytes) return NULL;
    char *result = malloc(bytes);
    if (result && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, result, bytes, NULL, NULL)) {
        free(result);
        result = NULL;
    }
    return result;
}

int smb_valid_share_part(const WCHAR *value)
{
    return *value && !wcspbrk(value, L"\\/\r\n");
}

void smb_connection_finished(struct smb2_context *ctx, int status, void *data, void *opaque)
{
    (void)ctx;
    (void)data;
    struct smb_connection_result *result = opaque;
    result->status = status;
    result->complete = 1;
}

int smb_wait_for_connection(struct smb2_context *ctx, struct smb_connection_result *result)
{
    const ULONGLONG deadline = GetTickCount64() + 15000;
    while (!result->complete) {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) {
            smb2_set_error(ctx, "Timed out connecting to the server");
            return -1;
        }
        size_t count = 0;
        int fallback = -1;
        const t_socket *sockets = smb2_get_fds(ctx, &count, &fallback);
        WSAPOLLFD pollfds[64];
        if (!count || count > ARRAYSIZE(pollfds)) {
            smb2_set_error(ctx, "Could not select an address for the server");
            return -1;
        }
        short events = (short)smb2_which_events(ctx);
        for (size_t i = 0; i < count; ++i)
            pollfds[i] = (WSAPOLLFD){sockets[i], events, 0};

        int timeout = (int)(deadline - now);
        if (fallback >= 0 && fallback < timeout) timeout = fallback;
        int ready = WSAPoll(pollfds, (ULONG)count, timeout);
        if (ready == SOCKET_ERROR) {
            smb2_set_error(ctx, "Socket polling failed (%d)", WSAGetLastError());
            return -1;
        }
        if (!ready && timeout == fallback) {
            if (smb2_service_fd(ctx, INVALID_SOCKET, 0) < 0 && !result->complete) return -1;
        } else if (ready) {
            for (size_t i = 0; i < count; ++i) {
                if (!pollfds[i].revents) continue;
                if (smb2_service_fd(ctx, pollfds[i].fd, pollfds[i].revents) < 0 && !result->complete) return -1;
                /* Servicing one socket can replace the other pending sockets. */
                break;
            }
        }
    }
    return result->status;
}

struct smb2_context *smb_connect_share(const WCHAR *server, const WCHAR *share,
                                       const WCHAR *account, const WCHAR *secret, int encrypt,
                                       char *error, size_t error_size)
{
    struct smb_connection_result connection = {0};
    struct smb2_context *ctx = smb2_init_context();
    char *host = smb_utf8(server), *name = smb_utf8(share), *credential = smb_utf8(account);
    char *password = smb_utf8(secret);
    int status = -1;
    if (!ctx) goto done;
    if (!host || !name || !credential || !password) {
        smb2_set_error(ctx, "Could not convert the SMB connection settings");
        goto done;
    }
    char *domain = NULL, *user = credential;
    char *separator = strchr(credential, '\\');
    if (separator) { *separator = 0; domain = credential; user = separator + 1; }
    if (!*user) {
        smb2_set_error(ctx, "A user name is required");
        goto done;
    }
    smb2_set_authentication(ctx, SMB2_SEC_NTLMSSP);
    smb2_set_sign(ctx, 1);
    if (encrypt) {
        smb2_set_version(ctx, SMB2_VERSION_ANY3);
        smb2_set_seal(ctx, 1);
    }
    smb2_set_timeout(ctx, 15);
    if (domain) smb2_set_domain(ctx, domain);
    smb2_set_user(ctx, user);
    smb2_set_password(ctx, password);
    SecureZeroMemory(password, strlen(password));
    if (smb2_connect_share_async(ctx, host, name, NULL, smb_connection_finished, &connection) >= 0)
        status = smb_wait_for_connection(ctx, &connection);

done:
    if (status) {
        snprintf(error, error_size, "%s", ctx ? smb2_get_error(ctx) : "Could not allocate an SMB session");
        if (ctx) smb2_destroy_context(ctx);
        ctx = NULL;
    }
    if (password) SecureZeroMemory(password, strlen(password));
    free(password);
    free(host);
    free(name);
    free(credential);
    return ctx;
}
