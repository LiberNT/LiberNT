/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Data-export definitions for Windows export-table parity.
 *
 * Windows 11 ntoskrnl.exe exports a number of data symbols (object-type
 * pointers, debugger flags, build identifiers) that ReactOS does not implement
 * yet. They are defined here as zero-initialised placeholders so the matching
 * "@ extern <name>" lines in ntoskrnl.spec resolve; a consumer sees
 * a NULL object type (and fails cleanly) rather than an unresolved import.
 *
 * Intentionally header-independent (raw C types only) so a definition here never
 * clashes with a future typed declaration and never needs the kernel PCH.
 */

/*
 * Object-type pointers and pointer-sized data exports.
 *
 * CmKeyObjectType, ExTimerObjectType and IoCompletionObjectType are the public
 * export names for object types ReactOS already creates internally; they are
 * defined and wired to the live object in their owning subsystems (config/,
 * ex/, io/). The remaining symbols below back features ReactOS does not
 * implement yet and stay as zero placeholders.
 */
void *IoRingObjectType = 0;
void *PsSiloContextNonPagedType = 0;
void *PsSiloContextPagedType = 0;
void *POGOBuffer = 0;
void *SeILSigningPolicyPtr = 0;
void *psMUITest = 0;

/*
 * MmBadPointer is a guaranteed-invalid address sentinel: the WDK MM_BAD_POINTER
 * macro reads this cell to obtain an address that always faults on access, so it
 * must NOT be NULL. A full implementation points it at a reserved no-access page;
 * until then use a non-canonical address, which faults on any dereference.
 */
void *MmBadPointer = (void *)~(unsigned long long)0;

/* BOOLEAN flags. */
unsigned char KdEventLoggingEnabled = 0;
unsigned char KeDynamicPartitioningSupported = 0;
unsigned char PsUILanguageComitted = 0;

/* Build GUID (16 bytes). */
unsigned char NtBuildGUID[16] = { 0 };

#if defined(_M_ALPHA64) || defined(_M_ALPHA)
extern void *memmove(void *, const void *, unsigned long long);
extern void *memset(void *, int, unsigned long long);
extern unsigned char KeGetCurrentIrql(void);
void RtlMoveMemory(void *d, const void *s, unsigned long long n) { memmove(d, s, n); }
void RtlZeroMemory(void *d, unsigned long long n) { memset(d, 0, n); }
void RtlFillMemory(void *d, unsigned long long n, unsigned char c) { memset(d, c, n); }
void KeFlushIoBuffers(void *m, unsigned char r, unsigned char d) { (void)m; (void)r; (void)d; __asm__ __volatile__("mb" ::: "memory"); }
unsigned char KeInvalidateAllCaches(void) { __asm__ __volatile__("mb\n\tcall_pal 0x86" ::: "memory"); return 1; }
unsigned char KeGetEffectiveIrql(void) { return KeGetCurrentIrql(); }
void KeFlushEntireTb(unsigned char i, unsigned char a) { (void)i; (void)a; __asm__ __volatile__("mb" ::: "memory"); }
void KeSetDmaIoCoherency(unsigned int a) { (void)a; }
unsigned char KeSynchronizeExecution(void *i, unsigned char (*r)(void *), void *c) { (void)i; return r ? r(c) : 0; }
long KeDispatchSecondaryInterrupt(unsigned int a, void *b, unsigned int c) { (void)a; (void)b; (void)c; return (long)0xC0000002L; }
void KeRestoreExtendedProcessorState(void *a) { (void)a; }
long KeSaveExtendedProcessorState(unsigned long long a, void *b) { (void)a; (void)b; return 0; }
long KxRestoreFloatingPointState(void *a) { (void)a; return 0; }
long KxSaveFloatingPointState(void *a) { (void)a; return 0; }
unsigned char RtlAreBitsClear64(void *a, unsigned long long b, unsigned long long c) { (void)a; (void)b; (void)c; return 0; }
void RtlClearAllBits64(void *a) { (void)a; }
void RtlClearBit64(void *a, unsigned long long b) { (void)a; (void)b; }
void RtlCopyBitMap64(void *a, void *b, unsigned long long c) { (void)a; (void)b; (void)c; }
unsigned long long RtlFindClearBitsAndSet64(void *a, unsigned long long b, unsigned long long c) { (void)a; (void)b; (void)c; return ~0ULL; }
unsigned long long RtlFindSetBits64(void *a, unsigned long long b, unsigned long long c) { (void)a; (void)b; (void)c; return ~0ULL; }
unsigned long long RtlGetEnabledExtendedFeatures(unsigned long long a) { (void)a; return 0; }
void RtlInitializeBitMap64(void *a, unsigned long long *b, unsigned long long c) { (void)a; (void)b; (void)c; }
void RtlIntersectBitMaps64(void *a, void *b) { (void)a; (void)b; }
void *RtlLookupFunctionEntry(unsigned long long a, unsigned long long *b, void *c) { (void)a; (void)b; (void)c; return 0; }
unsigned long long RtlNumberOfSetBitsInRange64(void *a, unsigned long long b, unsigned long long c) { (void)a; (void)b; (void)c; return 0; }
void RtlRestoreContext(void *a, void *b) { (void)a; (void)b; }
void RtlSetBit64(void *a, unsigned long long b) { (void)a; (void)b; }
unsigned char RtlTestBit64(void *a, unsigned long long b) { (void)a; (void)b; return 0; }
void RtlUnwind(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; }
void RtlUnwindEx(void *a, void *b, void *c, void *d, void *e, void *f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void *RtlVirtualUnwind(unsigned int a, unsigned long long b, unsigned long long c, void *d, void *e, void **f, unsigned long long *g, void *h) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; return 0; }
long RtlVirtualUnwind2(unsigned int a, unsigned long long b, unsigned long long c, void *d, void *e, void *f, void **g, unsigned long long *h, void *i, unsigned long long *j, unsigned long long *k, void *l, unsigned int m) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; (void)j; (void)k; (void)l; (void)m; return (long)0xC0000002L; }
int __C_specific_handler(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; return 1; }
void _local_unwind(void *a, void *b) { (void)a; (void)b; }
int _setjmpex(void *a, void *b) { (void)a; (void)b; return 0; }
void longjmp(void *a, int b) { (void)a; (void)b; for (;;) {} }
#endif
