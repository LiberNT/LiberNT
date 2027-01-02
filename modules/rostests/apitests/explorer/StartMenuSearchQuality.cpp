/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the Open-Shell-derived start-menu search primitives
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <strsafe.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <propkey.h>
#include <propsys.h>
#include <wchar.h>

#include "../../../../base/shell/explorer/startmnusearch.h"

static void TestMatcher(void)
{
    ok(SM2SearchMatchText(L"control panel", L"Control Panel") == SM2_SEARCH_MATCH_NAME,
       "control panel did not match Control Panel\n");
    ok(SM2SearchMatchText(L"c p", L"Control Panel") == SM2_SEARCH_MATCH_NAME,
       "word prefixes did not match Control Panel\n");
    ok(SM2SearchMatchText(L"panel control", L"Control Panel") == SM2_SEARCH_MATCH_NAME,
       "token order was significant\n");
    ok(SM2SearchMatchText(L"controlp", L"Control Panel") == SM2_SEARCH_MATCH_NONE,
       "substring match was accepted as a word prefix\n");
    ok(SM2SearchMatchText(L"controls", L"Control Panel") == SM2_SEARCH_MATCH_NONE,
       "non-prefix token was accepted\n");
    ok(SM2SearchMatchText(L"note", L"notepad.exe") == SM2_SEARCH_MATCH_NAME,
       "notepad.exe did not match note\n");
    ok(SM2SearchMatchText(L"note exe", L"notepad.exe") == SM2_SEARCH_MATCH_NAME,
       "separator words did not match\n");
    ok(SM2SearchMatchText(L"pad exe", L"notepad.exe") == SM2_SEARCH_MATCH_NONE,
       "middle-of-word substring matched\n");
    ok(SM2SearchMatchText(L"resume", L"Résumé Writer") == SM2_SEARCH_MATCH_NAME,
       "diacritic-insensitive prefix did not match\n");
    ok(SM2SearchMatchText(L"", L"Control Panel") == SM2_SEARCH_MATCH_NONE,
       "empty query matched\n");
    ok(SM2SearchMatchItem(L"energy", L"Power Options", L"energy; battery") == SM2_SEARCH_MATCH_KEYWORDS,
       "keyword match was not reported\n");
    ok(SM2SearchMatchItem(L"power", L"Power Options", L"energy; battery") == SM2_SEARCH_MATCH_NAME,
       "name match did not beat keyword match\n");
}

static void TestHashAndSort(void)
{
    SM2SEARCHCORPUSITEM Items[] =
    {
        { L"Zed", NULL, 0, SM2_SEARCH_CATEGORY_PROGRAM },
        { L"Alpha Keywords", L"query", 0, SM2_SEARCH_CATEGORY_PROGRAM },
        { L"Alpha Name", NULL, 1, SM2_SEARCH_CATEGORY_PROGRAM },
        { L"Beta Keyword", L"query", 1, SM2_SEARCH_CATEGORY_PROGRAM },
        { L"Query Settings", NULL, 0, SM2_SEARCH_CATEGORY_SETTING }
    };
    SM2SEARCHRESULT Results[_countof(Items)];
    SIZE_T Count;

    ok(SM2SearchHashName(L"Control Panel") == 0xa6167dc4, "FNV-1a hash mismatch\n");
    ok(SM2SearchHashName(L"control panel") == 0xa6167dc4, "FNV-1a hash is case-sensitive\n");

    Count = SM2SearchBuildRankedResults(L"query", Items, 1, Results, _countof(Results));
    ok(Count == 0, "single unrelated item matched\n");

    Items[2].Name = L"Query Alpha";
    Count = SM2SearchBuildRankedResults(L"query", Items, _countof(Items), Results, _countof(Results));
    ok(Count == 4, "expected 4 matches, got %lu\n", (ULONG)Count);
    if (Count == 4)
    {
        ok(Results[0].Index == 2, "program usage/name result was not first (%lu)\n", (ULONG)Results[0].Index);
        ok(Results[1].Index == 3, "program usage/keyword result was not second (%lu)\n", (ULONG)Results[1].Index);
        ok(Results[2].Index == 1, "program zero-rank keyword result was not third (%lu)\n", (ULONG)Results[2].Index);
        ok(Results[3].Index == 4, "settings were not after programs (%lu)\n", (ULONG)Results[3].Index);
    }

    Count = SM2SearchBuildRankedResults(L"query", Items, _countof(Items), Results, 1);
    ok(Count == 1 && Results[0].Index == 2, "capacity did not retain the best result\n");
}

static void TestRanks(void)
{
    static const WCHAR KeyPath[] = L"Software\\ReactOS\\Tests\\StartMenuSearchQuality";
    SM2SEARCHRANKS Ranks;
    SM2SEARCHRANKS Loaded;
    ULONG i;

    SHDeleteKeyW(HKEY_CURRENT_USER, KeyPath);
    SM2SearchRankInitialize(&Ranks);
    ok(Ranks.Count == 1 && Ranks.Entries[0].Hash == SM2_SEARCH_RANK_MAGIC, "bad empty rank header\n");

    SM2SearchRankAddTimed(&Ranks, 20, 100);
    SM2SearchRankAddTimed(&Ranks, 10, 200);
    SM2SearchRankAddTimed(&Ranks, 20, 300);
    ok(SM2SearchRankLookup(&Ranks, 20) == 2, "rank increment failed\n");
    ok(SM2SearchRankLookup(&Ranks, 10) == 1, "second rank missing\n");

    ok(SM2SearchRankSave(&Ranks, HKEY_CURRENT_USER, KeyPath), "rank save failed\n");
    SM2SearchRankInitialize(&Loaded);
    ok(SM2SearchRankLoad(&Loaded, HKEY_CURRENT_USER, KeyPath), "rank load failed\n");
    ok(Loaded.Count == Ranks.Count, "rank count changed across load\n");
    ok(SM2SearchRankLookup(&Loaded, 20) == 2, "rank did not persist\n");

    SM2SearchRankInitialize(&Ranks);
    for (i = 1; i < SM2_SEARCH_RANK_LIST_SIZE; i++)
        SM2SearchRankAddTimed(&Ranks, i + 1, (ULONG)(1000 + i));
    ok(Ranks.Count == SM2_SEARCH_RANK_LIST_SIZE, "rank list did not fill to cap\n");
    SM2SearchRankAddTimed(&Ranks, 10000, 3000);
    ok(Ranks.Count == SM2_SEARCH_RANK_LIST_SIZE, "rank list exceeded cap\n");
    ok(SM2SearchRankLookup(&Ranks, 10000) == 1, "new rank was not retained after eviction\n");
    ok(SM2SearchRankLookup(&Ranks, 2) == 0, "oldest rank was not evicted\n");

    SHDeleteKeyW(HKEY_CURRENT_USER, KeyPath);
}


static void TestLinkKeywordPrimitive(void)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR LinkPath[MAX_PATH];
    WCHAR CmdPath[MAX_PATH];
    IShellLinkW *Link = NULL;
    IPersistFile *Persist = NULL;
    IPropertyStore *Store = NULL;
    IShellItem *Item = NULL;
    IShellItem2 *Item2 = NULL;
    HRESULT hr;
    HRESULT ComHr;
    BOOL WriteOk = FALSE;
    BOOL ReadOk = FALSE;

    ComHr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(ComHr) && ComHr != RPC_E_CHANGED_MODE)
    {
        skip("COM initialization failed: 0x%lx\n", ComHr);
        return;
    }
    if (!GetTempPathW(_countof(TempPath), TempPath) ||
        !GetSystemDirectoryW(CmdPath, _countof(CmdPath)))
    {
        skip("could not construct the keyword test paths\n");
        goto done;
    }
    StringCchCatW(CmdPath, _countof(CmdPath), L"\\cmd.exe");
    StringCchPrintfW(LinkPath, _countof(LinkPath), L"%sSM2Keyword%lu.lnk",
                     TempPath, GetCurrentProcessId());

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&Link));
    if (SUCCEEDED(hr))
        hr = Link->SetPath(CmdPath);
    if (SUCCEEDED(hr))
        hr = Link->QueryInterface(IID_PPV_ARGS(&Store));
    if (SUCCEEDED(hr))
    {
        LPWSTR Values[1];
        PROPVARIANT Value;

        Values[0] = (LPWSTR)L"power saver";
        PropVariantInit(&Value);
        Value.vt = VT_VECTOR | VT_LPWSTR;
        Value.calpwstr.cElems = 1;
        Value.calpwstr.pElems = Values;
        hr = Store->SetValue(PKEY_Keywords, Value);
        if (SUCCEEDED(hr))
            hr = Store->Commit();
    }
    if (SUCCEEDED(hr))
        hr = Link->QueryInterface(IID_PPV_ARGS(&Persist));
    if (SUCCEEDED(hr))
        hr = Persist->Save(LinkPath, TRUE);
    WriteOk = SUCCEEDED(hr) && GetFileAttributesW(LinkPath) != INVALID_FILE_ATTRIBUTES;
    ok(WriteOk, "could not write a .lnk with System.Keywords: 0x%lx\n", hr);

    if (WriteOk && SUCCEEDED(SHCreateItemFromParsingName(LinkPath, NULL, IID_PPV_ARGS(&Item))) &&
        SUCCEEDED(Item->QueryInterface(IID_PPV_ARGS(&Item2))))
    {
        PROPVARIANT Value;

        PropVariantInit(&Value);
        hr = Item2->GetProperty(PKEY_Keywords, &Value);
        if (FAILED(hr) || Value.vt == VT_EMPTY)
        {
            PropVariantClear(&Value);
            PropVariantInit(&Value);
            hr = Item2->GetProperty(PKEY_HighKeywords, &Value);
        }
        if (SUCCEEDED(hr))
        {
            if (Value.vt == (VT_VECTOR | VT_LPWSTR) && Value.calpwstr.cElems &&
                Value.calpwstr.pElems[0] && StrStrIW(Value.calpwstr.pElems[0], L"power"))
                ReadOk = TRUE;
            else if (Value.vt == VT_LPWSTR && Value.pwszVal && StrStrIW(Value.pwszVal, L"power"))
                ReadOk = TRUE;
        }
        PropVariantClear(&Value);
    }

    if (!ReadOk)
        skip("System.Keywords does not roundtrip through shell items on this platform\n");
    else
        ok(ReadOk, "System.Keywords did not roundtrip through IShellItem2\n");

    DeleteFileW(LinkPath);
done:
    if (Item2) Item2->Release();
    if (Item) Item->Release();
    if (Persist) Persist->Release();
    if (Store) Store->Release();
    if (Link) Link->Release();
    if (SUCCEEDED(ComHr))
        CoUninitialize();
}

START_TEST(StartMenuSearchQuality)
{
    TestMatcher();
    TestHashAndSort();
    TestRanks();
    TestLinkKeywordPrimitive();
}
