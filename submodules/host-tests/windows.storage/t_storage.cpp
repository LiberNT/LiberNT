/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder as a storage: its elements are opened, copied, moved and deleted inside it only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

static void MakeTree(void)
{
    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\a.txt", FILE_ATTRIBUTE_ARCHIVE, 7);
    AddFile(L"C:\\dir\\sub", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub\\deep", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub\\deep\\b.txt", FILE_ATTRIBUTE_ARCHIVE, 8);
    AddFile(L"C:\\to", FILE_ATTRIBUTE_DIRECTORY, 0);
}

static void Elements(void)
{
    static const WCHAR *const Bad[] = { L"", L"a\\b", L"C:", L"a*", L"a?" };
    CComPtr<CFSFolder> Folder, Empty;
    CComPtr<IStream> Stream;
    CComPtr<IStorage> Storage;
    CComPtr<IEnumSTATSTG> Items, Copy;
    STATSTG Stat[4];
    ULONG Fetched;
    WCHAR Long[TEXT_ROOM];

    MakeTree();
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    for (unsigned Index = 0; Index < _countof(Bad); Index++)
    {
        HOST_CHECK_MSG(Folder->DestroyElement(Bad[Index]) == STG_E_INVALIDNAME, "name %u", Index);
        HOST_CHECK_MSG(Folder->OpenStream(Bad[Index], NULL, STGM_READ, 0, &Stream) == STG_E_INVALIDNAME, "name %u", Index);
        HOST_CHECK_MSG(Folder->OpenStorage(Bad[Index], NULL, STGM_READ, NULL, 0, &Storage) == STG_E_INVALIDNAME, "name %u", Index);
        HOST_CHECK_MSG(Folder->RenameElement(L"none", Bad[Index]) == STG_E_INVALIDNAME, "name %u", Index);
    }
    HOST_CHECK(Folder->DestroyElement(Repeat(Long, L"n", 'n', 400)) == STG_E_INVALIDNAME);
    HOST_CHECK(Folder->DestroyElement(NULL) == STG_E_INVALIDPOINTER);
    HOST_CHECK(Folder->OpenStream(L"a.txt", NULL, STGM_READ, 0, &Stream) == S_OK && !wcscmp(Asked.StreamPath, L"C:\\dir\\a.txt"));
    Stream.Release();
    HOST_CHECK(Folder->OpenStream(L"none", NULL, STGM_READ, 0, &Stream) == STG_E_FILENOTFOUND && !Stream);
    HOST_CHECK(Folder->OpenStream(L"sub", NULL, STGM_READ, 0, &Stream) == STG_E_FILENOTFOUND && !Stream);
    HOST_CHECK(Folder->CreateStream(L"new", STGM_WRITE, 0, 0, &Stream) == S_OK && FindHostFile(L"C:\\dir\\new"));
    Stream.Release();
    HOST_CHECK(Folder->OpenStorage(L"a.txt", NULL, STGM_READ, NULL, 0, &Storage) == STG_E_FILENOTFOUND && !Storage);
    HOST_CHECK(Folder->OpenStorage(L"sub", NULL, STGM_READ, NULL, 0, &Storage) == S_OK);
    HOST_CHECK(Storage->Stat(Stat, STATFLAG_DEFAULT) == S_OK && Stat->type == STGTY_STORAGE && !wcscmp(Stat->pwcsName, L"sub"));
    CoTaskMemFree(Stat->pwcsName);
    Storage.Release();
    HOST_CHECK(Folder->CreateStorage(L"sub", STGM_READWRITE, 0, 0, &Storage) == STG_E_FILEALREADYEXISTS);
    HOST_CHECK(Folder->CreateStorage(L"sub", STGM_READWRITE | STGM_CREATE, 0, 0, &Storage) == S_OK);
    Storage.Release();
    HOST_CHECK(Folder->RenameElement(L"new", L"newer") == S_OK && FindHostFile(L"C:\\dir\\newer"));
    HOST_CHECK(Folder->RenameElement(L"new", L"other") == STG_E_FILENOTFOUND);
    FILETIME Time = { 1, 2 };
    HOST_CHECK(Folder->SetElementTimes(L"a.txt", NULL, NULL, &Time) == S_OK);
    HOST_CHECK(FindHostFile(L"C:\\dir\\a.txt")->Written.dwHighDateTime == 2);

    HOST_CHECK(Folder->EnumElements(0, NULL, 0, &Items) == S_OK);
    HOST_CHECK(Items->Next(1, Stat, NULL) == S_OK && !wcscmp(Stat->pwcsName, L"a.txt") && Stat->type == STGTY_STREAM &&
               Stat->cbSize.QuadPart == 7);
    CoTaskMemFree(Stat->pwcsName);
    HOST_CHECK(Items->Clone(&Copy) == S_OK);
    HOST_CHECK(Copy->Next(4, Stat, &Fetched) == S_FALSE && Fetched == 2 && !wcscmp(Stat->pwcsName, L"sub") &&
               Stat->type == STGTY_STORAGE);
    CoTaskMemFree(Stat[0].pwcsName);
    CoTaskMemFree(Stat[1].pwcsName);
    HOST_CHECK(Items->Skip(2) == S_OK && Items->Skip(1) == S_FALSE && Items->Reset() == S_OK);
    HOST_CHECK(Items->Next(1, Stat, NULL) == S_OK && !wcscmp(Stat->pwcsName, L"a.txt"));
    CoTaskMemFree(Stat->pwcsName);
    Items.Release();
    Copy.Release();

    HOST_CHECK(ShellObjectCreator(Empty) == S_OK);
    HOST_CHECK(Empty->EnumElements(0, NULL, 0, &Items) == E_UNEXPECTED);
    HOST_CHECK(Empty->DestroyElement(L"a") == E_UNEXPECTED);
    HOST_CHECK(Empty->Stat(Stat, STATFLAG_DEFAULT) == E_UNEXPECTED);
    Empty.Release();
    Folder.Release();
    Forget();
}

static void CopyAndMove(void)
{
    WCHAR Kept[] = L"a.txt";
    LPOLESTR Exclude[] = { Kept, NULL };
    CComPtr<CFSFolder> Folder, Target;

    MakeTree();
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK && NewFolder(L"C:\\to", Target) == S_OK);
    HOST_CHECK(Folder->CopyTo(1, &IID_IStorage, NULL, Target) == S_OK && !FindHostFile(L"C:\\to\\sub"));
    HOST_CHECK(Folder->CopyTo(0, NULL, Exclude, Target) == S_OK);
    HOST_CHECK(!FindHostFile(L"C:\\to\\a.txt") && FindHostFile(L"C:\\to\\sub\\deep\\b.txt"));
    HOST_CHECK(FindHostFile(L"C:\\to\\sub\\deep\\b.txt") && FindHostFile(L"C:\\to\\sub\\deep\\b.txt")->Size == 8);
    HOST_CHECK(Folder->MoveElementTo(L"a.txt", Target, L"c.txt", STGMOVE_COPY) == S_OK);
    HOST_CHECK(FindHostFile(L"C:\\to\\c.txt") && FindHostFile(L"C:\\dir\\a.txt"));
    HOST_CHECK(Folder->MoveElementTo(L"a.txt", Target, L"d.txt", STGMOVE_MOVE) == S_OK);
    HOST_CHECK(FindHostFile(L"C:\\to\\d.txt") && !FindHostFile(L"C:\\dir\\a.txt"));
    HOST_CHECK(Folder->MoveElementTo(L"none", Target, L"e", STGMOVE_MOVE) == STG_E_FILENOTFOUND);
    Folder.Release();
    Target.Release();
    Forget();
}

/* A deleted folder takes what is below it along, but not what a link in it leads to */
static void Deletion(void)
{
    CComPtr<CFSFolder> Folder;

    MakeTree();
    AddFile(L"C:\\dir\\link", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT, 0);
    AddFile(L"C:\\dir\\link\\elsewhere.txt", FILE_ATTRIBUTE_ARCHIVE, 1);
    AddFile(L"C:\\dir\\sub\\link", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT, 0);
    AddFile(L"C:\\dir\\sub\\link\\elsewhere.txt", FILE_ATTRIBUTE_ARCHIVE, 1);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(Folder->DestroyElement(L"a.txt") == S_OK && !FindHostFile(L"C:\\dir\\a.txt"));
    HOST_CHECK(Folder->DestroyElement(L"a.txt") == STG_E_FILENOTFOUND);
    HOST_CHECK(Folder->DestroyElement(L"link") == S_OK && !FindHostFile(L"C:\\dir\\link"));
    HOST_CHECK(FindHostFile(L"C:\\dir\\link\\elsewhere.txt"));
    HOST_CHECK(Folder->DestroyElement(L"sub") == S_OK);
    HOST_CHECK(!FindHostFile(L"C:\\dir\\sub") && !FindHostFile(L"C:\\dir\\sub\\deep\\b.txt"));
    HOST_CHECK(FindHostFile(L"C:\\dir\\sub\\link\\elsewhere.txt"));
    Folder.Release();
    Forget();
}

int main(void)
{
    Elements();
    CopyAndMove();
    Deletion();
    return HOST_CHECK_DONE();
}
