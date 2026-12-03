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

    pszPathOut = NULL;
    hr = PathAllocCanonicalize(L"C:\\work\\.\\docs\\..\\notes.txt", PATHCCH_NONE, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    if (pszPathOut)
    {
        ok_wstr(pszPathOut, L"C:\\work\\notes.txt");
        LocalFree(pszPathOut);
    }

    *szPathOut = UNICODE_NULL;
    hr = PathCchCanonicalize(szPathOut, _countof(szPathOut), L"C:\\work\\report.txt...");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\report.txt");

    hr = PathCchCanonicalize(szPathOut, _countof(szPathOut), L"C:\\work\\*...");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\*.");

    *szPathOut = UNICODE_NULL;
    hr = PathCchCanonicalize(szPathOut, _countof(szPathOut), szTestPath);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = PathCchCanonicalize(szPathOut, _countof(szPathOut), L"C:");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\");

    hr = PathCchCanonicalize(szPathOut, _countof(szPathOut), L"");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\");

    *szPathOut = UNICODE_NULL;
    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), szTestPath, PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), szExtraPath0, PATHCCH_ENSURE_TRAILING_SLASH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath1);

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), szExtraPath1, PATHCCH_ENSURE_TRAILING_SLASH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath1);

    pszPathOut = NULL;
    hr = PathAllocCombine(szExtraPath1, szExtraPath2, PATHCCH_NONE, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    ok_wstr(pszPathOut, szCanonPath);
    LocalFree(pszPathOut);

    pszPathOut = NULL;
    hr = PathAllocCombine(L"C:\\work", L"D:\\notes.txt", PATHCCH_NONE, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    if (pszPathOut)
    {
        ok_wstr(pszPathOut, L"D:\\notes.txt");
        LocalFree(pszPathOut);
    }

    *szPathOut = UNICODE_NULL;
    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"logs");
    ok_hr(hr, S_OK);
    hr = PathCchCombine(szPathOut, _countof(szPathOut), L"C:\\work", szPathOut);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\logs");

    *szPathOut = UNICODE_NULL;
    hr = PathCchCombine(szPathOut, _countof(szPathOut), szExtraPath1, szExtraPath2);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\work");
    ok_hr(hr, S_OK);
    hr = PathCchCombine(szPathOut, _countof(szPathOut), szPathOut, L"notes.txt");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\notes.txt");

    *szPathOut = UNICODE_NULL;
    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), szExtraPath1, szExtraPath2, PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), L"C:\\work", L"\\logs", PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\logs");

    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), L"C:\\work", L"D:\\logs", PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"D:\\logs");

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

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\work\\archive.tar.tmp");
    ok_hr(hr, S_OK);
    hr = PathCchRenameExtension(szPathOut, _countof(szPathOut), L".gz");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\archive.tar.gz");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\freeldr");
    ok_hr(hr, S_OK);
    hr = PathCchAddExtension(szPathOut, _countof(szPathOut), L"ini"); // The extension period is added if needed.
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = PathCchAddExtension(szPathOut, _countof(szPathOut), L".txt");
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\notes");
    ok_hr(hr, S_OK);
    hr = PathCchAddExtension(szPathOut, _countof(szPathOut), L".txt");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\notes.txt");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    hr = PathCchAppend(szPathOut, _countof(szPathOut), szExtraPath2);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\work");
    ok_hr(hr, S_OK);
    hr = PathCchAppend(szPathOut, _countof(szPathOut), L"logs");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\logs");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    hr = PathCchAppendEx(szPathOut, _countof(szPathOut), szExtraPath2, PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szCanonPath);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\work");
    ok_hr(hr, S_OK);
    hr = PathCchAppendEx(szPathOut, _countof(szPathOut), L"logs", PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\logs");

    hr = PathCchAppendEx(szPathOut, _countof(szPathOut), L"\\\\node\\team\\notes.txt", PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\node\\team\\notes.txt");

#ifdef __cplusplus // Won't compile in C; is OK in C++
    psz = NULL;
    hr = PathCchFindExtension(const_cast<PWSTR>(szCanonPath), _countof(szCanonPath), &psz);
    ok_hr(hr, S_OK);
    ok_ptr(psz, &szCanonPath[10]);
#endif
    {
        const WCHAR szDoubleExtension[] = L"C:\\pkg\\archive.tar.gz";

        pcsz = NULL;
        hr = PathCchFindExtension(szDoubleExtension, _countof(szDoubleExtension), &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szDoubleExtension + _countof(szDoubleExtension) - _countof(L".gz"));
    }

    pcsz = NULL;
    hr = PathCchFindExtension(szCanonPath, _countof(szCanonPath), &pcsz);
    ok_hr(hr, S_OK);
    ok_ptr(pcsz, &szCanonPath[10]);

    {
        const WCHAR szNoExtension[] = L"C:\\archive.v1\\notes";
        pcsz = NULL;
        hr = PathCchFindExtension(szNoExtension, _countof(szNoExtension), &pcsz);
        ok_hr(hr, S_OK);
        ok_ptr(pcsz, szNoExtension + _countof(szNoExtension) - 1);
    }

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

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:\\archive.v1\\notes");
    ok_hr(hr, S_OK);
    hr = PathCchRemoveExtension(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, L"C:\\archive.v1\\notes");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szCanonPath);
    ok_hr(hr, S_OK);
    hr = PathCchRemoveFileSpec(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\");

    hr = PathCchRemoveFileSpec(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_FALSE);
    ok_wstr(szPathOut, L"C:\\");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szExtraPath1);
    ok_hr(hr, S_OK);
    hr = PathCchRemoveFileSpec(szPathOut, _countof(szPathOut));
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, szExtraPath0);

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), szCanonPath);
    ok_hr(hr, S_OK);
    hr = PathCchRenameExtension(szPathOut, _countof(szPathOut), L"txt"); // The extension period is added if needed.
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\freeldr.txt");

    hr = PathCchRenameExtension(szPathOut, _countof(szPathOut), L"");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\freeldr");

    hr = PathCchRenameExtension(szPathOut, _countof(szPathOut), L".log");
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\freeldr.log");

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

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"\\\\server\\share\\folder\\readme.txt",
                               PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\?\\UNC\\server\\share\\folder\\readme.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"\\\\?\\UNC\\server\\share\\folder\\readme.txt",
                               PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\?\\UNC\\server\\share\\folder\\readme.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"\\\\server\\share\\folder",
                               PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH | PATHCCH_ENSURE_TRAILING_SLASH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\?\\UNC\\server\\share\\folder\\");

    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), L"\\\\server\\share\\folder", L"readme.txt",
                          PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\?\\UNC\\server\\share\\folder\\readme.txt");

    pszPathOut = NULL;
    hr = PathAllocCanonicalize(L"\\\\server\\share\\folder\\readme.txt", PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    if (pszPathOut)
    {
        ok_wstr(pszPathOut, L"\\\\?\\UNC\\server\\share\\folder\\readme.txt");
        LocalFree(pszPathOut);
    }

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"C:\\folder\\readme.txt",
                               PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\?\\C:\\folder\\readme.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"\\\\server\\share\\folder\\readme.txt", PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\server\\share\\folder\\readme.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"C:/work//notes.txt", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\notes.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"C:\\work\\\\notes.txt", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\notes.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"C:/work//notes.txt", PATHCCH_NONE);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:/work//notes.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"C:/work/./docs/../notes.txt", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\notes.txt");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"//server/share//logs", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\server\\share\\logs");

    hr = PathCchCanonicalizeEx(szPathOut, _countof(szPathOut), L"//server/share//logs",
                              PATHCCH_CANONICALIZE_SLASHES | PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH | PATHCCH_ENSURE_TRAILING_SLASH);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\?\\UNC\\server\\share\\logs\\");

    {
        static const struct
        {
            PCWSTR input, ordinary, extended;
        } prefix_cases[] =
        {
            {L"//", L"\\\\", L"\\\\?\\UNC\\"},
            {L"////server/share", L"\\\\\\server\\share", L"\\\\?\\UNC\\\\server\\share"},
            {L"//?/C:/work", L"\\?\\C:\\work", L"\\?\\C:\\work"},
            {L"\\\\?/C:/work", L"\\?\\C:\\work", L"\\?\\C:\\work"},
            {L"\\\\?\\C:/work", L"C:\\work", L"\\\\?\\C:\\work"},
            {L"//?\\UNC\\server/share", L"\\\\server\\share", L"\\\\?\\UNC\\server\\share"},
            {L"\\\\?\\UNC/server/share", L"\\\\?\\UNC\\server\\share", L"\\\\?\\UNC\\server\\share"},
            {L"\\\\?\\UNC\\\\server/share", L"\\\\\\server\\share", L"\\\\?\\UNC\\\\server\\share"},
            {L"\\\\?\\\\C:\\work", L"\\\\?\\\\C:\\work", L"\\\\?\\\\C:\\work"},
            {L"C:/work/.//data", L"C:\\work\\\\data", L"\\\\?\\C:\\work\\\\data"},
            {L"C:/work/..//data", L"C:\\data", L"\\\\?\\C:\\data"},
            {L"/..///data", L"\\\\data", L"\\\\data"},
            {L"path/..//data", L"\\data", L"\\data"},
            {L"...//data", L"...\\data", L"...\\data"},
            {L"/.//data", L"\\\\data", L"\\\\data"},
        };
        DWORD i, j;
        for (i = 0; i < _countof(prefix_cases); ++i)
        {
            for (j = 0; j < 2; ++j)
            {
                DWORD flags = PATHCCH_CANONICALIZE_SLASHES | (j ? PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH : 0);
                PCWSTR expected = j ? prefix_cases[i].extended : prefix_cases[i].ordinary;
                pszPathOut = NULL;
                hr = PathAllocCanonicalize(prefix_cases[i].input, flags, &pszPathOut);
                ok(hr == S_OK && pszPathOut && !wcscmp(pszPathOut, expected),
                   "Prefix case %lu flags %#lx returned %#lx, %ls; expected %ls\n",
                   i, flags, hr, pszPathOut ? pszPathOut : L"(null)", expected);
                LocalFree(pszPathOut);
            }
        }
    }

    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), L"C:/work", L"/logs", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\logs");

    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), L"C:/work", L"D:/logs//file", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"D:\\logs\\file");

    hr = PathCchCombineEx(szPathOut, _countof(szPathOut), L"//server/share/work", L"/logs", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"\\\\server\\share\\work\\logs");

    hr = StringCchCopyW(szPathOut, _countof(szPathOut), L"C:/work");
    ok_hr(hr, S_OK);
    hr = PathCchAppendEx(szPathOut, _countof(szPathOut), L"/logs", PATHCCH_CANONICALIZE_SLASHES);
    ok_hr(hr, S_OK);
    ok_wstr(szPathOut, L"C:\\work\\logs");

    pszPathOut = NULL;
    hr = PathAllocCanonicalize(L"rel//docs\\logs", PATHCCH_CANONICALIZE_SLASHES, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    if (pszPathOut)
    {
        ok_wstr(pszPathOut, L"rel\\docs\\logs");
        LocalFree(pszPathOut);
    }

    pszPathOut = NULL;
    hr = PathAllocCombine(L"C:/work", L"docs//file", PATHCCH_CANONICALIZE_SLASHES, &pszPathOut);
    ok_hr(hr, S_OK);
    ok(pszPathOut != NULL, "pszPathOut is NULL\n");
    if (pszPathOut)
    {
        ok_wstr(pszPathOut, L"C:\\work\\docs\\file");
        LocalFree(pszPathOut);
    }

    {
        static const struct
        {
            DWORD length;
            BOOL add_slash;
            WCHAR last;
            HRESULT result;
        } cases[] =
        {
            {PATHCCH_MAX_CCH - 8, TRUE, L'x', S_OK},
            {PATHCCH_MAX_CCH - 7, FALSE, L'x', S_OK},
            {PATHCCH_MAX_CCH - 7, TRUE, L'\\', S_OK},
            {PATHCCH_MAX_CCH - 7, TRUE, L'x', HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)},
            {PATHCCH_MAX_CCH - 6, FALSE, L'x', HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)},
        };
        static WCHAR unc[PATHCCH_MAX_CCH] = L"\\\\s\\share\\";
        DWORD i;

        for (i = 0; i < _countof(cases); ++i)
        {
            const DWORD length = cases[i].length;
            const DWORD flags = PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH |
                                (cases[i].add_slash ? PATHCCH_ENSURE_TRAILING_SLASH : 0);
            DWORD j;

            for (j = _countof(L"\\\\s\\share\\") - 1; j < length; ++j)
                unc[j] = L'x';
            unc[length - 1] = cases[i].last;
            unc[length] = 0;
            pszPathOut = NULL;
            hr = PathAllocCanonicalize(unc, flags, &pszPathOut);
            ok(hr == cases[i].result, "UNC length %lu flags %#lx returned %#lx, expected %#lx\n",
               length, flags, hr, cases[i].result);
            if (SUCCEEDED(cases[i].result))
            {
                DWORD expected = length + 6 + (cases[i].add_slash && cases[i].last != L'\\');
                ok(pszPathOut && (DWORD)lstrlenW(pszPathOut) == expected &&
                   !wcsncmp(pszPathOut, L"\\\\?\\UNC\\", 8) &&
                   !wcsncmp(pszPathOut + 8, unc + 2, length - 2) &&
                   (!cases[i].add_slash || pszPathOut[expected - 1] == L'\\'),
                   "UNC length %lu flags %#lx produced an incorrect extended path\n", length, flags);
            }
            else
                ok(!pszPathOut, "UNC length %lu flags %#lx returned a path on failure\n", length, flags);
            LocalFree(pszPathOut);
        }
    }

    {
        const struct
        {
            DWORD length;
            DWORD flags;
            HRESULT result;
            const WCHAR *expected;
        } cases[] =
        {
            { MAX_PATH - 1, PATHCCH_CANONICALIZE_SLASHES, S_OK, L"C:\\x" },
            { MAX_PATH, PATHCCH_CANONICALIZE_SLASHES, S_OK, L"C:\\x" },
            { MAX_PATH + 1, PATHCCH_CANONICALIZE_SLASHES, S_OK, L"C:\\x" },
            { MAX_PATH, PATHCCH_CANONICALIZE_SLASHES | PATHCCH_ALLOW_LONG_PATHS, S_OK, L"C:\\x" },
            { MAX_PATH, PATHCCH_CANONICALIZE_SLASHES | PATHCCH_ENSURE_IS_EXTENDED_LENGTH_PATH, S_OK, L"\\\\?\\C:\\x" },
            { PATHCCH_MAX_CCH - 1, PATHCCH_CANONICALIZE_SLASHES | PATHCCH_ALLOW_LONG_PATHS, S_OK, L"C:\\x" },
            { PATHCCH_MAX_CCH, PATHCCH_CANONICALIZE_SLASHES | PATHCCH_ALLOW_LONG_PATHS,
              HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), NULL },
        };
        static WCHAR path[PATHCCH_MAX_CCH + 1];
        DWORD i;

        path[0] = L'C';
        path[1] = L':';
        for (i = 0; i < _countof(cases); ++i)
        {
            DWORD length = cases[i].length;
            DWORD j;

            for (j = 2; j < length - 1; ++j)
                path[j] = j % 2 ? L'/' : L'\\';
            path[length - 1] = L'x';
            path[length] = 0;
            pszPathOut = NULL;
            hr = PathAllocCanonicalize(path, cases[i].flags, &pszPathOut);
            ok(hr == cases[i].result, "length %lu flags %#lx returned %08lx, expected %08lx\n",
               length, cases[i].flags, hr, cases[i].result);
            if (cases[i].expected)
                ok(pszPathOut && !lstrcmpW(pszPathOut, cases[i].expected), "length %lu flags %#lx did not collapse\n",
                   length, cases[i].flags);
            else
                ok(!pszPathOut, "length %lu flags %#lx produced an output on failure\n", length, cases[i].flags);
            LocalFree(pszPathOut);
        }
    }
}

/* EOF */
