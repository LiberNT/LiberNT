/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Host unit test of the B1 policy decision (policy.c compiled natively)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Built and run on the host: cc -DSMBC_POLICY_HOST_TEST -I.. ../policy.c policy_test.c
 * One line per case; a non-zero exit when any case fails.
 */
#include <stdio.h>
#include <string.h>
#include "policy.h"

typedef struct _CASE {
    const char *Name;
    SMBC_POLICY_INPUT In;
    int Sign;
    int UseCredentials;
    int AllowGuest;
    unsigned long Deny;
} CASE;

/* the defaults: the file says signing, the policy and the server say nothing, no credentials,
 * nobody was asked */
#define BASE { 1, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_NONE }

static CASE Cases[] =
{
    { "defaults: signing required, credentials required", BASE, 1, 0, 0, SMBC_POLICY_STATUS_LOGON_FAILURE },
    { "file says no signing",                              { 0, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_NONE }, 0, 0, 0, SMBC_POLICY_STATUS_LOGON_FAILURE },

    /* credentials: from the store, the prompt or the file, always applied and never guest */
    { "stored record",                                     { 1, -1, 0, -1, 0, 1, 1, SMBC_PROMPT_NONE }, 1, 1, 0, 0 },
    { "prompt answered",                                   { 1, -1, 0, -1, 0, 1, 1, SMBC_PROMPT_ANSWERED }, 1, 1, 0, 0 },
    { "credentials beat the server guest switch",          { 1, -1, 0, -1, 1, 1, 1, SMBC_PROMPT_NONE }, 1, 1, 0, 0 },
    { "credentials with the policy allowing guest",        { 1, -1, 1, -1, 0, 1, 1, SMBC_PROMPT_ANSWERED }, 1, 1, 0, 0 },

    /* signing: the server's switch, else the policy, else the file */
    { "server switch signing off",                         { 1, -1, 0, 0, 0, 1, 1, SMBC_PROMPT_NONE }, 0, 1, 0, 0 },
    { "server switch signing on, file off",                { 0, -1, 0, 1, 0, 1, 1, SMBC_PROMPT_NONE }, 1, 1, 0, 0 },
    { "policy signing on, file off",                       { 0, 1, 0, -1, 0, 1, 1, SMBC_PROMPT_NONE }, 1, 1, 0, 0 },
    { "policy signing off, file on",                       { 1, 0, 0, -1, 0, 1, 1, SMBC_PROMPT_NONE }, 0, 1, 0, 0 },
    { "server switch beats the policy",                    { 1, 0, 0, 1, 0, 1, 1, SMBC_PROMPT_NONE }, 1, 1, 0, 0 },

    /* guest: only the server's switch, or the user's choice under a policy that allows it */
    { "no credentials, server guest on",                   { 1, -1, 0, -1, 1, 1, 0, SMBC_PROMPT_NONE }, 1, 0, 1, 0 },
    { "no credentials, policy guest, guest chosen",        { 1, -1, 1, -1, 0, 1, 0, SMBC_PROMPT_GUEST }, 1, 0, 1, 0 },
    { "no credentials, policy guest, not chosen",          { 1, -1, 1, -1, 0, 1, 0, SMBC_PROMPT_NONE }, 1, 0, 0, SMBC_POLICY_STATUS_LOGON_FAILURE },
    { "guest chosen, policy refuses",                      { 1, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_GUEST }, 1, 0, 0, SMBC_POLICY_STATUS_NETWORK_ACCESS_DENIED },
    { "server guest on, file signing off",                 { 0, -1, 0, -1, 1, 1, 0, SMBC_PROMPT_NONE }, 0, 0, 1, 0 },

    /* the prompt without an answer */
    { "prompt cancelled",                                  { 1, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_CANCELLED }, 1, 0, 0, SMBC_POLICY_STATUS_CANCELLED },
    { "prompt timed out",                                  { 1, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_TIMEOUT }, 1, 0, 0, SMBC_POLICY_STATUS_LOGON_FAILURE },
    { "nobody to ask (session 0)",                         { 1, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_NONE }, 1, 0, 0, SMBC_POLICY_STATUS_LOGON_FAILURE },
    { "cancelled prompt is cancelled even with guest on",  { 1, -1, 0, -1, 0, 1, 0, SMBC_PROMPT_CANCELLED }, 1, 0, 0, SMBC_POLICY_STATUS_CANCELLED },

    /* NTLMv2 is the only dialect: the switch cannot turn it off */
    { "NtlmV2Only=0 still NTLMv2",                         { 1, -1, 0, -1, 0, 0, 1, SMBC_PROMPT_NONE }, 1, 1, 0, 0 },
};

int main(void)
{
    SMBC_POLICY_DECISION Out;
    size_t i;
    int Failed = 0, Rc;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        memset(&Out, 0xEE, sizeof(Out));
        Rc = SmbcPolicyDecide(&Cases[i].In, &Out);
        if (Rc != 0 || Out.Sign != Cases[i].Sign || Out.UseNtlmV2 != 1 ||
            Out.UseCredentials != Cases[i].UseCredentials || Out.AllowGuest != Cases[i].AllowGuest ||
            Out.Deny != Cases[i].Deny)
        {
            Failed++;
            printf("FAIL %-46s rc %d sign %d v2 %d creds %d guest %d deny %08lX (want %d - %d %d %08lX)\n",
                   Cases[i].Name, Rc, Out.Sign, Out.UseNtlmV2, Out.UseCredentials, Out.AllowGuest, Out.Deny,
                   Cases[i].Sign, Cases[i].UseCredentials, Cases[i].AllowGuest, Cases[i].Deny);
        }
        else
            printf("ok   %-46s sign %d creds %d guest %d deny %08lX\n", Cases[i].Name, Out.Sign,
                   Out.UseCredentials, Out.AllowGuest, Out.Deny);
    }

    /* inconsistent inputs are refused, not decided */
    Rc = SmbcPolicyDecide(NULL, &Out);
    if (Rc != -1) { Failed++; printf("FAIL null input accepted\n"); } else printf("ok   null input refused\n");
    Cases[0].In.PromptResult = SMBC_PROMPT_GUEST + 1;
    Rc = SmbcPolicyDecide(&Cases[0].In, &Out);
    if (Rc != -1) { Failed++; printf("FAIL prompt result out of range accepted\n"); } else printf("ok   prompt result out of range refused\n");
    Cases[0].In.PromptResult = SMBC_PROMPT_ANSWERED;
    Rc = SmbcPolicyDecide(&Cases[0].In, &Out);
    if (Rc != -1) { Failed++; printf("FAIL answered prompt without credentials accepted\n"); } else printf("ok   answered prompt without credentials refused\n");
    Cases[0].In.PromptResult = SMBC_PROMPT_GUEST;
    Cases[0].In.HaveCredentials = 1;
    Rc = SmbcPolicyDecide(&Cases[0].In, &Out);
    if (Rc != -1) { Failed++; printf("FAIL guest choice with credentials accepted\n"); } else printf("ok   guest choice with credentials refused\n");
    Cases[0].In.PromptResult = SMBC_PROMPT_NONE;
    Rc = SmbcPolicyDecide(&Cases[0].In, NULL);
    if (Rc != -1) { Failed++; printf("FAIL null output accepted\n"); } else printf("ok   null output refused\n");

    printf("%s: %d failures, %d cases\n", Failed ? "FAIL" : "PASS", Failed, (int)(sizeof(Cases) / sizeof(Cases[0])) + 5);
    return Failed ? 1 : 0;
}
