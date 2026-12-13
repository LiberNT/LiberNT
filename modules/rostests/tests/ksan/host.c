#include <assert.h>
#include <stdio.h>
#include "watch.h"

static _Alignas(32768) KSAN_BYTE Storage[KSAN_BANK_BYTES * 3];
static KSAN_BYTE First[KSAN_BANK_BYTES / 8], Second[KSAN_BANK_BYTES / 8];
static KSAN_BYTE *Banks[] = {First, Second, 0};
static unsigned Reports, Reads, Writes;
static KSAN_ADDRESS Bad;
static KSAN_BYTE Kind;

extern int ProbeRead(const int *Address);
extern void ProbeWrite(int *Address, int Value);
extern void ProbeCopy(void *Target, const void *Source, KSAN_SIZE Size);

void
KsanAddressAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller)
{
    (void)Write;
    assert(Caller);
    KSAN_BYTE Result = KasanFindInvalid(Address, Size, &Bad);
    if (Result)
    {
        ++Reports;
        Kind = Result;
    }
}

void
KsanRaceAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller)
{
    assert(Address && Size && Caller);
    if (Write & 1)
        ++Writes;
    else
        ++Reads;
}

int main(void)
{
    KSAN_ADDRESS Base = (KSAN_ADDRESS)Storage;
    KasanPools[0] = (KSAN_POOL){Base, sizeof(Storage), Banks};
    KasanSetShadow(Base, 9, 32, KSAN_REDZONE);
    ProbeWrite((int *)Storage, 42);
    assert(ProbeRead((const int *)Storage) == 42 && Reports == 0);
    ProbeRead((const int *)(Storage + 8));
    assert(Reports == 1 && Kind == 1 && Bad == Base + 9);
    KasanSetShadow(Base, 0, 32, KSAN_FREED);
    ProbeRead((const int *)Storage);
    assert(Reports == 2 && Kind == KSAN_FREED && Bad == Base);
    KasanSetShadow(Base, 24, 32, KSAN_REDZONE);
    ProbeCopy(Storage + 32, Storage, 24);
    assert(Reports == 2);
    ProbeCopy(Storage + 64, Storage, 25);
    assert(Reports == 3 && Bad == Base + 24);
    assert(Reads > 0 && Writes > 0);

    KasanSetShadow(Base + KSAN_BANK_BYTES - 8, 11, 24, KSAN_REDZONE);
    assert(KasanFindInvalid(Base + KSAN_BANK_BYTES - 2, 5, &Bad) == 0);
    assert(KasanFindInvalid(Base + KSAN_BANK_BYTES - 2, 6, &Bad) == 3);
    assert(Bad == Base + KSAN_BANK_BYTES + 3);
    assert(!KasanFindInvalid(Base + 2 * KSAN_BANK_BYTES, KSAN_BANK_BYTES, &Bad));
    assert(!KasanFindInvalid(Base, 0, &Bad));
    assert(KasanFindInvalid((KSAN_ADDRESS)-2, 4, &Bad) == KSAN_REDZONE);

    KCSAN_WATCH Watch = {0};
    KCSAN_ACCESS Writer = {Base, 8, 10, 0, 1};
    KCSAN_ACCESS Reader = {Base + 7, 2, 20, 1, 0}, Other;
    unsigned long long Armed = KcsanArm(&Watch, 0, &Writer);
    assert(Armed && KcsanMatch(&Watch, Armed, &Reader, &Other));
    assert(Other.Caller == Writer.Caller && Other.Write);
    assert(!KcsanMatch(&Watch, Armed, &Reader, &Other));
    Watch.Sequence = Armed + 2;
    Armed = KcsanArm(&Watch, Watch.Sequence, &Writer);
    Reader.Cpu = Writer.Cpu;
    assert(!KcsanMatch(&Watch, Armed, &Reader, &Other));
    Reader.Cpu = 1;
    Reader.Address = Base + 8;
    assert(!KcsanMatch(&Watch, Armed, &Reader, &Other));
    Watch.Sequence = Armed + 2;
    Writer.Write = 0;
    Reader.Address = Base;
    Armed = KcsanArm(&Watch, Watch.Sequence, &Writer);
    assert(!KcsanMatch(&Watch, Armed, &Reader, &Other));
    puts("PASS: instrumented loads, stores and copies, pool boundaries, free/reuse, and watchpoint matching");
    return 0;
}
