/*
 * PROJECT:     ReactOS PathCch Library - Unit-tests
 * LICENSE:     LGPL-2.0-or-later (https://spdx.org/licenses/LGPL-2.0-or-later)
 * PURPOSE:     C/C++ compilation tests
 * COPYRIGHT:   Copyright 2025 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 */

#ifdef __cplusplus
extern "C"
void test_CPP_PathCch(void)
#else
void test_C_PathCch(void)
#endif
{
    const WCHAR szTestPath[] = L"C:\\ReactOS\\System32\\dllcache\\..\\..\\..\\freeldr.ini";
    const WCHAR szCanonPath[] = L"C:\\freeldr.ini";
    const WCHAR szExtraPath0[] = L"C:\\ReactOS\\System32";
    const WCHAR szExtraPath1[] = L"C:\\ReactOS\\System32\\";
    const WCHAR szExtraPath2[] = L"\\dllcache\\..\\..\\..\\freeldr.ini";
    const WCHAR szUNCPath[] = L"\\\\?\\UNC\\ReactOS_Server\\Root\\freeldr.ini";

    HRESULT hr;
    BOOL res;
#ifdef __cplusplus
    PWSTR psz;
#endif
    PCWSTR pcsz;
    PWSTR pszPathOut;
    PWSTR pszEnd;
    size_t cchRemaining;
    WCHAR szPathOut[MAX_PATH];

    res = PathCchIsRoot(L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\");
    ok_bool_true(res, "Volume GUID root");
    res = PathCchIsRoot(L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}");
    ok_bool_false(res, "Volume GUID without root separator");
    res = PathCchIsRoot(L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\data");
    ok_bool_false(res, "Volume GUID subdirectory");

    pszPathOut = NULL;
    hr = PathAllocCanonicalize(szTestPath, PATHCCH_NONE, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    ok_wstr(pszPathOut, szCanonPath);
    LocalFree(pszPathOut);

    *szPathOut = UNICODE_NULL;
    hr = PathCchCanonicalize(szPathOut, _countof(szPathOut), szTestPath);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    *szPathOut = UNICODE_NULL;
    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), szTestPath, PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    pszPathOut = NULL;
    hr = PathAllocCombine(szExtraPath1, szExtraPath2, PATHCCH_NONE, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    ok_wstr(pszPathOut, szCanonPath);
    LocalFree(pszPathOut);

    *szPathOut = UNICODE_NULL;
    hr = PathCchCombine(szPathOut, _countof(szPathOut), szExtraPath1, szExtraPath2);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    *szPathOut = UNICODE_NULL;
    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), szExtraPath1, szExtraPath2, PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath0);
    ok_hr(hr, S_OK);
    hr = PathCchAddBackslash(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath1);

    hr = PathCchAddBackslash(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, szExtraPath1);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath0);
    ok_hr(hr, S_OK);
    pszEnd = NULL;
    cchRemaining = 0;
    hr = PathCchAddBackslashEx(szPathOut, _countof(szPathOut), &pszEnd, &cchRemaining);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath1);
    ok_ptr(pszEnd, szPathOut + _countof(szExtraPath1) - 1);
    ok_size_t(cchRemaining, _countof(szPathOut) - _countof(szExtraPath1) + 1);

    pszEnd = NULL;
    cchRemaining = 0;
    hr = PathCchAddBackslashEx(szPathOut, _countof(szPathOut), &pszEnd, &cchRemaining);
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, szExtraPath1);
    ok_ptr(pszEnd, szPathOut + _countof(szExtraPath1) - 1);
    ok_size_t(cchRemaining, _countof(szPathOut) - _countof(szExtraPath1) + 1);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\freeldr");
    ok_hr(hr, S_OK);
    hr = PathCchAddExtension(szPathOut, _countof(szPathOut), L"ini"); // The extension period is added if needed.
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    hr = PathCchAppend(szPathOut, _countof(szPathOut), szExtraPath2);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    hr = PathCchAppendEx(szPathOut, _countof(szPathOut), szExtraPath2, PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

#ifdef __cplusplus // Won't compile in C; is OK in C++
    psz = NULL;
    hr = PathCchFindExtension(const_cast<PWSTR>(szCanonPath), _countof(szCanonPath), &psz);
    ok_hr(hr, S_OK);
    ok_ptr(psz, &szCanonPath[10]);
#endif
    pcsz = NULL;
    hr = PathCchFindExtension(szCanonPath, _countof(szCanonPath), &pcsz);
    ok_hr(hr, S_OK);
    ok_ptr(pcsz, &szCanonPath[10]);

    res = PathCchIsRoot(szCanonPath);
    ok_bool_false(res, "PathCchIsRoot returned");
    res = PathCchIsRoot(L"C:");
    ok_bool_false(res, "Drive prefix");
    res = PathCchIsRoot(L"\\\\?\\C:");
    ok_bool_false(res, "Extended drive prefix");
    res = PathCchIsRoot(L"\\\\?\\C:\\");
    ok_bool_true(res, "Extended drive root");

    res = PathCchIsRoot(L"C:\\");
    ok_bool_true(res, "PathCchIsRoot returned");

    res = PathCchIsRoot(L"\\\\node\\team");
    ok_bool_true(res, "UNC share root");
    res = PathCchIsRoot(L"\\\\node\\team\\docs");
    ok_bool_false(res, "Subdirectory of UNC share root");
    res = PathCchIsRoot(L"\\\\?\\UNC\\node\\team");
    ok_bool_true(res, "Extended UNC share root");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    hr = PathCchRemoveBackslash(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath0);

    hr = PathCchRemoveBackslash(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, szExtraPath0);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\");
    ok_hr(hr, S_OK);
    hr = PathCchRemoveBackslash(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, L"C:\\");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    pszEnd = NULL;
    cchRemaining = 0;
    hr = PathCchRemoveBackslashEx(szPathOut, _countof(szPathOut), &pszEnd, &cchRemaining);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath0);
    ok_ptr(pszEnd, szPathOut + _countof(szExtraPath0) - 1);
    ok_size_t(cchRemaining, _countof(szPathOut) - _countof(szExtraPath0) + 1);

    pszEnd = NULL;
    cchRemaining = 0;
    hr = PathCchRemoveBackslashEx(szPathOut, _countof(szPathOut), &pszEnd, &cchRemaining);
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, szExtraPath0);
    ok_ptr(pszEnd, szPathOut + _countof(szExtraPath0) - 1);
    ok_size_t(cchRemaining, _countof(szPathOut) - _countof(szExtraPath0) + 1);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\");
    ok_hr(hr, S_OK);
    pszEnd = NULL;
    cchRemaining = 0;
    hr = PathCchRemoveBackslashEx(szPathOut, _countof(szPathOut), &pszEnd, &cchRemaining);
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, L"C:\\");
    ok_ptr(pszEnd, &szPathOut[2]);
    ok_size_t(cchRemaining, _countof(szPathOut) - 2);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szCanonPath);
    ok_hr(hr, S_OK);
    hr = PathCchRemoveExtension(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\freeldr");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szCanonPath);
    ok_hr(hr, S_OK);
    hr = PathCchRemoveFileSpec(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szCanonPath);
    ok_hr(hr, S_OK);
    hr = PathCchRenameExtension(szPathOut, _countof(szPathOut), L"txt"); // The extension period is added if needed.
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\freeldr.txt");

#ifdef __cplusplus // Won't compile in C; is OK in C++
    psz = NULL;
    hr = PathCchSkipRoot(const_cast<PWSTR>(szCanonPath), &psz);
    ok_hr(hr, S_OK);
    ok_ptr(psz, &szCanonPath[3]);
#endif
    {
        const WCHAR szExtendedDriveRoot[] = L"\\\\?\\C:\\";
        const WCHAR szExtendedDrivePath[] = L"\\\\?\\C:\\data";

        pcsz = NULL;
        hr = PathCchSkipRoot(szExtendedDriveRoot, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szExtendedDriveRoot + _countof(szExtendedDriveRoot) - 1);

        pcsz = NULL;
        hr = PathCchSkipRoot(szExtendedDrivePath, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szExtendedDrivePath + _countof(szExtendedDriveRoot) - 1);
    }

    pcsz = NULL;
    hr = PathCchSkipRoot(szCanonPath, &pcsz);
    ok_hr(hr, S_OK);
    ok_ptr(pcsz, &szCanonPath[3]);

    {
        const WCHAR szDriveRoot[] = L"C:\\";
        pcsz = NULL;
        hr = PathCchSkipRoot(szDriveRoot, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szDriveRoot + _countof(szDriveRoot) - 1);
    }

    {
        const WCHAR szExtendedShare[] = L"\\\\?\\UNC\\node\\team";
        const WCHAR szExtendedShareSlash[] = L"\\\\?\\UNC\\node\\team\\";

        pcsz = NULL;
        hr = PathCchSkipRoot(szExtendedShare, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szExtendedShare + _countof(szExtendedShare) - 1);

        pcsz = NULL;
        hr = PathCchSkipRoot(szExtendedShareSlash, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szExtendedShareSlash + _countof(szExtendedShareSlash) - 1);
    }

    {
        const WCHAR szVolumeRoot[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\";
        const WCHAR szVolumePath[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\data";

        pcsz = NULL;
        hr = PathCchSkipRoot(szVolumeRoot, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szVolumeRoot + _countof(szVolumeRoot) - 1);

        pcsz = NULL;
        hr = PathCchSkipRoot(szVolumePath, &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szVolumePath + _countof(szVolumeRoot) - 1);
    }

    pcsz = NULL;
    hr = PathCchSkipRoot(szUNCPath, &pcsz);
    ok_hr(hr, S_OK);
    ok_ptr(pcsz, szUNCPath + _countof(szUNCPath) - _countof(L"freeldr.ini"));

    {
        const WCHAR szOrdinaryUNC[] = L"\\\\node\\team\\notes.txt";
        pcsz = NULL;
        res = PathIsUNCEx(szOrdinaryUNC, &pcsz);
        ok_bool_true(res, "Ordinary UNC path");
        ok_ptr(pcsz, &szOrdinaryUNC[2]);

        res = PathIsUNCEx(szOrdinaryUNC, NULL);
        ok_bool_true(res, "Ordinary UNC path with no server output");
    }

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"\\\\?\\"); // Prefix to test its removal.
    ok_hr(hr, S_OK);
    hr = StringCchCatW(szPathOut, _countof(szPathOut), szCanonPath);
    ok_hr(hr, S_OK);
    hr = PathCchStripPrefix(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = PathCchStripPrefix(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szUNCPath);
    ok_hr(hr, S_OK);
    hr = PathCchStripPrefix(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\ReactOS_Server\\Root\\freeldr.ini");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szTestPath);
    ok_hr(hr, S_OK);
    hr = PathCchStripToRoot(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\");

    hr = PathCchStripToRoot(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, L"C:\\");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"\\\\node\\team\\notes.txt");
    ok_hr(hr, S_OK);
    hr = PathCchStripToRoot(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\node\\team");

#ifdef __cplusplus // Won't compile in C; is OK in C++
    psz = NULL;
    res = PathIsUNCEx(const_cast<PWSTR>(szCanonPath), &psz);
    ok_bool_false(res, "PathIsUNCEx returned");
    ok_ptr(psz, NULL);

    psz = NULL;
    res = PathIsUNCEx(const_cast<PWSTR>(szUNCPath), &psz);
    ok_bool_true(res, "PathIsUNCEx returned");
    ok_ptr(psz, &szUNCPath[8]);
#endif
    pcsz = NULL;
    res = PathIsUNCEx(szCanonPath, &pcsz);
    ok_bool_false(res, "PathIsUNCEx returned");
    ok_ptr(pcsz, NULL);

    pcsz = NULL;
    res = PathIsUNCEx(szUNCPath, &pcsz);
    ok_bool_true(res, "PathIsUNCEx returned");
    ok_ptr(pcsz, &szUNCPath[8]);
}

/* EOF */
