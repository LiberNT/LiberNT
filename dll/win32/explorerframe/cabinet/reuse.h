#pragma once

#define WM_CABINET_REUSE (WM_APP + 4)
class CCabinetWindow;
BOOL Cabinet_TryReuse(PCIDLIST_ABSOLUTE pidl);
void Cabinet_DispatchReuse(CCabinetWindow *window, HWND hwnd, ULONG_PTR token);
