#include <stdint.h>

static uint64_t AlphaUdivmod64(uint64_t Num, uint64_t Den, uint64_t *Rem)
{
    uint64_t Quot = 0, R = 0;
    int Bit;
    if (Den == 0)
    {
        if (Rem) *Rem = 0;
        return 0;
    }
    for (Bit = 63; Bit >= 0; --Bit)
    {
        R = (R << 1) | ((Num >> Bit) & 1ULL);
        if (R >= Den)
        {
            R -= Den;
            Quot |= (1ULL << Bit);
        }
    }
    if (Rem) *Rem = R;
    return Quot;
}

uint64_t _OtsDivide64Unsigned(uint64_t Num, uint64_t Den)
{
    return AlphaUdivmod64(Num, Den, (uint64_t *)0);
}

uint64_t _OtsRemainder64Unsigned(uint64_t Num, uint64_t Den)
{
    uint64_t Rem = 0;
    AlphaUdivmod64(Num, Den, &Rem);
    return Rem;
}

int64_t _OtsDivide64(int64_t Num, int64_t Den)
{
    int Neg = (Num < 0) ^ (Den < 0);
    uint64_t UNum = (Num < 0) ? (0ULL - (uint64_t)Num) : (uint64_t)Num;
    uint64_t UDen = (Den < 0) ? (0ULL - (uint64_t)Den) : (uint64_t)Den;
    uint64_t Q = AlphaUdivmod64(UNum, UDen, (uint64_t *)0);
    return Neg ? (int64_t)(0ULL - Q) : (int64_t)Q;
}

int64_t _OtsRemainder64(int64_t Num, int64_t Den)
{
    uint64_t UNum = (Num < 0) ? (0ULL - (uint64_t)Num) : (uint64_t)Num;
    uint64_t UDen = (Den < 0) ? (0ULL - (uint64_t)Den) : (uint64_t)Den;
    uint64_t R = 0;
    AlphaUdivmod64(UNum, UDen, &R);
    return (Num < 0) ? (int64_t)(0ULL - R) : (int64_t)R;
}

uint32_t _OtsDivide32Unsigned(uint32_t Num, uint32_t Den)
{
    return (uint32_t)AlphaUdivmod64((uint64_t)Num, (uint64_t)Den, (uint64_t *)0);
}

uint32_t _OtsRemainder32Unsigned(uint32_t Num, uint32_t Den)
{
    uint64_t Rem = 0;
    AlphaUdivmod64((uint64_t)Num, (uint64_t)Den, &Rem);
    return (uint32_t)Rem;
}

int32_t _OtsDivide32(int32_t Num, int32_t Den)
{
    return (int32_t)_OtsDivide64((int64_t)Num, (int64_t)Den);
}

int32_t _OtsRemainder32(int32_t Num, int32_t Den)
{
    return (int32_t)_OtsRemainder64((int64_t)Num, (int64_t)Den);
}

float rintf(float x)
{
    return (float)(int64_t)(x >= 0.0f ? (x + 0.5f) : (x - 0.5f));
}

long lrint(double x)
{
    return (long)(x >= 0.0 ? (x + 0.5) : (x - 0.5));
}

long lrintf(float x)
{
    return (long)(x >= 0.0f ? (x + 0.5f) : (x - 0.5f));
}
