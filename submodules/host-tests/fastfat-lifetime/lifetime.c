/* SPDX-License-Identifier: GPL-2.0-or-later */
#undef NDEBUG
#include <assert.h>
#include <stddef.h>

typedef struct _FCB FCB, *PFCB;
typedef struct { PFCB SectionObjectPointers; } NONPAGED_FCB;
struct _FCB {
    NONPAGED_FCB *NonPaged;
    int ShareAccess;
    int type, OpenCount, OpenInProgressCount;
    struct { struct { int ParentDcbQueue, DirectoryFileOpenCount; } Dcb; } Specific;
};
typedef struct { PFCB SectionObjectPointer; } FILE_OBJECT, *PFILE_OBJECT;
enum {FALSE, TRUE, FAT_NTC_FCB, FAT_NTC_DCB};
#define NodeType(f) ((f)->type)
#define IsListEmpty(q) (*(q) == 0)
#define ARGUMENT_PRESENT(p) ((p) != NULL)

static int deletes, releases;
static void destroy(PFCB *fcb)
{
    assert(*fcb && !(*fcb)->OpenCount && !(*fcb)->OpenInProgressCount);
    ++deletes;
    *fcb = NULL;
}
#define FatDeleteFcb(ctx, f) destroy(f)
#define FatReleaseFcb(ctx, f) (++releases)
#define _In_
#define PAGED_CODE() ((void)0)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define FlagOn(value, flags) ((value) & (flags))
typedef int NTSTATUS;
typedef void *PIRP_CONTEXT;
typedef unsigned long ULONG, *PACCESS_MASK;
enum {FILE_READ_DATA = 1, FILE_WRITE_DATA = 2, FILE_APPEND_DATA = 4,
      FILE_EXECUTE = 32, DELETE = 0x10000, MAXIMUM_ALLOWED = 0x02000000,
      FILE_SHARE_WRITE = 2, STATUS_SHARING_VIOLATION = -1};
static int MmDoesFileHaveUserWritableReferences(PFCB *section);
static int IoCheckShareAccess(ULONG access, ULONG share, PFILE_OBJECT file, int *state, int update)
{
    (void)access;
    (void)share;
    (void)file;
    (void)update;
    return *state;
}
#include "driver.inc"

/* The MM query can release the final file-object reference on this thread. */
static int MmDoesFileHaveUserWritableReferences(PFCB *section)
{
    PFCB fcb = *section;
    assert(fcb->OpenCount == 1);
    --fcb->OpenCount;
    assert(!close_can_delete(fcb));
    return 0;
}

static void check_share(PFCB fcb)
{
    ULONG access = FILE_READ_DATA;
    FILE_OBJECT file = {fcb};
    assert(FatCheckShareAccess(NULL, &file, fcb, &access, 0) == fcb->ShareAccess);
    assert(fcb->OpenCount == 0);
}

static void replace_handle(PFCB fcb)
{
    check_share(fcb);
    ++fcb->OpenCount;
}

int main(void)
{
    FCB storage = {.type = FAT_NTC_FCB, .OpenCount = 1};
    NONPAGED_FCB nonpaged = {&storage};
    PFCB fcb = &storage;
    FILE_OBJECT file = {fcb};
    storage.NonPaged = &nonpaged;
    open_with_callback(&fcb, &file, replace_handle);
    assert(fcb == &storage && file.SectionObjectPointer == fcb);
    assert(!deletes && releases == 1 && !fcb->OpenInProgressCount);
    storage.ShareAccess = STATUS_SHARING_VIOLATION;
    open_with_callback(&fcb, &file, check_share);
    assert(!fcb && !file.SectionObjectPointer);
    assert(deletes == 1 && releases == 1);
    return 0;
}
