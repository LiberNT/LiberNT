/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Host unit test of the credential record and the prompt answer codecs (creds.c
 *              compiled natively with SMBC_CREDS_HOST_TEST)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Built and run on the host: cc -DSMBC_CREDS_HOST_TEST -I.. ../creds.c creds_test.c
 * One line per check; a non-zero exit when any check fails.
 */
#include <stdio.h>
#include <string.h>
#include "creds.h"

static int Failures = 0;

#define CHECK(Condition, Name) \
    do { if (Condition) printf("ok   %s\n", Name); else { Failures++; printf("FAIL %s\n", Name); } } while (0)

int main(void)
{
    SMBC_CRED_RECORD In, Out;
    SMBC_CRED_ANSWER A, B;
    unsigned char Buf[1024], Buf2[1024];
    char Key[SMBC_CRED_MAX_SERVER + 1];
    size_t N, M;

    /* ---- the record ---- */
    memset(&In, 0, sizeof(In));
    strcpy(In.Server, "192.0.2.10");
    strcpy(In.User, "user1");
    strcpy(In.Domain, "WORKGROUP");
    memcpy(In.Password, "p\0w", 3);          /* the password is a byte string: a NUL is carried */
    In.PasswordLength = 3;
    In.Flags = SMBC_CRED_FLAG_REMEMBER;
    In.Failures = 2;
    In.LastFailureTime = 0x0102030405060708ULL;

    N = SmbcCredEncode(&In, Buf, sizeof(Buf));
    CHECK(N == SMBC_CRED_HEADER_SIZE + 10 + 5 + 9 + 3, "record: encoded size is header plus the four fields");
    CHECK(Buf[0] == 'S' && Buf[1] == 'M' && Buf[2] == 'B' && Buf[3] == 'C', "record: magic");
    CHECK(Buf[4] == SMBC_CRED_VERSION && Buf[5] == 0 && Buf[6] == 0 && Buf[7] == 0, "record: version, little endian");
    CHECK(Buf[8] == 0x01 && Buf[12] == 0x02 && Buf[16] == 0x08 && Buf[17] == 0x07 && Buf[23] == 0x01, "record: flags, failures, last failure time laid out");
    CHECK(Buf[24] == 10 && Buf[26] == 5 && Buf[28] == 9 && Buf[30] == 3, "record: the four lengths");
    CHECK(SmbcCredDecode(Buf, N, &Out) == 1, "record: decodes");
    CHECK(strcmp(Out.Server, "192.0.2.10") == 0 && strcmp(Out.User, "user1") == 0 &&
          strcmp(Out.Domain, "WORKGROUP") == 0 && Out.PasswordLength == 3 &&
          memcmp(Out.Password, "p\0w", 3) == 0 && Out.Password[3] == 0 &&
          Out.Flags == SMBC_CRED_FLAG_REMEMBER && Out.Failures == 2 &&
          Out.LastFailureTime == 0x0102030405060708ULL, "record: every field survives the round trip");

    CHECK(SmbcCredEncode(&In, Buf2, N - 1) == 0, "record: a buffer one byte short is refused");
    CHECK(SmbcCredEncode(&In, Buf2, N) == N && memcmp(Buf, Buf2, N) == 0, "record: the exact buffer, identical bytes");
    memset(&Out, 0x5A, sizeof(Out));
    CHECK(SmbcCredDecode(Buf, N - 1, &Out) == 0 && Out.Server[0] == 0 && Out.PasswordLength == 0, "record: a truncated encoding is refused and the record zeroed");
    CHECK(SmbcCredDecode(Buf, SMBC_CRED_HEADER_SIZE - 1, &Out) == 0, "record: less than a header is refused");
    CHECK(SmbcCredDecode(NULL, N, &Out) == 0, "record: no bytes refused");
    Buf[1] = 'X';
    CHECK(SmbcCredDecode(Buf, N, &Out) == 0, "record: a bad magic is refused");
    Buf[1] = 'M';
    Buf[4] = SMBC_CRED_VERSION + 1;
    CHECK(SmbcCredDecode(Buf, N, &Out) == 0, "record: another version is refused");
    Buf[4] = SMBC_CRED_VERSION;
    Buf[30] = 4;
    CHECK(SmbcCredDecode(Buf, N, &Out) == 0, "record: a length that does not add up is refused");
    Buf[30] = 3;
    Buf[SMBC_CRED_HEADER_SIZE + 10 + 2] = 0;
    CHECK(SmbcCredDecode(Buf, N, &Out) == 0, "record: a terminator inside a name is refused");
    Buf[SMBC_CRED_HEADER_SIZE + 10 + 2] = 'b';
    CHECK(SmbcCredDecode(Buf, N, &Out) == 1, "record: restored, decodes again");

    memset(In.User, 'u', sizeof(In.User));
    CHECK(SmbcCredEncodedSize(&In) == 0 && SmbcCredEncode(&In, Buf2, sizeof(Buf2)) == 0, "record: an unterminated name does not fit");
    In.User[SMBC_CRED_MAX_USER] = 0;
    CHECK(SmbcCredEncodedSize(&In) == SMBC_CRED_HEADER_SIZE + 10 + SMBC_CRED_MAX_USER + 9 + 3, "record: the longest name fits");
    In.User[SMBC_CRED_MAX_USER] = 'u';
    CHECK(SmbcCredEncodedSize(&In) == 0, "record: one byte over the longest name does not fit");
    memset(In.User, 0, sizeof(In.User));
    In.PasswordLength = SMBC_CRED_MAX_PASSWORD + 1;
    CHECK(SmbcCredEncodedSize(&In) == 0, "record: a password over the limit does not fit");
    In.PasswordLength = 0;
    N = SmbcCredEncode(&In, Buf, sizeof(Buf));
    CHECK(N == SMBC_CRED_HEADER_SIZE + 10 + 9 && SmbcCredDecode(Buf, N, &Out) == 1 && Out.PasswordLength == 0,
          "record: an empty password round trips");

    /* ---- the key name ---- */
    CHECK(SmbcCredKeyName("\\\\192.0.2.10", Key, sizeof(Key)) == 10 && strcmp(Key, "192.0.2.10") == 0, "key: leading separators dropped");
    CHECK(SmbcCredKeyName("Server", Key, sizeof(Key)) == 6 && strcmp(Key, "SERVER") == 0, "key: upper case");
    CHECK(SmbcCredKeyName("\\\\srv\\public", Key, sizeof(Key)) == 3 && strcmp(Key, "SRV") == 0, "key: stops at a separator");
    CHECK(SmbcCredKeyName("\\\\", Key, sizeof(Key)) == 0, "key: no name, no key");
    CHECK(SmbcCredKeyName("abcdefgh", Key, 5) == 0, "key: a buffer too small is refused");

    /* ---- the quarantine ---- */
    In.Failures = 1;
    In.LastFailureTime = 1000;
    CHECK(SmbcCredQuarantined(&In, 1000) == 1, "quarantine: at the failure, held");
    CHECK(SmbcCredQuarantined(&In, 1000 + SMBC_CRED_QUARANTINE_100NS - 1) == 1, "quarantine: the last tick, held");
    CHECK(SmbcCredQuarantined(&In, 1000 + SMBC_CRED_QUARANTINE_100NS) == 0, "quarantine: expired");
    CHECK(SmbcCredQuarantined(&In, 999) == 1, "quarantine: a clock that went backwards keeps it");
    In.Failures = 0;
    CHECK(SmbcCredQuarantined(&In, 1000) == 0, "quarantine: a clean record is never held");

    /* ---- the prompt's answer ---- */
    memset(&A, 0, sizeof(A));
    A.Result = SMBC_CRED_ANSWER_ANSWERED;
    A.Remember = 1;
    strcpy(A.User, "u");
    strcpy(A.Domain, "d");
    memcpy(A.Password, "pw", 2);
    A.PasswordLength = 2;
    N = SmbcCredAnswerEncode(&A, Buf, sizeof(Buf));
    CHECK(N == SMBC_CRED_ANSWER_SIZE + 1 + 1 + 2, "answer: size is header plus the three strings");
    CHECK(SmbcCredAnswerDecode(Buf, N, &B) == 1 && B.Result == SMBC_CRED_ANSWER_ANSWERED && B.Remember == 1 &&
          strcmp(B.User, "u") == 0 && strcmp(B.Domain, "d") == 0 && B.PasswordLength == 2 &&
          memcmp(B.Password, "pw", 2) == 0, "answer: round trip");
    CHECK(SmbcCredAnswerDecode(Buf, N - 1, &B) == 0, "answer: truncated refused");
    M = SmbcCredAnswerEncode(&A, Buf2, N - 1);
    CHECK(M == 0, "answer: a buffer one byte short is refused");
    Buf[0] = 0;
    CHECK(SmbcCredAnswerDecode(Buf, N, &B) == 0, "answer: a bad magic is refused");
    A.Result = SMBC_CRED_ANSWER_CANCELLED;
    N = SmbcCredAnswerEncode(&A, Buf, sizeof(Buf));
    CHECK(N == SMBC_CRED_ANSWER_SIZE && SmbcCredAnswerDecode(Buf, N, &B) == 1 && B.Result == SMBC_CRED_ANSWER_CANCELLED &&
          B.User[0] == 0 && B.PasswordLength == 0, "answer: cancelled carries nothing");
    A.Result = SMBC_CRED_ANSWER_GUEST;
    A.Remember = 0;
    N = SmbcCredAnswerEncode(&A, Buf, sizeof(Buf));
    CHECK(N == SMBC_CRED_ANSWER_SIZE && SmbcCredAnswerDecode(Buf, N, &B) == 1 && B.Result == SMBC_CRED_ANSWER_GUEST,
          "answer: guest carries nothing");
    A.Result = SMBC_CRED_ANSWER_GUEST + 1;
    CHECK(SmbcCredAnswerEncode(&A, Buf, sizeof(Buf)) == 0, "answer: an unknown result is refused");
    A.Result = SMBC_CRED_ANSWER_ANSWERED;
    A.PasswordLength = SMBC_CRED_MAX_PASSWORD + 1;
    CHECK(SmbcCredAnswerEncode(&A, Buf, sizeof(Buf)) == 0, "answer: a password over the limit is refused");
    A.PasswordLength = 2;
    Buf[4] = SMBC_CRED_ANSWER_GUEST + 1;
    CHECK(SmbcCredAnswerDecode(Buf, SMBC_CRED_ANSWER_SIZE, &B) == 0, "answer: an unknown result on the wire is refused");

    /* ---- the prompt's share of a connect: the budget left less the logon's reserve ---- */
    CHECK(SMBC_CRED_LOGON_RESERVE_MS == 30000, "prompt wait: the logon's reserve is the command budget");
    CHECK(SmbcCredPromptWait(95000, 0) == 65000, "prompt wait: the whole budget less the reserve (60 s of prompt and the slack)");
    CHECK(SmbcCredPromptWait(95000, 45000) == 20000, "prompt wait: what a refused logon spent comes off the prompt, not off the reserve");
    CHECK(SmbcCredPromptWait(95000, 64000) == 15500, "prompt wait: at the reserve's edge the rest is split in half");
    CHECK(SmbcCredPromptWait(95000, 63999) == 1001, "prompt wait: one millisecond before the edge keeps the reserve");
    CHECK(SmbcCredPromptWait(95000, 95000) == 0 && SmbcCredPromptWait(95000, 96000) == 0, "prompt wait: nothing left is nothing, also past the budget");
    CHECK(SmbcCredPromptWait(30000, 0) == 15000, "prompt wait: a budget that cannot hold the reserve is split in half");

    printf("%s: %d failures\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures ? 1 : 0;
}
