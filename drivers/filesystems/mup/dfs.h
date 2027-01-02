/*
 * PROJECT:     LiberNT Multiple UNC Provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a redirector finds in the file object of a create that comes from the DFS client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _DFS_H_
#define _DFS_H_

/* FileObject->FsContext2 */
#define DFS_OPEN_CONTEXT            0xFF444653
#define DFS_DOWNLEVEL_OPEN_CONTEXT  0x11444653

/* DFS_NAME_CONTEXT.NameContextType */
#define DFS_CSCAGENT_NAME_CONTEXT   0xAAAAAAAA
#define DFS_USER_NAME_CONTEXT       0xBBBBBBBB

/* FileObject->FsContext */
typedef struct _DFS_NAME_CONTEXT_
{
    UNICODE_STRING UNCFileName;
    LONG NameContextType;
    ULONG Flags;
} DFS_NAME_CONTEXT, *PDFS_NAME_CONTEXT;

#endif /* _DFS_H_ */
