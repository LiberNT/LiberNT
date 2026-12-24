/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The request of libsmb2 that cancels a command names it as MS-SMB2 2.2.30 and 3.2.4.24 say
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdlib.h>

/* the C library of the host has another random() */
#define random LibraryRandom
#include "sdk/lib/3rdparty/libsmb2/lib/smb2-cmd-cancel.c"
#undef random
#include <hostcheck.h>

static struct smb2_pdu Request, Cancel;

struct smb2_pdu *smb2_find_pdu(struct smb2_context *Ctx, uint64_t MessageId)
{
    return MessageId == Request.header.message_id ? &Request : NULL;
}

struct smb2_pdu *smb2_allocate_pdu(struct smb2_context *Ctx, enum smb2_command Command, smb2_command_cb Callback, void *Context)
{
    memset(&Cancel, 0, sizeof(Cancel));
    Cancel.header.command = Command;
    return &Cancel;
}

struct smb2_iovec *smb2_add_iovector(struct smb2_context *Ctx, struct smb2_io_vectors *Vectors, uint8_t *Buffer, size_t Length,
                                     void (*Free)(void *))
{
    static struct smb2_iovec Vector;

    HOST_CHECK(Length == SMB2_CANCEL_REQUEST_SIZE);
    Free(Buffer);
    return &Vector;
}

int smb2_set_uint16(struct smb2_iovec *Vector, int Offset, uint16_t Value)
{
    HOST_CHECK(Offset == 0 && Value == SMB2_CANCEL_REQUEST_SIZE);
    return 0;
}

int smb2_pad_to_64bit(struct smb2_context *Ctx, struct smb2_io_vectors *Vectors) { return 0; }
void smb2_free_pdu(struct smb2_context *Ctx, struct smb2_pdu *Pdu) { HOST_CHECK(0); }
void smb2_set_error(struct smb2_context *Ctx, const char *Format, ...) { }

int main(void)
{
    Request.header.message_id = 0x1234;
    HOST_CHECK(smb2_cmd_cancel_async(NULL, 0x1233, NULL, NULL) == NULL);
    HOST_CHECK(smb2_cmd_cancel_async(NULL, 0x1234, NULL, NULL) == &Cancel);
    HOST_CHECK(Cancel.header.command == SMB2_CANCEL && Cancel.header.message_id == 0x1234);
    HOST_CHECK(!(Cancel.header.flags & SMB2_FLAGS_ASYNC_COMMAND));

    Request.header.flags = SMB2_FLAGS_ASYNC_COMMAND;
    Request.header.async.async_id = 0x567800000001ULL;
    HOST_CHECK(smb2_cmd_cancel_async(NULL, 0x1234, NULL, NULL) == &Cancel);
    HOST_CHECK((Cancel.header.flags & SMB2_FLAGS_ASYNC_COMMAND) && Cancel.header.async.async_id == 0x567800000001ULL);
    HOST_CHECK_MSG(Cancel.header.message_id == 0x1234, "message %llx", (unsigned long long)Cancel.header.message_id);
    return HOST_CHECK_DONE();
}
