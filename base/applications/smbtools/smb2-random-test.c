/*
 * PROJECT:     LiberNT SMB Share
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that every smb2_init_context() gets a client challenge of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * smb2-random-test [COUNT]
 *
 * Creates COUNT contexts (default 10000), reads each one's client_challenge and
 * client_guid and reports how many challenges are distinct, how many are all
 * zero, and how evenly the 256 byte values are spread over them. The exit code
 * is 0 only when every challenge is distinct and none is all zero.
 *
 * The fields are read through include/libsmb2-private.h because that is the
 * only way to reach them: the challenge is filled inside smb2_init_context()
 * by smb2_random_bytes(), which smb2.dll does not export (smb2.spec does not
 * list it), so no program can ask the DLL for random bytes on its own, and the
 * challenge never leaves the library before the first NTLMSSP message.
 *
 * struct smb2_context is the library's private header, not an ABI: its layout
 * follows the header and the defines it was compiled with, and it changes
 * without notice. This program therefore builds with the library's own
 * compat.h and _WINDOWS define, and it is valid only against a smb2.dll built
 * from the same tree in the same build: against any other DLL the offsets can
 * be wrong and the numbers mean nothing.
 */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "compat.h"
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include "libsmb2-private.h"

#define CHALLENGE_SIZE sizeof(((struct smb2_context *)0)->client_challenge)
#define GUID_SIZE sizeof(((struct smb2_context *)0)->client_guid)
#define DEFAULT_COUNT 10000
#define MAX_COUNT 10000000L

static size_t record_width;

static int compare_records(const void *a, const void *b)
{
    return memcmp(a, b, record_width);
}

/* Sorts the COUNT records of record_width bytes and counts the distinct and the all-zero ones. */
static void count_records(unsigned char *records, long count, size_t *distinct, size_t *zero)
{
    size_t d = 0, z = 0;
    long i;
    size_t k;
    qsort(records, (size_t)count, record_width, compare_records);
    for (i = 0; i < count; i++) {
        unsigned char *record = records + (size_t)i * record_width;
        int all_zero = 1;
        for (k = 0; k < record_width; k++) {
            if (record[k]) {
                all_zero = 0;
                break;
            }
        }
        if (all_zero) z++;
        if (i == 0 || memcmp(record, record - record_width, record_width) != 0) d++;
    }
    *distinct = d;
    *zero = z;
}

int main(int argc, char **argv)
{
    long count = DEFAULT_COUNT, i;
    size_t k, frequency[256] = {0}, least, most;
    size_t distinct = 0, zero = 0, guid_distinct = 0, guid_zero = 0;
    unsigned char *challenges, *guids;
    struct smb2_context *ctx;
    int ok;

    if (argc > 1) {
        char *end;
        count = strtol(argv[1], &end, 10);
        if (*argv[1] == '\0' || *end != '\0' || count < 1 || count > MAX_COUNT) {
            fprintf(stderr, "usage: %s [count, 1..%ld]\n", argv[0], MAX_COUNT);
            return 2;
        }
    }
    challenges = malloc((size_t)count * CHALLENGE_SIZE);
    guids = malloc((size_t)count * GUID_SIZE);
    if (!challenges || !guids) {
        fputs("Out of memory.\n", stderr);
        return 2;
    }

    for (i = 0; i < count; i++) {
        ctx = smb2_init_context();
        if (!ctx) {
            fprintf(stderr, "smb2_init_context() failed on context %ld.\n", i);
            return 2;
        }
        memcpy(challenges + (size_t)i * CHALLENGE_SIZE, ctx->client_challenge, CHALLENGE_SIZE);
        memcpy(guids + (size_t)i * GUID_SIZE, ctx->client_guid, GUID_SIZE);
        smb2_destroy_context(ctx);
    }

    for (i = 0; i < count; i++)
        for (k = 0; k < CHALLENGE_SIZE; k++)
            frequency[challenges[(size_t)i * CHALLENGE_SIZE + k]]++;
    least = most = frequency[0];
    for (k = 1; k < 256; k++) {
        if (frequency[k] < least) least = frequency[k];
        if (frequency[k] > most) most = frequency[k];
    }
    record_width = CHALLENGE_SIZE;
    count_records(challenges, count, &distinct, &zero);
    record_width = GUID_SIZE;
    count_records(guids, count, &guid_distinct, &guid_zero);

    printf("contexts: %ld\n", count);
    printf("challenge size: %lu bytes\n", (unsigned long)CHALLENGE_SIZE);
    printf("distinct challenges: %lu of %ld\n", (unsigned long)distinct, count);
    printf("all-zero challenges: %lu\n", (unsigned long)zero);
    printf("challenge byte frequency over %ld bytes: least %lu, most %lu, spread %ld\n",
           count * (long)CHALLENGE_SIZE, (unsigned long)least, (unsigned long)most,
           (long)(most - least));
    printf("client guid (for information): distinct %lu of %ld, all-zero %lu\n",
           (unsigned long)guid_distinct, count, (unsigned long)guid_zero);
    ok = distinct == (size_t)count && zero == 0;
    printf("%s\n", ok ? "PASS" : "FAIL");
    free(challenges);
    free(guids);
    return ok ? 0 : 1;
}
