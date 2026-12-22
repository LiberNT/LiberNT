/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of permissions, with a box to allow and a box to deny each
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define CHECKLIST_CLASS L"CHECKLIST_ACLUI"

#define CHECKLIST_CHECKED 0x1
#define CHECKLIST_GREYED  0x2

/* the children of line n: its name is 4n, the box that allows it 4n + 1, the one that denies it 4n + 2 */
#define CHECKLIST_ID(Line, Column) (4 * (Line) + (Column))
#define CHECKLIST_ALLOW 1
#define CHECKLIST_DENY  2

/* wParam: TRUE for marks nobody can change in place of boxes; removes all lines */
#define CLM_RESET      (WM_USER + 1)
/* lParam: a CHECKLIST_LINE; returns the line, or -1 */
#define CLM_ADDLINE    (WM_USER + 2)
/* wParam and lParam: the middle of the two columns, in the window's own coordinates */
#define CLM_SETCOLUMNS (WM_USER + 3)
/* wParam: the id of a box, lParam: CHECKLIST_ flags */
#define CLM_SETSTATE   (WM_USER + 4)

typedef struct _CHECKLIST_LINE {
    PCWSTR Name;
    PCWSTR Allow;   /* what the boxes are for, for those who do not see the columns */
    PCWSTR Deny;
} CHECKLIST_LINE, *PCHECKLIST_LINE;

/* sent to the parent after the user changed a box */
#define CLN_CHANGED 101

typedef struct _NMCHECKLIST {
    NMHDR Header;
    UINT Line;
    BOOL Deny;
    BOOL Checked;
} NMCHECKLIST, *PNMCHECKLIST;

BOOL
CheckListRegister(HINSTANCE Instance);

VOID
CheckListUnregister(HINSTANCE Instance);
