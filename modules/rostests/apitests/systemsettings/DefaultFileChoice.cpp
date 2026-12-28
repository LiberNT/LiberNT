/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Refresh Default apps after choosing a file handler
 */

#include <apitest.h>
#include "settings.h"

static HRESULT DialogResult;
static bool Selected;

static HRESULT
OpenDialog(HWND Owner, const OPENASINFO *Info)
{
    ok(Owner == GetDesktopWindow(), "Wrong dialog owner\n");
    ok(!lstrcmpW(Info->pcszFile, L"file.pdf"), "Unexpected file %ls\n", Info->pcszFile);
    ok((Info->oaifInFlags & OAIF_REGISTER_EXT) && (Info->oaifInFlags & OAIF_FORCE_REGISTRATION) &&
       !(Info->oaifInFlags & OAIF_EXEC), "Unexpected flags %#x\n", Info->oaifInFlags);
    Selected = SUCCEEDED(DialogResult);
    return DialogResult;
}

#define SHOpenWithDialog OpenDialog
#include "defaultchoice.h"
#undef SHOpenWithDialog

class ChoiceHost : public SettingsHost
{
public:
    unsigned int Updates = 0;
    HWND Window() const override { return GetDesktopWindow(); }
    void Refresh() override
    {
        ok(Selected, "Page refreshed before a choice was made\n");
        ++Updates;
    }
    void Open(PageId, const std::wstring &) override {}
    void Back() override {}
    void StartJob(Settings::Job *) override {}
    void SetTimerRefresh(UINT) override {}
};

START_TEST(DefaultFileChoice)
{
    ChoiceHost Host;

    DialogResult = E_FAIL;
    ChooseDefault(&Host, L".pdf");
    ok(Host.Updates == 0, "A failed dialog refreshed the page\n");

    DialogResult = S_OK;
    ChooseDefault(&Host, L".pdf");
    ok(Host.Updates == 1, "Expected one page refresh, got %u\n", Host.Updates);
}
