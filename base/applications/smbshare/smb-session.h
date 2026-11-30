/*
 * PROJECT:     LiberNT SMB Share
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Declare the shared SMB client functions
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#ifndef SMB_SESSION_H
#define SMB_SESSION_H

#include <winsock2.h>
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

struct smb2_context;

struct smb_connection_result {
    int complete;
    int status;
};

void smb_connection_finished(struct smb2_context *ctx, int status, void *data, void *opaque);
int smb_wait_for_connection(struct smb2_context *ctx, struct smb_connection_result *result);
char *smb_utf8(const WCHAR *text);
int smb_valid_share_part(const WCHAR *value);
int smb_generate_token(char suffix[25]);
HRESULT smb_upload_file(struct smb2_context *ctx, const WCHAR *local, const char *remote,
                        BOOL *temporary_left);
struct smb2_context *smb_connect_share(const WCHAR *server, const WCHAR *share,
                                       const WCHAR *account, const WCHAR *secret, int encrypt,
                                       char *error, size_t error_size);

#ifdef __cplusplus
}
#endif
#endif
