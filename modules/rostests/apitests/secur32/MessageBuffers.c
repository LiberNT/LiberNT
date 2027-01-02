/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for the buffers of signed and sealed NTLM messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#define SECURITY_WIN32
#include <sspi.h>

#define MAX_TOKEN 4096
#define FLAGS (ISC_REQ_CONFIDENTIALITY | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT)
#define SIZE 20

static CredHandle ClientCred, ServerCred;
static CtxtHandle Client, Server;
static BYTE Memory[8][64];

static BOOL
Open(void)
{
    static BYTE Message[4][MAX_TOKEN];
    ULONG Length[4], Attributes, i;
    SECURITY_STATUS Status = SEC_E_OK;
    TimeStamp Expiry;

    AcquireCredentialsHandleW(NULL, L"NTLM", SECPKG_CRED_OUTBOUND, NULL, NULL, NULL, NULL, &ClientCred, &Expiry);
    AcquireCredentialsHandleW(NULL, L"NTLM", SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL, &ServerCred, &Expiry);
    for (i = 0; i < 4 && Status >= 0; i++)
    {
        SecBuffer In = { i ? Length[i - 1] : 0, SECBUFFER_TOKEN, i ? Message[i - 1] : NULL };
        SecBuffer Out = { MAX_TOKEN, SECBUFFER_TOKEN, Message[i] };
        SecBufferDesc InDesc = { SECBUFFER_VERSION, 1, &In }, OutDesc = { SECBUFFER_VERSION, 1, &Out };

        if (i & 1)
            Status = AcceptSecurityContext(&ServerCred, i > 1 ? &Server : NULL, &InDesc, FLAGS, SECURITY_NATIVE_DREP,
                                           &Server, &OutDesc, &Attributes, &Expiry);
        else
            Status = InitializeSecurityContextW(&ClientCred, i ? &Client : NULL, NULL, FLAGS, 0, SECURITY_NATIVE_DREP,
                                                i ? &InDesc : NULL, 0, &Client, &OutDesc, &Attributes, &Expiry);
        Length[i] = Out.cbBuffer;
    }
    ok(Status == SEC_E_OK, "No context: %08lx\n", Status);
    return Status == SEC_E_OK;
}

static void
Close(void)
{
    DeleteSecurityContext(&Client);
    DeleteSecurityContext(&Server);
    FreeCredentialsHandle(&ClientCred);
    FreeCredentialsHandle(&ServerCred);
}

/* T token, D data, R read-only data, C read-only data with checksum, P padding, S stream, E empty */
static ULONG
Fill(SecBuffer *Buffers, const char *Layout)
{
    ULONG i, j;

    for (i = 0; Layout[i]; i++)
    {
        Buffers[i].pvBuffer = Memory[i];
        Buffers[i].cbBuffer = Layout[i] == 'T' ? 16 : SIZE;
        switch (Layout[i])
        {
            case 'T': Buffers[i].BufferType = SECBUFFER_TOKEN; break;
            case 'D': Buffers[i].BufferType = SECBUFFER_DATA; break;
            case 'R': Buffers[i].BufferType = SECBUFFER_DATA | SECBUFFER_READONLY; break;
            case 'C': Buffers[i].BufferType = SECBUFFER_DATA | SECBUFFER_READONLY_WITH_CHECKSUM; break;
            case 'P': Buffers[i].BufferType = SECBUFFER_PADDING; break;
            case 'S': Buffers[i].BufferType = SECBUFFER_STREAM; break;
            default: Buffers[i].BufferType = SECBUFFER_EMPTY; break;
        }
        for (j = 0; j < sizeof(Memory[i]); j++)
            Memory[i][j] = (BYTE)(i * 50 + j);
    }
    return i;
}

static BOOL
IsPlain(ULONG Index)
{
    ULONG j;

    for (j = 0; j < SIZE; j++)
        if (Memory[Index][j] != (BYTE)(Index * 50 + j))
            return FALSE;
    return TRUE;
}

static void
TestLayout(const char *Layout, BOOL Seal)
{
    SecBuffer Buffers[8];
    SecBufferDesc Desc = { SECBUFFER_VERSION, 0, Buffers };
    SECURITY_STATUS Status, Expected;
    LONG Change;
    ULONG i;

    winetest_push_context("%s %s", Seal ? "Seal" : "Sign", Layout);
    for (Change = -1; Change < (LONG)strlen(Layout); Change++)
    {
        if (!Open())
            break;
        Desc.cBuffers = Fill(Buffers, Layout);
        Status = Seal ? EncryptMessage(&Client, 0, &Desc, 0) : MakeSignature(&Client, 0, &Desc, 0);
        ok(Status == SEC_E_OK, "Status %08lx\n", Status);
        for (i = 0; i < Desc.cBuffers; i++)
        {
            if (Layout[i] != 'T')
                ok(IsPlain(i) == !(Seal && Layout[i] == 'D'), "Buffer %lu is %s\n", i, IsPlain(i) ? "plain" : "changed");
            ok(Buffers[i].cbBuffer == (Layout[i] == 'T' ? 16 : Seal && Layout[i] == 'P' ? 0 : SIZE), "Buffer %lu has %lu bytes\n",
               i, Buffers[i].cbBuffer);
        }

        Expected = SEC_E_OK;
        if (Change >= 0)
        {
            Memory[Change][1] ^= 1;
            if (Layout[Change] == 'T' && strchr(Layout, 'T') == Layout + Change)
                Expected = SEC_E_INVALID_TOKEN;
            else if (strchr("DRC", Layout[Change]))
                Expected = SEC_E_MESSAGE_ALTERED;
        }
        Status = Seal ? DecryptMessage(&Server, &Desc, 0, NULL) : VerifySignature(&Server, &Desc, 0, NULL);
        ok(Status == Expected, "Change %ld: status %08lx, expected %08lx\n", Change, Status, Expected);
        if (Change < 0)
        {
            for (i = 0; i < Desc.cBuffers; i++)
                if (Layout[i] != 'T')
                    ok(IsPlain(i), "Buffer %lu is changed\n", i);
        }
        Close();
    }
    winetest_pop_context();
}

static void
TestInvalid(void)
{
    static const char *const Layouts[] = { "D", "S", "P", "DD" };
    SecBuffer Buffers[8];
    SecBufferDesc Desc = { SECBUFFER_VERSION, 0, Buffers };
    SECURITY_STATUS Status;
    ULONG i;

    if (!Open())
        return;
    for (i = 0; i < ARRAYSIZE(Layouts); i++)
    {
        Desc.cBuffers = Fill(Buffers, Layouts[i]);
        Status = EncryptMessage(&Client, 0, &Desc, 0);
        ok(Status == SEC_E_INVALID_TOKEN, "%s: status %08lx\n", Layouts[i], Status);
        Status = MakeSignature(&Client, 0, &Desc, 0);
        ok(Status == SEC_E_INVALID_TOKEN, "%s: status %08lx\n", Layouts[i], Status);
        ok(IsPlain(0), "%s: changed\n", Layouts[i]);
    }
    Desc.cBuffers = Fill(Buffers, "TD");
    Buffers[0].cbBuffer = 15;
    Status = EncryptMessage(&Client, 0, &Desc, 0);
    ok(Status == SEC_E_INVALID_TOKEN, "Status %08lx\n", Status);
    Status = MakeSignature(&Client, 0, &Desc, 0);
    ok(Status == SEC_E_INVALID_TOKEN, "Status %08lx\n", Status);
    ok(IsPlain(1), "Changed\n");
    Close();
}

static void
TestStream(const char *Layout, ULONG Stream, ULONG Data, LONG Cut, LONG Change, SECURITY_STATUS Expected)
{
    BYTE Token[16], Text[SIZE];
    SecBuffer Message[2] = { { 16, SECBUFFER_TOKEN, Token }, { SIZE, SECBUFFER_DATA, Text } }, Buffers[8];
    SecBufferDesc MessageDesc = { SECBUFFER_VERSION, 2, Message }, Desc = { SECBUFFER_VERSION, 0, Buffers };
    SECURITY_STATUS Status;
    ULONG i, Round;

    winetest_push_context("Stream %s, cut %ld, change %ld", Layout, Cut, Change);
    if (Open())
    {
        for (Round = 0; Round < 2; Round++)
        {
            for (i = 0; i < SIZE; i++)
                Text[i] = (BYTE)(7 * i + Round);
            Status = EncryptMessage(&Client, 0, &MessageDesc, 0);
            ok(Status == SEC_E_OK, "Status %08lx\n", Status);

            Desc.cBuffers = Fill(Buffers, Layout);
            for (i = 0; i < Desc.cBuffers; i++)
            {
                if (Layout[i] != 'S')
                    continue;
                CopyMemory(Memory[i], Token, 16);
                CopyMemory(Memory[i] + 16, Text, SIZE);
                Buffers[i].cbBuffer = 16 + SIZE - (Round ? 0 : Cut);
            }
            if (!Round && Change >= 0)
                Memory[Stream][Change] ^= 1;

            Status = DecryptMessage(&Server, &Desc, 0, NULL);
            if (!Round || Expected == SEC_E_OK)
                ok(Status == Expected, "Round %lu: status %08lx, expected %08lx\n", Round, Status, Expected);
            if (Status == SEC_E_OK)
            {
                ok(Buffers[Data].pvBuffer == Memory[Stream] + 16, "Round %lu: wrong place\n", Round);
                ok(Buffers[Data].cbBuffer == SIZE, "Round %lu: %lu bytes\n", Round, Buffers[Data].cbBuffer);
                for (i = 0; i < SIZE && Memory[Stream][16 + i] == (BYTE)(7 * i + Round); i++);
                ok(i == SIZE, "Round %lu: wrong text\n", Round);
                ok(Buffers[Stream].cbBuffer == 16 + SIZE && Buffers[Stream].BufferType == SECBUFFER_STREAM,
                   "Round %lu: the stream buffer changed\n", Round);
            }
            else if (Expected != SEC_E_MESSAGE_ALTERED && Expected != SEC_E_OUT_OF_SEQUENCE)
                break;
        }
        Close();
    }
    winetest_pop_context();
}

START_TEST(MessageBuffers)
{
    static const char *const Layouts[] = { "T", "TD", "DT", "TDD", "DTD", "DDT", "TDR", "TDC", "TRD", "TCD", "TCDC", "TDP",
                                           "PDT", "TP", "TR", "TC", "TDE", "TTD" };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Layouts); i++)
    {
        TestLayout(Layouts[i], FALSE);
        TestLayout(Layouts[i], TRUE);
    }
    TestInvalid();

    TestStream("SD", 0, 1, 0, -1, SEC_E_OK);
    TestStream("DS", 1, 0, 0, -1, SEC_E_OK);
    TestStream("SDEE", 0, 1, 0, -1, SEC_E_OK);
    TestStream("SED", 0, 2, 0, -1, SEC_E_OK);
    TestStream("SPD", 0, 2, 0, -1, SEC_E_OK);
    TestStream("SDD", 0, 2, 0, -1, SEC_E_OK);
    TestStream("SSD", 1, 2, 0, -1, SEC_E_OK);
    TestStream("S", 0, 0, 0, -1, SEC_E_INVALID_TOKEN);
    TestStream("SE", 0, 0, 0, -1, SEC_E_INVALID_TOKEN);
    TestStream("STD", 0, 2, 0, -1, SEC_E_INVALID_TOKEN);
    TestStream("SD", 0, 1, 1, -1, SEC_E_MESSAGE_ALTERED);
    TestStream("SD", 0, 1, SIZE, -1, SEC_E_MESSAGE_ALTERED);
    TestStream("SD", 0, 1, SIZE + 1, -1, SEC_E_INVALID_TOKEN);
    TestStream("SD", 0, 1, SIZE + 16, -1, SEC_E_INVALID_TOKEN);
    TestStream("SD", 0, 1, 0, 0, SEC_E_INVALID_TOKEN);
    TestStream("SD", 0, 1, 0, 4, SEC_E_MESSAGE_ALTERED);
    TestStream("SD", 0, 1, 0, 12, SEC_E_OUT_OF_SEQUENCE);
    TestStream("SD", 0, 1, 0, 16, SEC_E_MESSAGE_ALTERED);
}
