/*
 * PROJECT:     LiberNT SMB client prompt helper
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Asks the user for the account of an SMB server and hands the answer to the
 *              smbc engine over a pipe (the engine runs as SYSTEM without a desktop)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine starts this program in the caller's session (creds.c: WTSQueryUserToken and
 * CreateProcessAsUser, winsta0\default) as:
 *     smbcred --pipe \\.\pipe\smbc-cred-<pid>-<n> --server <server> [--test <answer file>]
 * and reads one SMBC_CRED_ANSWER (creds.h) from the pipe. The dialog is what the tree's credui
 * offers: CredUIPromptForCredentialsW with the save box (CredUI_FLAGS_SHOW_SAVE_CHECK_BOX), which is
 * the "remember me" of this round (CredUIPromptForWindowsCredentialsW is a stub on this tree).
 *
 * The test mode answers from a file instead of the dialog, so a proof boot needs no click: three
 * lines in UTF-8, the user name, the password, and one of remember | session | guest | cancel.
 * Without --pipe the program only prints what it would answer (a self-test of the file).
 */
#include <windows.h>
#include <wincred.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "creds.h"

static int
WriteAnswer(PCWSTR PipeName, const SMBC_CRED_ANSWER *Answer)
{
    unsigned char Message[SMBC_CRED_ANSWER_SIZE + SMBC_CRED_MAX_USER + SMBC_CRED_MAX_DOMAIN + SMBC_CRED_MAX_PASSWORD];
    HANDLE Pipe = INVALID_HANDLE_VALUE;
    DWORD Written, Error;
    size_t Size;
    int Try;

    Size = SmbcCredAnswerEncode(Answer, Message, sizeof(Message));
    if (Size == 0)
    {
        fprintf(stderr, "smbcred: the answer does not fit\n");
        return 1;
    }
    for (Try = 0; Try < 20; Try++)
    {
        Pipe = CreateFileW(PipeName, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (Pipe != INVALID_HANDLE_VALUE)
            break;
        Error = GetLastError();
        if (Error != ERROR_PIPE_BUSY)
            break;
        Sleep(50);
    }
    if (Pipe == INVALID_HANDLE_VALUE)
    {
        fprintf(stderr, "smbcred: cannot open %S, error %lu\n", PipeName, GetLastError());
        return 1;
    }
    if (!WriteFile(Pipe, Message, (DWORD)Size, &Written, NULL) || Written != Size)
    {
        fprintf(stderr, "smbcred: cannot write the answer, error %lu\n", GetLastError());
        CloseHandle(Pipe);
        RtlZeroMemory(Message, sizeof(Message));
        return 1;
    }
    CloseHandle(Pipe);
    RtlZeroMemory(Message, sizeof(Message));
    return 0;
}

/* a line of the answer file: the end of line dropped, at most Size - 1 characters */
static BOOL
ReadLine(FILE *File, char *Text, size_t Size)
{
    size_t Length;

    if (fgets(Text, (int)Size, File) == NULL)
        return FALSE;
    Length = strlen(Text);
    while (Length > 0 && (Text[Length - 1] == '\r' || Text[Length - 1] == '\n'))
        Text[--Length] = 0;
    return TRUE;
}

/* the test mode: the answer from the file; a missing file is a cancelled prompt */
static VOID
AnswerFromFile(PCWSTR Path, SMBC_CRED_ANSWER *Answer)
{
    FILE *File;
    char Choice[32];

    RtlZeroMemory(Answer, sizeof(*Answer));
    Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
    File = _wfopen(Path, L"rb");
    if (File == NULL)
    {
        fprintf(stderr, "smbcred: no answer file %S: cancelled\n", Path);
        return;
    }
    if (!ReadLine(File, Answer->User, sizeof(Answer->User)) ||
        !ReadLine(File, (char *)Answer->Password, sizeof(Answer->Password)))
    {
        fclose(File);
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
        return;
    }
    Answer->PasswordLength = (unsigned long)strlen((const char *)Answer->Password);
    Choice[0] = 0;
    ReadLine(File, Choice, sizeof(Choice));
    fclose(File);
    if (strcmp(Choice, "guest") == 0)
    {
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_GUEST;
        return;
    }
    if (strcmp(Choice, "cancel") == 0)
    {
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
        return;
    }
    Answer->Result = SMBC_CRED_ANSWER_ANSWERED;
    Answer->Remember = strcmp(Choice, "remember") == 0;
}

/* the dialog of the tree's credui: the user name, the password, the "remember me" box */
static VOID
AnswerFromDialog(PCWSTR Server, SMBC_CRED_ANSWER *Answer)
{
    CREDUI_INFOW Info;
    WCHAR User[CREDUI_MAX_USERNAME_LENGTH + 1], Password[CREDUI_MAX_PASSWORD_LENGTH + 1], Target[CREDUI_MAX_DOMAIN_TARGET_LENGTH + 1];
    BOOL Save = FALSE;
    DWORD Rc;
    int Length;

    RtlZeroMemory(Answer, sizeof(*Answer));
    Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.pszCaptionText = L"LiberNT SMB client";
    _snwprintf(Target, ARRAYSIZE(Target) - 1, L"\\\\%s", Server);
    Target[ARRAYSIZE(Target) - 1] = 0;
    Info.pszMessageText = Target;
    User[0] = 0;
    Password[0] = 0;
    Rc = CredUIPromptForCredentialsW(&Info, Target, NULL, 0, User, ARRAYSIZE(User) - 1, Password,
                                     ARRAYSIZE(Password) - 1, &Save,
                                     CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX | CREDUI_FLAGS_DO_NOT_PERSIST);
    RtlZeroMemory(&Info, sizeof(Info));
    if (Rc != ERROR_SUCCESS)
    {
        fprintf(stderr, "smbcred: the credentials dialog ended with %lu\n", Rc);
        return;
    }
    Length = WideCharToMultiByte(CP_UTF8, 0, User, -1, Answer->User, sizeof(Answer->User) - 1, NULL, NULL);
    if (Length <= 0 || Answer->User[0] == 0)
    {
        RtlZeroMemory(Password, sizeof(Password));
        RtlZeroMemory(Answer, sizeof(*Answer));
        Answer->Result = SMBC_CRED_ANSWER_CANCELLED;
        return;
    }
    Length = WideCharToMultiByte(CP_UTF8, 0, Password, -1, (char *)Answer->Password, sizeof(Answer->Password) - 1, NULL, NULL);
    RtlZeroMemory(Password, sizeof(Password));
    Answer->PasswordLength = Length > 0 ? (unsigned long)Length - 1 : 0;
    Answer->Remember = Save;
    Answer->Result = SMBC_CRED_ANSWER_ANSWERED;
}

static VOID
PrintAnswer(const SMBC_CRED_ANSWER *Answer)
{
    switch (Answer->Result)
    {
    case SMBC_CRED_ANSWER_ANSWERED:
        printf("smbcred: would answer %s as %s%s%s\n", Answer->Remember ? "remember" : "session", Answer->User,
               Answer->Domain[0] ? "@" : "", Answer->Domain);
        break;
    case SMBC_CRED_ANSWER_GUEST:
        printf("smbcred: would answer guest\n");
        break;
    default:
        printf("smbcred: would answer cancelled\n");
        break;
    }
}

int main(int argc, char **argv)
{
    LPWSTR *Args;
    SMBC_CRED_ANSWER Answer;
    PCWSTR PipeName = NULL, Server = NULL, AnswerFile = NULL;
    WCHAR ServerBuffer[SMBC_CRED_MAX_SERVER + 1];
    int Count, i, Rc;

    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    Args = CommandLineToArgvW(GetCommandLineW(), &Count);
    for (i = 1; Args != NULL && i + 1 < Count; i++)
    {
        if (wcscmp(Args[i], L"--pipe") == 0)
            PipeName = Args[++i];
        else if (wcscmp(Args[i], L"--server") == 0)
            Server = Args[++i];
        else if (wcscmp(Args[i], L"--test") == 0)
            AnswerFile = Args[++i];
    }
    if (Server == NULL)
    {
        Server = ServerBuffer;
        ServerBuffer[0] = 0;
    }
    RtlZeroMemory(&Answer, sizeof(Answer));
    if (PipeName == NULL)
    {
        if (AnswerFile == NULL)
        {
            printf("smbcred: usage: --pipe \\\\.\\pipe\\<name> --server <server> [--test <answer file>]\n"
                   "           --test <answer file>  (prints the answer the file gives)\n");
            return 2;
        }
        AnswerFromFile(AnswerFile, &Answer);
        PrintAnswer(&Answer);
        RtlZeroMemory(&Answer, sizeof(Answer));
        return 0;
    }
    if (AnswerFile != NULL)
        AnswerFromFile(AnswerFile, &Answer);
    else
        AnswerFromDialog(Server, &Answer);
    Rc = WriteAnswer(PipeName, &Answer);
    RtlZeroMemory(&Answer, sizeof(Answer));
    return Rc;
}
