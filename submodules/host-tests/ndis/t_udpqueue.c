#include <stdint.h>
#include <stdio.h>
typedef uint32_t ULONG;
typedef int BOOLEAN;
#define TRUE 1
#define FALSE 0
#include "udpqueue.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed at %d\n", __LINE__); return 1; } } while (0)

int main(void)
{
    ULONG first = 0, second = 0;
    CHECK(UDPChargeReceiveQueue(&first, 64, 48));
    CHECK(UDPChargeReceiveQueue(&first, 64, 17));
    CHECK(!UDPChargeReceiveQueue(&first, 64, 1));
    CHECK(UDPChargeReceiveQueue(&second, 64, 64));
    CHECK(!UDPChargeReceiveQueue(&second, 64, 1));
    CHECK(first == 65 && second == 64);
    CHECK(!UDPChargeReceiveQueue(&first, 16, 1));
    first -= 65;
    CHECK(UDPChargeReceiveQueue(&first, 0, 32));
    CHECK(!UDPChargeReceiveQueue(&first, 0, 32));
    first = UINT32_MAX - 1;
    CHECK(!UDPChargeReceiveQueue(&first, UINT32_MAX, 2));
    CHECK(UDPChargeReceiveQueue(&first, UINT32_MAX, 1));
    CHECK(UDPReceiveCharge(0) == 1 && UDPReceiveCharge(1) == 1 && UDPReceiveCharge(48) == 48);
    return 0;
}
