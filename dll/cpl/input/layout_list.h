#pragma once

#include "input.h"

typedef struct _LAYOUT_LIST_NODE
{
    DWORD dwKLID;           /* The physical KLID */
    WORD wSpecialId;        /* The special ID */
    LPWSTR pszName;         /* The layout text */
    LPWSTR pszFile;         /* The layout file */
    LPWSTR pszImeFile;      /* The IME file */
    BOOL bTip;
    LANGID wTipLangId;
    CLSID clsidTip;
    GUID guidTipProfile;

    struct _LAYOUT_LIST_NODE *pPrev;
    struct _LAYOUT_LIST_NODE *pNext;
} LAYOUT_LIST_NODE;

VOID
LayoutList_Create(VOID);

VOID
LayoutList_Destroy(VOID);

LAYOUT_LIST_NODE*
LayoutList_GetByHkl(HKL hkl);

BOOL
LayoutList_IsCarrier(const LAYOUT_LIST_NODE *Layout);

LAYOUT_LIST_NODE*
LayoutList_GetFirst(VOID);

LAYOUT_LIST_NODE*
LayoutList_GetTip(LANGID wLangId, const CLSID *pclsid, const GUID *pguidProfile);
