#pragma once

NTSTATUS KasanInitializePool(ULONG Index, PVOID Base, SIZE_T Bytes);
NTSTATUS KasanPrepare(PVOID Base, SIZE_T Bytes);
