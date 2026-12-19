/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which EM_SETCHARFORMAT calls leave an undo step
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <richedit.h>

static HWND
NewEdit(void)
{
    return CreateWindowExW(0, RICHEDIT_CLASS20W, L"", WS_POPUP | ES_MULTILINE, 0, 0, 200, 60, NULL, NULL, NULL, NULL);
}

static LRESULT
SetFormat(HWND Edit, WPARAM Flags)
{
    CHARFORMAT2W Format;

    ZeroMemory(&Format, sizeof(Format));
    Format.cbSize = sizeof(Format);
    return SendMessageW(Edit, EM_SETCHARFORMAT, Flags, (LPARAM)&Format);
}

static LRESULT
CanUndo(HWND Edit)
{
    return SendMessageW(Edit, EM_CANUNDO, 0, 0);
}

static void
Check(const char *Case, HWND Edit, WPARAM Flags, LRESULT Undo)
{
    SendMessageW(Edit, EM_SETMODIFY, FALSE, 0);
    ok(SetFormat(Edit, Flags) == 1, "%s: EM_SETCHARFORMAT(%Iu) failed\n", Case, Flags);
    ok(CanUndo(Edit) == Undo, "%s: EM_CANUNDO after EM_SETCHARFORMAT(%Iu) is %Id\n", Case, Flags, (INT_PTR)CanUndo(Edit));
    ok(!SendMessageW(Edit, EM_GETMODIFY, 0, 0) == !Undo, "%s: EM_GETMODIFY after EM_SETCHARFORMAT(%Iu) is %Id\n",
       Case, Flags, (INT_PTR)SendMessageW(Edit, EM_GETMODIFY, 0, 0));
}

START_TEST(CharFormatUndo)
{
    HWND Edit;

    LoadLibraryW(L"riched20.dll");

    Edit = NewEdit();
    ok(Edit != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Edit)
        return;
    Check("fresh word", Edit, SCF_WORD, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    Check("fresh default", Edit, SCF_DEFAULT, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("emptied word", Edit, SCF_WORD, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("emptied default", Edit, SCF_DEFAULT, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SetFormat(Edit, SCF_SELECTION);
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("after selection word", Edit, SCF_WORD, 1);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SetFormat(Edit, SCF_SELECTION);
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("after selection default", Edit, SCF_DEFAULT, 1);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SetFormat(Edit, SCF_DEFAULT);
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("after default word", Edit, SCF_WORD, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SetFormat(Edit, SCF_DEFAULT);
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("after default default", Edit, SCF_DEFAULT, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SetFormat(Edit, SCF_SELECTION);
    SendMessageW(Edit, WM_SETTEXT, 0, 0);
    Check("after selection and empty text default", Edit, SCF_DEFAULT, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SetFormat(Edit, SCF_SELECTION);
    SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)L"ab");
    Check("after selection and new text default", Edit, SCF_DEFAULT, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)L"ab cd");
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("text word", Edit, SCF_WORD, 0);
    DestroyWindow(Edit);

    Edit = NewEdit();
    SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)L"ab cd");
    SendMessageW(Edit, EM_EMPTYUNDOBUFFER, 0, 0);
    Check("text default", Edit, SCF_DEFAULT, 0);
    DestroyWindow(Edit);
}
