/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test copying items out of a zip folder with IFileOperation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <shobjidl.h>

#define ZIP_FILE_SIZE 61
#define NESTED_FILE_SIZE 68

class CCopySink : public IFileOperationProgressSink
{
public:
    UINT m_Pre, m_Post, m_Nested, m_Other, m_Total, m_Done;
    WCHAR m_Name[MAX_PATH];
    HRESULT m_Result;

    CCopySink() : m_Pre(0), m_Post(0), m_Nested(0), m_Other(0), m_Total(0), m_Done(0), m_Result(E_FAIL) { m_Name[0] = UNICODE_NULL; }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid != IID_IUnknown && riid != IID_IFileOperationProgressSink)
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        *ppv = static_cast<IFileOperationProgressSink*>(this);
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP StartOperations() override { return S_OK; }
    STDMETHODIMP FinishOperations(HRESULT hr) override { m_Result = hr; return S_OK; }
    STDMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { ++m_Other; return S_OK; }
    STDMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { ++m_Other; return S_OK; }
    STDMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { ++m_Other; return S_OK; }
    STDMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { ++m_Other; return S_OK; }
    STDMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { ++m_Pre; return S_OK; }
    STDMETHODIMP PostCopyItem(DWORD dwFlags, IShellItem*, IShellItem*, LPCWSTR pszName, HRESULT hr, IShellItem *psiNew) override
    {
        ok_hr(hr, S_OK);
        ok(psiNew != NULL, "The copied item is missing\n");
        if (dwFlags & 0x1000)
            ++m_Nested;
        else
            StringCchCopyW(m_Name, _countof(m_Name), pszName);
        ++m_Post;
        return S_OK;
    }
    STDMETHODIMP PreDeleteItem(DWORD, IShellItem*) override { ++m_Other; return S_OK; }
    STDMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT, IShellItem*) override { ++m_Other; return S_OK; }
    STDMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { ++m_Other; return S_OK; }
    STDMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { ++m_Other; return S_OK; }
    STDMETHODIMP UpdateProgress(UINT Total, UINT Done) override
    {
        ok(Done <= Total, "%u of %u is done\n", Done, Total);
        m_Total = Total;
        m_Done = Done;
        return S_OK;
    }
    STDMETHODIMP ResetTimer() override { return S_OK; }
    STDMETHODIMP PauseTimer() override { return S_OK; }
    STDMETHODIMP ResumeTimer() override { return S_OK; }
};

static void CheckFile(PCWSTR Folder, PCWSTR Name, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Data = { 0 };
    SYSTEMTIME Time = { 0 };

    PathCombineW(Path, Folder, Name);
    BOOL Found = GetFileAttributesExW(Path, GetFileExInfoStandard, &Data);
    ok(Found, "%S was not copied\n", Name);
    ok(Data.nFileSizeLow == Size, "%S has %lu bytes, expected %lu\n", Name, Data.nFileSizeLow, Size);
    FileTimeToSystemTime(&Data.ftLastWriteTime, &Time);
    ok(Time.wYear == 2020, "%S was written in %u\n", Name, Time.wYear);
    DeleteFileW(Path);
}

static void CopyOut(PCWSTR Zip, PCWSTR Item, PCWSTR Folder, PCWSTR Name, PCWSTR Reported, UINT Items, UINT Nested)
{
    CComPtr<IFileOperation> Operation;
    CComPtr<IShellItem> Source, Target;
    WCHAR Path[MAX_PATH];
    BOOL Aborted = TRUE;
    CCopySink Sink;
    DWORD Cookie;

    PathCombineW(Path, Zip, Item);
    ok_hr(CoCreateInstance(CLSID_FileOperation, NULL, CLSCTX_ALL, IID_PPV_ARG(IFileOperation, &Operation)), S_OK);
    ok_hr(SHCreateItemFromParsingName(Path, NULL, IID_PPV_ARG(IShellItem, &Source)), S_OK);
    ok_hr(SHCreateItemFromParsingName(Folder, NULL, IID_PPV_ARG(IShellItem, &Target)), S_OK);
    if (!Operation || !Source || !Target)
    {
        skip("Cannot copy %S\n", Item);
        return;
    }

    ok_hr(Operation->SetOperationFlags(FOF_NO_UI), S_OK);
    ok_hr(Operation->Advise(&Sink, &Cookie), S_OK);
    ok_hr(Operation->CopyItem(Source, Target, Name, NULL), S_OK);
    ok_hr(Operation->PerformOperations(), S_OK);
    ok_hr(Operation->GetAnyOperationsAborted(&Aborted), S_OK);
    ok(!Aborted, "Copying %S was aborted\n", Item);
    ok_hr(Sink.m_Result, S_OK);
    ok(Sink.m_Pre == Items && Sink.m_Post == Items, "%S: %u calls before and %u after a copy, expected %u\n", Item, Sink.m_Pre, Sink.m_Post, Items);
    ok(Sink.m_Nested == Nested, "%S: %u nested items, expected %u\n", Item, Sink.m_Nested, Nested);
    ok(!lstrcmpW(Sink.m_Name, Reported), "%S: the copy was reported as %S, expected %S\n", Item, Sink.m_Name, Reported);
    ok(Sink.m_Total != 0 && Sink.m_Done == Sink.m_Total, "%S: %u of %u was done at the end\n", Item, Sink.m_Done, Sink.m_Total);
    ok(Sink.m_Other == 0, "%S: %u other calls\n", Item, Sink.m_Other);
}

START_TEST(FileOperation)
{
    WCHAR Zip[MAX_PATH], Folder[MAX_PATH], Path[MAX_PATH];
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok_hr(hr, S_OK);
    if (!extract_resource(Zip, MAKEINTRESOURCEW(IDR_ZIP_TEST_FILE), NULL))
        return;
    StringCchPrintfW(Folder, _countof(Folder), L"%s.out", Zip);
    ok(CreateDirectoryW(Folder, NULL), "CreateDirectory failed: %lu\n", GetLastError());

    CopyOut(Zip, L"test_file_for_zip.txt", Folder, NULL, L"test_file_for_zip.txt", 1, 0);
    CopyOut(Zip, L"test_file_for_zip.txt", Folder, NULL, L"test_file_for_zip.txt", 1, 0);
    CheckFile(Folder, L"test_file_for_zip.txt", ZIP_FILE_SIZE);
    CopyOut(Zip, L"test_file_for_zip.txt", Folder, L"renamed.txt", L"test_file_for_zip.txt", 1, 0);
    CheckFile(Folder, L"renamed.txt", ZIP_FILE_SIZE);
    CopyOut(Zip, L"folder_1", Folder, L"other", L"other", 2, 1);
    CheckFile(Folder, L"other\\test_file_for_zip.txt", NESTED_FILE_SIZE);

    PathCombineW(Path, Folder, L"other");
    RemoveDirectoryW(Path);
    ok(RemoveDirectoryW(Folder), "Other files were copied: %lu\n", GetLastError());
    DeleteFileW(Zip);
    CoUninitialize();
}
