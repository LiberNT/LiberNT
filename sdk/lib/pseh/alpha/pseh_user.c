#include <reactos/alpha/pseh.h>

static AlphaPsehRegistration * volatile AlphaUserPsehHead;

static AlphaPsehRegistration * volatile *AlphaPsehHeadSlot(void)
{
    register uintptr_t Teb __asm__("$0");
    __asm__ __volatile__("call_pal 0x9e" : "=r"(Teb));
    if (Teb >= 0x10000ULL && Teb < (1ULL << 42) && !(Teb & 15ULL))
        return (AlphaPsehRegistration * volatile *)Teb;
    return &AlphaUserPsehHead;
}

int AlphaPsehPush(AlphaPsehRegistration *Reg)
{
    AlphaPsehRegistration * volatile *Slot;
    AlphaPsehRegistration *Prev;
    if (!Reg) return 0;
    Slot = AlphaPsehHeadSlot();
    Prev = *Slot;
    if (Prev == (AlphaPsehRegistration *)(uintptr_t)-1)
        Prev = 0;
    Reg->Previous = Prev;
    Reg->Active = 1;
    *Slot = Reg;
    return 1;
}

void AlphaPsehPop(AlphaPsehRegistration *Reg)
{
    AlphaPsehRegistration * volatile *Slot;
    if (!Reg) return;
    Slot = AlphaPsehHeadSlot();
    if (*Slot == Reg)
        *Slot = Reg->Previous;
    Reg->Active = 0;
}

void AlphaPsehFinish(AlphaPsehRegistration *Reg, int Abnormal)
{
    AlphaPsehRegistration * volatile *Slot;
    if (!Reg || !Reg->Active) return;
    Slot = AlphaPsehHeadSlot();
    if (*Slot == Reg)
        *Slot = Reg->Previous;
    Reg->Active = 0;
    if (!Reg->Target && Reg->Callback)
    {
        ((AlphaPsehFilter)Reg->Callback)(0, Abnormal ? 1 : 2);
    }
}
