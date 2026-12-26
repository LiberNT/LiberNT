/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server that answers with cut, oversized and random replies breaks nothing but its own connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <malloc.h>
#include <sys/socket.h>
#include "sdk/lib/3rdparty/libsmb2/lib/libsmb2.c"
#include <hostcheck.h>

#define HEADER 64
#define ROOM   4096

unsigned int HostChecks, HostCheckFailures;

typedef enum
{
    Negotiation, Logon, Create, Close, Flush, Read, Write, Lock, Echo, Directory, Notice, Query, QueryRaw, SetInfo, Control,
    ControlRaw, Tree, NoTree, Logoff, Commands
} KIND;

typedef struct { KIND Kind; uint8_t Type, Class; uint32_t Code; } COMMAND;

static const COMMAND Asked[] =
{
    { Negotiation }, { Logon }, { Create }, { Close }, { Flush }, { Read }, { Write }, { Lock }, { Echo }, { Directory },
    { Notice }, { SetInfo }, { Tree }, { NoTree }, { Logoff },
    { QueryRaw, SMB2_0_INFO_FILE, SMB2_FILE_ALL_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_ALL_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_BASIC_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_STANDARD_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_STREAM_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_NETWORK_OPEN_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_NORMALIZED_NAME_INFORMATION },
    { Query, SMB2_0_INFO_FILE, SMB2_FILE_ATTRIBUTE_TAG_INFORMATION },
    { Query, SMB2_0_INFO_FILESYSTEM, SMB2_FILE_FS_VOLUME_INFORMATION },
    { Query, SMB2_0_INFO_FILESYSTEM, SMB2_FILE_FS_ATTRIBUTE_INFORMATION },
    { Query, SMB2_0_INFO_FILESYSTEM, SMB2_FILE_FS_FULL_SIZE_INFORMATION },
    { Query, SMB2_0_INFO_FILESYSTEM, SMB2_FILE_FS_OBJECT_ID_INFORMATION },
    { Query, SMB2_0_INFO_FILESYSTEM, SMB2_FILE_FS_SECTOR_SIZE_INFORMATION },
    { Query, SMB2_0_INFO_SECURITY, 0 },
    { ControlRaw, 0, 0, SMB2_FSCTL_DFS_GET_REFERRALS },
    { ControlRaw, 0, 0, SMB2_FSCTL_SRV_COPYCHUNK },
    { Control, 0, 0, SMB2_FSCTL_GET_REPARSE_POINT },
    { Control, 0, 0, SMB2_FSCTL_SRV_REQUEST_RESUME_KEY },
};

static uint64_t Seed;
static uint8_t Into[1000];
static int Ends;
static volatile uint32_t Sum;

static uint32_t Random(uint32_t Below)
{
    Seed ^= Seed << 13;
    Seed ^= Seed >> 7;
    Seed ^= Seed << 17;
    return (uint32_t)((Seed >> 16) % Below);
}

static void Put(uint8_t *Place, uint64_t Value, int Bytes)
{
    while (Bytes-- != 0)
    {
        *Place++ = (uint8_t)Value;
        Value >>= 8;
    }
}

static void Look(const void *Bytes, size_t Length)
{
    const uint8_t *Byte = Bytes;

    while (Byte != NULL && Length-- != 0)
        Sum += *Byte++;
}

/* who asked reads all that it is told is there */
static void OnReply(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    const COMMAND *Command = Context;

    Ends++;
    /* only an error has another body */
    if (Data == NULL || ((uint32_t)Status >= 0xC0000000 && Status != (int)SMB2_STATUS_MORE_PROCESSING_REQUIRED) ||
        Status == (int)SMB2_STATUS_STOPPED_ON_SYMLINK)
        return;
    switch (Command->Kind)
    {
    case Create:
        Look(((struct smb2_create_reply *)Data)->create_context, ((struct smb2_create_reply *)Data)->create_context_length);
        break;
    case Read:
        Look(((struct smb2_read_reply *)Data)->data, ((struct smb2_read_reply *)Data)->data_length);
        break;
    case Directory:
        Look(((struct smb2_query_directory_reply *)Data)->output_buffer, ((struct smb2_query_directory_reply *)Data)->output_buffer_length);
        break;
    case Notice:
        Look(((struct smb2_change_notify_reply *)Data)->output, ((struct smb2_change_notify_reply *)Data)->output_buffer_length);
        break;
    case QueryRaw:
        Look(((struct smb2_query_info_reply *)Data)->output_buffer, ((struct smb2_query_info_reply *)Data)->output_buffer_length);
        break;
    case ControlRaw:
        Look(((struct smb2_ioctl_reply *)Data)->output, ((struct smb2_ioctl_reply *)Data)->output_count);
        break;
    case Query:
        smb2_free_data(Ctx, ((struct smb2_query_info_reply *)Data)->output_buffer);
        break;
    case Control:
        smb2_free_data(Ctx, ((struct smb2_ioctl_reply *)Data)->output);
        break;
    case Logon:
        Look(((struct smb2_session_setup_reply *)Data)->security_buffer, ((struct smb2_session_setup_reply *)Data)->security_buffer_length);
        break;
    default:
        break;
    }
}

static struct smb2_pdu *Ask(struct smb2_context *Ctx, const COMMAND *Command)
{
    static uint8_t Bytes[] = "some bytes";
    static uint16_t Name[] = { 'a', 'b' };
    struct smb2_lock_element Element = { 0 };
    union
    {
        struct smb2_create_request Create;
        struct smb2_close_request Close;
        struct smb2_flush_request Flush;
        struct smb2_read_request Read;
        struct smb2_write_request Write;
        struct smb2_lock_request Lock;
        struct smb2_query_directory_request Directory;
        struct smb2_change_notify_request Notice;
        struct smb2_query_info_request Query;
        struct smb2_set_info_request Set;
        struct smb2_ioctl_request Control;
        struct smb2_tree_connect_request Tree;
        struct smb2_session_setup_request Logon;
    } Request;

    memset(&Request, 0, sizeof(Request));
    switch (Command->Kind)
    {
    case Logon:
        Request.Logon.security_buffer = Bytes;
        Request.Logon.security_buffer_length = sizeof(Bytes);
        return smb2_cmd_session_setup_async(Ctx, &Request.Logon, OnReply, (void *)Command);
    case Create:
        Request.Create.name = "file";
        return smb2_cmd_create_async(Ctx, &Request.Create, OnReply, (void *)Command);
    case Close:
        return smb2_cmd_close_async(Ctx, &Request.Close, OnReply, (void *)Command);
    case Flush:
        return smb2_cmd_flush_async(Ctx, &Request.Flush, OnReply, (void *)Command);
    case Read:
        Request.Read.length = sizeof(Into);
        Request.Read.buf = Into;
        return smb2_cmd_read_async(Ctx, &Request.Read, OnReply, (void *)Command);
    case Write:
        Request.Write.length = sizeof(Bytes);
        Request.Write.buf = Bytes;
        return smb2_cmd_write_async(Ctx, &Request.Write, 0, OnReply, (void *)Command);
    case Lock:
        Request.Lock.lock_count = 1;
        Request.Lock.locks = &Element;
        return smb2_cmd_lock_async(Ctx, &Request.Lock, OnReply, (void *)Command);
    case Echo:
        return smb2_cmd_echo_async(Ctx, OnReply, (void *)Command);
    case Directory:
        Request.Directory.file_information_class = SMB2_FILE_ID_FULL_DIRECTORY_INFORMATION;
        Request.Directory.output_buffer_length = ROOM;
        Request.Directory.name = "*";
        return smb2_cmd_query_directory_async(Ctx, &Request.Directory, OnReply, (void *)Command);
    case Notice:
        Request.Notice.output_buffer_length = ROOM;
        return smb2_cmd_change_notify_async(Ctx, &Request.Notice, OnReply, (void *)Command);
    case Query:
    case QueryRaw:
        Request.Query.info_type = Command->Type;
        Request.Query.file_info_class = Command->Class;
        Request.Query.output_buffer_length = ROOM;
        return (Command->Kind == Query ? smb2_cmd_query_info_async : smb2_cmd_query_info_raw_async)(Ctx, &Request.Query, OnReply,
                                                                                                 (void *)Command);
    case SetInfo:
    {
        struct smb2_file_end_of_file_info End = { 5 };

        Request.Set.info_type = SMB2_0_INFO_FILE;
        Request.Set.file_info_class = SMB2_FILE_END_OF_FILE_INFORMATION;
        Request.Set.input_data = &End;
        return smb2_cmd_set_info_async(Ctx, &Request.Set, OnReply, (void *)Command);
    }
    case Control:
    case ControlRaw:
        Request.Control.ctl_code = Command->Code;
        Request.Control.max_output_response = ROOM;
        Request.Control.flags = SMB2_0_IOCTL_IS_FSCTL;
        return (Command->Kind == Control ? smb2_cmd_ioctl_async : smb2_cmd_ioctl_raw_async)(Ctx, &Request.Control, OnReply,
                                                                                         (void *)Command);
    case Tree:
        Request.Tree.path = Name;
        Request.Tree.path_length = sizeof(Name);
        return smb2_cmd_tree_connect_async(Ctx, &Request.Tree, OnReply, (void *)Command);
    case NoTree:
        return smb2_cmd_tree_disconnect_async(Ctx, OnReply, (void *)Command);
    default:
        return smb2_cmd_logoff_async(Ctx, OnReply, (void *)Command);
    }
}

/* the body that a good server would send; how long it is */
static int Answer(uint8_t *Body, const COMMAND *Command, int *Smb)
{
    static const uint8_t Codes[Commands] =
    {
        [Negotiation] = SMB2_NEGOTIATE, [Logon] = SMB2_SESSION_SETUP, [Create] = SMB2_CREATE, [Close] = SMB2_CLOSE,
        [Flush] = SMB2_FLUSH, [Read] = SMB2_READ, [Write] = SMB2_WRITE, [Lock] = SMB2_LOCK, [Echo] = SMB2_ECHO,
        [Directory] = SMB2_QUERY_DIRECTORY, [Notice] = SMB2_CHANGE_NOTIFY, [Query] = SMB2_QUERY_INFO,
        [QueryRaw] = SMB2_QUERY_INFO, [SetInfo] = SMB2_SET_INFO, [Control] = SMB2_IOCTL, [ControlRaw] = SMB2_IOCTL,
        [Tree] = SMB2_TREE_CONNECT, [NoTree] = SMB2_TREE_DISCONNECT, [Logoff] = SMB2_LOGOFF
    };
    int Data = 200, i;

    *Smb = Codes[Command->Kind];
    switch (Command->Kind)
    {
    case Negotiation:
        Put(Body, 65, 2);
        Put(Body + 2, 1, 2);
        Put(Body + 4, SMB2_VERSION_0311, 2);
        Put(Body + 6, 2, 2);
        for (i = 28; i < 40; i += 4)
            Put(Body + i, 0x100000, 4);
        Put(Body + 56, HEADER + 64, 2);
        Put(Body + 60, HEADER + 64, 4);
        Put(Body + 58, 2, 2);
        Put(Body + 64, SMB2_PREAUTH_INTEGRITY_CAP, 2);
        Put(Body + 66, 38, 2);
        Put(Body + 112, SMB2_ENCRYPTION_CAP, 2);
        Put(Body + 114, 4, 2);
        Put(Body + 120, 1, 2);
        Put(Body + 122, SMB2_ENCRYPTION_AES_128_CCM, 2);
        return 124;
    case Logon:
        Put(Body, 9, 2);
        Put(Body + 4, HEADER + 8, 2);
        Put(Body + 6, 60, 2);
        memcpy(Body + 8, "NTLMSSP", 8);
        Body[16] = 2;
        Body[24] = 56;
        Put(Body + 28, 0xE28A8215, 4);
        Body[48] = Body[50] = 4;
        Body[52] = 56;
        return 68;
    case Create:
        Put(Body, 89, 2);
        Put(Body + 80, HEADER + 88, 4);
        Put(Body + 84, 56, 4);
        Body[88 + 4] = 16;
        Body[88 + 6] = 4;
        Body[88 + 10] = 24;
        Body[88 + 12] = 32;
        memcpy(Body + 88 + 16, "RqLs", 4);
        return 88 + 56;
    case Close:
        Put(Body, 60, 2);
        return 60;
    case Read:
        Put(Body, 17, 2);
        Body[2] = HEADER + 16;
        Put(Body + 4, Data, 4);
        return 16 + Data;
    case Write:
        Put(Body, 17, 2);
        return 16;
    case Directory:
    case Notice:
    case Query:
    case QueryRaw:
        Put(Body, 9, 2);
        Put(Body + 2, HEADER + 8, 2);
        if (Command->Type == SMB2_0_INFO_SECURITY)
        {
            Body[8] = 1;
            Body[8 + 4] = 20;
            Body[8 + 8] = 32;
            Body[8 + 16] = 44;
            Body[8 + 20] = Body[8 + 32] = Body[8 + 21] = Body[8 + 33] = 1;
            Body[8 + 44] = 2;
            Body[8 + 46] = 48;
            Body[8 + 48] = 2;
            for (i = 0; i < 2; i++)
            {
                Body[8 + 52 + 20 * i] = i ? 9 : 0;
                Body[8 + 54 + 20 * i] = 20;
                Body[8 + 60 + 20 * i] = Body[8 + 61 + 20 * i] = 1;
            }
            Data = 92;
        }
        else if (Command->Class == SMB2_FILE_STREAM_INFORMATION)
        {
            Body[8] = 32;
            Body[8 + 4] = Body[8 + 36] = 8;
            Data = 64;
        }
        else
        {
            for (i = 8; i < 8 + Data; i++)
                Body[i] = i % 4 == 0 ? (uint8_t)i : 0;
        }
        Put(Body + 4, Data, 4);
        return 8 + Data;
    case SetInfo:
        Put(Body, 2, 2);
        return 2;
    case Control:
    case ControlRaw:
        Put(Body, 49, 2);
        Put(Body + 4, Command->Code, 4);
        Put(Body + 24, HEADER + 48, 4);
        Put(Body + 32, HEADER + 48, 4);
        Put(Body + 48, SMB2_REPARSE_TAG_SYMLINK, 4);
        Data = 60;
        Put(Body + 48 + 4, Data - 8, 2);
        Body[48 + 10] = Body[48 + 12] = Body[48 + 14] = 20;
        Put(Body + 36, Data, 4);
        return 48 + Data;
    case Tree:
        Put(Body, 16, 2);
        return 16;
    default:
        Put(Body, 4, 2);
        return 4;
    }
}

static int Spoil(uint8_t *Message, int Length)
{
    static const uint32_t Edges[] = { 0, 1, 2, 7, 8, 0x3f, 0x40, 0x48, 0x7fff, 0xfffe, 0xffff, 0x7fffffff, 0x80000000, 0xfffffff0, 0xffffffff };
    int Changes = (int)Random(4), At, Size;
    uint32_t Value;

    if (Random(3) == 0)
        Length = (int)Random(Length + 1);
    else if (Random(4) == 0)
        Length += (int)Random(400);
    while (Changes-- != 0)
    {
        At = Random(4) == 0 ? 4 + (int)Random(HEADER - 4) : HEADER + (int)Random(160);
        Size = 1 << Random(3);
        At &= ~(Size - 1);
        Value = Random(2) ? Edges[Random(sizeof(Edges) / sizeof(Edges[0]))] : Random(3) ? Random(300) : Random(0xffffffff);
        if (Random(8) == 0)
            Value = Length + Random(9) - 4;
        Put(Message + At, Value, Size);
    }
    if (Random(16) == 0)
        for (At = HEADER; At < Length; At++)
            Message[At] = (uint8_t)Random(256);
    return Length;
}

static struct smb2_context *Begin(int *Wire, const COMMAND *Command)
{
    struct smb2_context *Ctx = smb2_init_context();
    struct connect_data *Data;
    struct smb2_pdu *Pdu;
    uint8_t Sent[2000];
    int Pair[2];

    HOST_CHECK(Ctx != NULL && socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, Pair) == 0);
    Ctx->fd = Pair[0];
    *Wire = Pair[1];
    Ctx->credits = 100;
    Ctx->supports_multi_credit = 1;
    Ctx->max_transact_size = 0x100000;
    Ctx->server = strdup("server");
    smb2_set_user(Ctx, "joe");
    smb2_set_password(Ctx, "password");
    Ends = 0;
    if (Command->Kind == Negotiation)
    {
        Data = calloc(1, sizeof(*Data));
        Data->cb = OnReply;
        Data->cb_data = (void *)Command;
        Data->server = strdup("server");
        Data->share = strdup("IPC$");
        Data->user = strdup("joe");
        Data->utf16_unc = smb2_utf8_to_utf16("\\\\server\\IPC$");
        Ctx->connect_data = Data;
        Ctx->connect_data_owned = 1;
        connect_cb(Ctx, 0, NULL, Data);
    }
    else
    {
        Ctx->dialect = SMB2_VERSION_0302;
        smb2_connect_tree_id(Ctx, 7);
        Pdu = Ask(Ctx, Command);
        HOST_CHECK(Pdu != NULL);
        smb2_queue_pdu(Ctx, Pdu);
    }
    HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
    HOST_CHECK(read(*Wire, Sent, sizeof(Sent)) > HEADER);
    return Ctx;
}

static int Compose(uint8_t *Message, const COMMAND *Command, uint64_t MessageId)
{
    int Smb, Length;

    memset(Message, 0, ROOM);
    Length = HEADER + Answer(Message + HEADER, Command, &Smb);
    memcpy(Message, "\xfeSMB", 4);
    Put(Message + 4, HEADER, 2);
    Put(Message + 12, Smb, 2);
    Put(Message + 14, 10, 2);
    Put(Message + 16, SMB2_FLAGS_SERVER_TO_REDIR, 4);
    Put(Message + 24, MessageId, 8);
    if (Command->Kind == Logon)
        Put(Message + 8, SMB2_STATUS_MORE_PROCESSING_REQUIRED, 4);
    return Length;
}

static int Send(struct smb2_context *Ctx, int Wire, const uint8_t *Message, int Length)
{
    uint8_t Size[4] = { 0, 0, (uint8_t)(Length >> 8), (uint8_t)Length };
    int Cut = (int)Random(Length + 1), Result = 0;

    HOST_CHECK(write(Wire, Size, 4) == 4 && write(Wire, Message, Cut) == Cut);
    Result = smb2_service(Ctx, POLLIN);
    if (Result == 0 && SMB2_VALID_SOCKET(Ctx->fd))
    {
        HOST_CHECK(write(Wire, Message + Cut, Length - Cut) == Length - Cut);
        Result = smb2_service(Ctx, POLLIN);
    }
    return Result;
}

/* Every command is answered once, whatever comes */
static void Spoiled(const COMMAND *Command, int Times)
{
    static uint8_t Message[2 * ROOM];
    struct smb2_context *Ctx;
    int Wire, Length, Next;

    while (Times-- != 0)
    {
        Ctx = Begin(&Wire, Command);
        Length = Spoil(Message, Compose(Message, Command, 0));
        if (Random(8) == 0 && Length > HEADER)
        {
            Next = (Length + 7) & ~7;
            Put(Message + 20, Next, 4);
            Length = Next + Spoil(Message + Next, Compose(Message + Next, &Asked[Random(sizeof(Asked) / sizeof(Asked[0]))], 0));
        }
        Send(Ctx, Wire, Message, Length);
        /* the logon that follows a good negotiation */
        if (Command->Kind == Negotiation && SMB2_VALID_SOCKET(Ctx->fd) && Ends == 0 && Ctx->connect_data != NULL)
        {
            static const COMMAND Challenge = { Logon };

            smb2_service(Ctx, POLLOUT);
            Send(Ctx, Wire, Message, Spoil(Message, Compose(Message, &Challenge, 1)));
        }
        close(Wire);
        smb2_destroy_context(Ctx);
        HOST_CHECK_MSG(Ends == 1, "command %d, class %d: %d answers", Command->Kind, Command->Class, Ends);
    }
}

/* What a reply takes is given back, however often somebody asks */
static void Repeated(const COMMAND *Command)
{
    static uint8_t Message[ROOM], Sent[2000];
    struct smb2_context *Ctx;
    size_t Before = 0;
    int Wire, Length, i;

    Ctx = Begin(&Wire, Command);
    for (i = 0; i < 50; i++)
    {
        Length = Compose(Message, Command, i);
        HOST_CHECK(Send(Ctx, Wire, Message, Length) == 0);
        HOST_CHECK_MSG(Ends == i + 1, "command %d, class %d: %s", Command->Kind, Command->Class, smb2_get_error(Ctx));
        if (i == 9)
            Before = mallinfo2().uordblks;
        smb2_queue_pdu(Ctx, Ask(Ctx, Command));
        HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0 && read(Wire, Sent, sizeof(Sent)) > HEADER);
        if (i == 9)
            Before = mallinfo2().uordblks;
    }
    HOST_CHECK_MSG(mallinfo2().uordblks <= Before, "command %d, class %d, code %x: %zu bytes are lost", Command->Kind, Command->Class,
                   Command->Code, mallinfo2().uordblks - Before);
    close(Wire);
    smb2_destroy_context(Ctx);
}

int main(int Count, char **Arguments)
{
    unsigned int i;

    for (i = 0; i < sizeof(Asked) / sizeof(Asked[0]); i++)
    {
        Seed = 0x9E3779B97F4A7C15ull * (i + 1);
        if (Asked[i].Kind != Negotiation && Asked[i].Kind != Logon && Asked[i].Kind != Tree && Asked[i].Kind != NoTree)
            Repeated(&Asked[i]);
        Spoiled(&Asked[i], Count > 1 ? atoi(Arguments[1]) : 3000);
    }
    return HOST_CHECK_DONE();
}
