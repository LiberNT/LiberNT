/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests that a program gets as a message instead of a command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

/* How long a program may take to carry the message out */
#define ANSWER_WAIT 30000

static HDDEDATA CALLBACK ConversationProc(UINT Type, UINT Format, HCONV Conversation, HSZ First, HSZ Second, HDDEDATA Data,
                                          ULONG_PTR Extra1, ULONG_PTR Extra2)
{
    return NULL;
}

static BOOL SendDdeMessage(PCWSTR Application, PCWSTR Topic, CStringW &Message)
{
    DWORD Instance = 0, Result;
    HSZ Service, Subject;
    HCONV Conversation;
    HDDEDATA Data;

    if (DdeInitializeW(&Instance, ConversationProc, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR)
        return FALSE;
    Service = DdeCreateStringHandleW(Instance, Application, CP_WINUNICODE);
    Subject = DdeCreateStringHandleW(Instance, Topic, CP_WINUNICODE);
    Conversation = DdeConnect(Instance, Service, Subject, NULL);
    if (Conversation && !Message.IsEmpty())
    {
        /* Some programs carry the message out and say that they did not, so the answer does not count */
        Data = DdeClientTransaction((LPBYTE)Message.GetBuffer(), (Message.GetLength() + 1) * sizeof(WCHAR), Conversation, NULL, 0,
                                    XTYP_EXECUTE, ANSWER_WAIT, &Result);
        Message.ReleaseBuffer();
        if (Data)
            DdeFreeDataHandle(Data);
    }
    if (Conversation)
        DdeDisconnect(Conversation);
    DdeFreeStringHandle(Instance, Service);
    DdeFreeStringHandle(Instance, Subject);
    DdeUninitialize(Instance);
    return Conversation != NULL;
}

/* A program without a name for its messages has that of its file */
BOOL CExecution::Converse(const CLASS_VERB &Verb, PCWSTR Program, PCWSTR File, BOOL Started)
{
    COMMAND_VALUES Values = GetValues(File);
    CStringW Application(Verb.Application), Message;

    if (Application.IsEmpty() && Program)
    {
        Application = PathFindFileNameW(Program);
        Application = Application.Left((INT)(PathFindExtensionW(Application) - (PCWSTR)Application));
    }
    if (Application.IsEmpty())
        return FALSE;
    Message = ExpandCommand(Started && Verb.HasStartedMessage ? Verb.StartedMessage : Verb.Message, Values);
    if (SendDdeMessage(Application, Verb.Topic.IsEmpty() ? L"System" : (PCWSTR)Verb.Topic, Message))
        return TRUE;
    if (Values.SharedItems)
        SHFreeShared(Values.SharedItems, GetCurrentProcessId());
    return FALSE;
}
