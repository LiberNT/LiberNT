#include <win32k.h>

#ifdef _WIN64
static PTEB32
IntGetTeb32(_In_ PTEB Teb)
{
    if (!PsGetProcessWow64Process(PsGetCurrentProcess()))
        return NULL;
    return (PTEB32)((PUCHAR)Teb + ROUND_TO_PAGES(sizeof(TEB)));
}
#endif

/*
 * @implemented
 * https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-enggetlasterror
 */
ULONG
APIENTRY
EngGetLastError(VOID)
{
    PTEB pTeb = NtCurrentTeb();
#ifdef _WIN64
    PTEB32 pTeb32 = pTeb ? IntGetTeb32(pTeb) : NULL;

    if (pTeb32)
        return pTeb32->LastErrorValue;
#endif
    return (pTeb ? pTeb->LastErrorValue : ERROR_SUCCESS);
}

/*
 * @implemented
 * https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-engsetlasterror
 */
VOID
APIENTRY
EngSetLastError(_In_ ULONG iError)
{
    PTEB pTeb = NtCurrentTeb();
    if (pTeb)
    {
        pTeb->LastErrorValue = iError;
#ifdef _WIN64
        PTEB32 pTeb32 = IntGetTeb32(pTeb);

        if (pTeb32)
            pTeb32->LastErrorValue = iError;
#endif
    }
}

VOID
FASTCALL
SetLastNtError(_In_ NTSTATUS Status)
{
    EngSetLastError(RtlNtStatusToDosError(Status));
}
