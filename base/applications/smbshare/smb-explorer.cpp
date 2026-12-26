/*
 * PROJECT:     LiberNT SMB Share
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Browse SMB shares in Explorer
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#include "smb-session.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wincred.h>
#include <fcntl.h>
#include <stdint.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/libsmb2-share-enum.h>
#include <smb2/smb2-errors.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace {
const CLSID FolderClass = {0x47cf339f, 0x7a55, 0x47be, {0xa5, 0x71, 0x65, 0x29, 0xa0, 0x7d, 0x96, 0x49}};
constexpr WCHAR ClassKey[] = L"Software\\Classes\\CLSID\\{47CF339F-7A55-47BE-A571-6529A07D9649}";
constexpr WCHAR NamespaceKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\"
                                  L"{47CF339F-7A55-47BE-A571-6529A07D9649}";
constexpr WCHAR ProfileKey[] = L"Software\\LiberNT\\SmbExplorer";
constexpr WCHAR FolderName[] = L"SMB Share";
constexpr WCHAR ServerPrefix[] = L"server:";
std::atomic<long> objectCount{0};
HMODULE module;

class Lifetime {
    std::atomic<ULONG> refs{1};
protected:
    Lifetime() { ++objectCount; }
    ~Lifetime() { --objectCount; }
    ULONG retain() { return ++refs; }
    template<class T> ULONG release(T *object) {
        ULONG count = --refs;
        if (!count) delete object;
        return count;
    }
};

constexpr size_t MaxName = 255;
struct Entry {
    std::wstring name;
    ULONGLONG size = 0;
    bool folder = false;
    GUID profile = {};
    bool server = false;
};

bool valid_server(const std::wstring &name) {
    if (name.empty() || name.size() > 253 || name.front() == L'.' || name.front() == L'-') return false;
    if (name.back() == L'-') return false;
    for (WCHAR c : name) {
        if (!(c >= L'a' && c <= L'z') && !(c >= L'A' && c <= L'Z') &&
            !(c >= L'0' && c <= L'9') && c != L'.' && c != L'-' && c != L'_') return false;
    }
    return true;
}

bool valid_name(const std::wstring &name) {
    if (name.empty() || name.size() > MaxName || name == L"." || name == L".." ||
        name.back() == L'.' || name.back() == L' ' || name.find_first_of(L"\\/:*?\"<>|") != name.npos)
        return false;
    for (WCHAR c : name) if (c < 32 || c == 127) return false;
    // The shell may resolve these as DOS devices when publishing a virtual file.
    auto base = name.substr(0, name.find(L'.'));
    while (!base.empty() && base.back() == L' ') base.pop_back();
    const WCHAR *reserved[] = {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"};
    for (auto value : reserved) if (!_wcsicmp(base.c_str(), value)) return false;
    if (base.size() == 4 && (!_wcsnicmp(base.c_str(), L"COM", 3) || !_wcsnicmp(base.c_str(), L"LPT", 3))) {
        WCHAR digit = base[3];
        if ((digit >= L'0' && digit <= L'9') || digit == 0xb9 || digit == 0xb2 || digit == 0xb3)
            return false;
    }
    return true;
}

// Each item contains a size, a directory flag, a profile ID and a UTF-16 name. Copy the
// size through memcpy because PIDLs may be aligned to only two bytes.
constexpr size_t ItemHeader = sizeof(USHORT) * 2 + sizeof(ULONGLONG) + sizeof(GUID);

PITEMID_CHILD make_item(const Entry &entry) {
    USHORT bytes = static_cast<USHORT>(ItemHeader + (entry.name.size() + 1) * sizeof(WCHAR));
    auto item = static_cast<PITEMID_CHILD>(CoTaskMemAlloc(bytes + sizeof(USHORT)));
    if (!item) return nullptr;
    memset(item, 0, bytes + sizeof(USHORT));
    auto data = reinterpret_cast<BYTE *>(item);
    USHORT folder = entry.server ? 2 : entry.folder;
    memcpy(data, &bytes, sizeof(bytes));
    memcpy(data + sizeof(bytes), &folder, sizeof(folder));
    memcpy(data + sizeof(bytes) + sizeof(folder), &entry.size, sizeof(entry.size));
    memcpy(data + ItemHeader - sizeof(GUID), &entry.profile, sizeof(GUID));
    memcpy(data + ItemHeader, entry.name.c_str(), (entry.name.size() + 1) * sizeof(WCHAR));
    return item;
}

bool read_item(PCUIDLIST_RELATIVE item, REFGUID profile, Entry &entry) {
    if (!item || item->mkid.cb < ItemHeader + 2 * sizeof(WCHAR) ||
        item->mkid.cb > ItemHeader + (MaxName + 1) * sizeof(WCHAR) || item->mkid.cb % sizeof(WCHAR))
        return false;
    auto data = reinterpret_cast<const BYTE *>(item);
    USHORT folder;
    WCHAR name[MaxName + 1];
    size_t length = (item->mkid.cb - ItemHeader) / sizeof(WCHAR);
    memcpy(&folder, data + sizeof(USHORT), sizeof(folder));
    memcpy(&entry.size, data + sizeof(USHORT) * 2, sizeof(entry.size));
    memcpy(&entry.profile, data + ItemHeader - sizeof(GUID), sizeof(GUID));
    memcpy(name, data + ItemHeader, length * sizeof(WCHAR));
    if (folder > 2 || name[length - 1] || wcslen(name) != length - 1) return false;
    entry.name.assign(name, length - 1);
    entry.folder = folder != 0;
    entry.server = folder == 2;
    if (entry.server) return entry.profile == FolderClass && valid_server(entry.name);
    return entry.profile == profile && valid_name(entry.name);
}

PCUIDLIST_RELATIVE next_item(PCUIDLIST_RELATIVE item) {
    return reinterpret_cast<PCUIDLIST_RELATIVE>(reinterpret_cast<const BYTE *>(item) + item->mkid.cb);
}

std::wstring append_path(const std::wstring &directory, const std::wstring &name) {
    return directory.empty() ? name : directory + L"/" + name;
}

HRESULT shell_string(const std::wstring &text, STRRET *result) {
    result->uType = STRRET_WSTR;
    return SHStrDupW(text.c_str(), &result->pOleStr);
}

struct Profile {
    std::wstring server, share, account;
    GUID identity = {};
    bool encrypt = false;
    bool serverView = false;
    bool present() const { return !server.empty() && (serverView || !share.empty()); }
    std::wstring target() const { return L"\\\\" + server + (serverView ? L"" : L"\\" + share); }
    bool operator==(const Profile &other) const {
        return identity == other.identity && server == other.server && share == other.share &&
               account == other.account && encrypt == other.encrypt && serverView == other.serverView;
    }
};

Profile read_profile() {
    Profile result;
    WCHAR value[2048] = {};
    DWORD bytes = sizeof(value);
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, ProfileKey, 0, KEY_QUERY_VALUE, &key)) return result;
    DWORD type = 0;
    LONG status = RegQueryValueExW(key, L"Target", nullptr, &type, reinterpret_cast<BYTE *>(value), &bytes);
    RegCloseKey(key);
    if (status || type != REG_SZ || bytes < sizeof(WCHAR) || bytes >= sizeof(value) || bytes % sizeof(WCHAR))
        return result;
    std::wstring text(value);
    size_t first = text.find(L'\n');
    size_t second = first == text.npos ? text.npos : text.find(L'\n', first + 1);
    size_t third = second == text.npos ? text.npos : text.find(L'\n', second + 1);
    size_t last = third == text.npos ? text.npos : text.find(L'\n', third + 1);
    if (last == text.npos || last != third + 2 ||
        FAILED(CLSIDFromString(text.c_str() + last + 1, &result.identity))) return result;
    result.server = text.substr(0, first);
    result.share = text.substr(first + 1, second - first - 1);
    result.account = text.substr(second + 1, third - second - 1);
    result.encrypt = text[third + 1] == L'1';
    if (!smb_valid_share_part(result.server.c_str()) || !smb_valid_share_part(result.share.c_str())) return {};
    return result;
}

Profile server_profile(const std::wstring &server) {
    Profile profile;
    profile.server = server;
    profile.share = L"IPC$";
    profile.identity = FolderClass;
    profile.serverView = true;
    return profile;
}

struct Tree;

struct Session : Lifetime {
    Profile profile;
    std::mutex lock;
    smb2_context *ctx = nullptr;
    uint32_t initialTree = 0;
    std::map<std::wstring, std::weak_ptr<Tree>> trees;
    std::atomic<bool> active{false};
    bool started = false;
    ~Session() {
        if (ctx) smb2_destroy_context(ctx);
        if (started) WSACleanup();
    }

    bool serves(const Profile &target) const {
        return active && (profile == target || (profile.serverView && !target.serverView &&
            profile.identity == target.identity && profile.server == target.server &&
            profile.account == target.account && profile.encrypt == target.encrypt));
    }

    int request(smb2_pdu *pdu, struct smb_connection_result &result) {
        if (!pdu) return -1;
        smb2_queue_pdu(ctx, pdu);
        int status = smb_wait_for_connection(ctx, &result);
        if (!result.complete) {
            // Destroy the queued request before its callback storage goes out of scope.
            active = false;
            smb2_destroy_context(ctx);
            ctx = nullptr;
        }
        return status;
    }
};

struct Tree {
    std::shared_ptr<Session> session;
    std::wstring share;
    uint32_t id = 0;
    bool owns = false;

    bool select() const {
        return session->ctx && smb2_select_tree_id(session->ctx, id) == 0;
    }

    ~Tree() {
        if (!owns) return;
        std::lock_guard<std::mutex> lock(session->lock);
        if (!select()) return;
        struct smb_connection_result result{};
        auto pdu = smb2_cmd_tree_disconnect_async(session->ctx, smb_connection_finished, &result);
        session->request(pdu, result);
    }
};

std::mutex activeLock;
std::weak_ptr<Session> activeSession;

std::shared_ptr<Session> find_session(const Profile &profile) {
    std::lock_guard<std::mutex> lock(activeLock);
    auto session = activeSession.lock();
    return session && session->serves(profile) ? session : nullptr;
}

HRESULT connect_profile(HWND parent, const Profile &profile, std::shared_ptr<Session> &session) {
    if (!profile.present()) return HRESULT_FROM_WIN32(ERROR_BAD_NET_NAME);
    if ((session = find_session(profile))) return S_OK;
    if (!parent) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    std::wstring target = profile.target();
    std::wstring prompt = L"Enter the account for " + target;
    CREDUI_INFOW info{sizeof(info), parent, prompt.c_str(), FolderName, nullptr};
    WCHAR user[CREDUI_MAX_USERNAME_LENGTH + 1] = {};
    WCHAR password[CREDUI_MAX_PASSWORD_LENGTH + 1] = {};
    wcsncpy(user, profile.account.c_str(), ARRAYSIZE(user) - 1);
    auto connected = std::make_shared<Session>();
    connected->profile = profile;
    DWORD status = CredUIPromptForCredentialsW(&info, target.c_str(), nullptr, 0, user, ARRAYSIZE(user),
        password, ARRAYSIZE(password), nullptr,
        CREDUI_FLAGS_GENERIC_CREDENTIALS | CREDUI_FLAGS_ALWAYS_SHOW_UI | CREDUI_FLAGS_DO_NOT_PERSIST);
    if (!status) {
        WSADATA data;
        connected->started = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        char error[512] = "Could not initialize Windows networking.";
        // CredUI may prepend the display target to an unqualified username.
        const WCHAR *account = user;
        if (!wcsncmp(user, target.c_str(), target.size()) && user[target.size()] == L'\\')
            account += target.size() + 1;
        if (connected->started)
            connected->ctx = smb_connect_share(profile.server.c_str(), profile.share.c_str(), account,
                                               password, profile.encrypt, error, sizeof(error));
        SecureZeroMemory(password, sizeof(password));
        if (!connected->ctx || smb2_get_tree_id_for_pdu(connected->ctx, nullptr, &connected->initialTree) < 0) {
            WCHAR message[512] = L"Could not connect to the SMB share.";
            MultiByteToWideChar(CP_UTF8, 0, error, -1, message, ARRAYSIZE(message));
            MessageBoxW(parent, message, FolderName, MB_ICONERROR);
            return HRESULT_FROM_WIN32(ERROR_CONNECTION_UNAVAIL);
        }
        smb2_set_password(connected->ctx, nullptr);
        connected->active = true;
    }
    SecureZeroMemory(password, sizeof(password));
    if (status) return HRESULT_FROM_WIN32(status);
    {
        std::lock_guard<std::mutex> lock(activeLock);
        activeSession = connected;
    }
    session = std::move(connected);
    return S_OK;
}

using Utf8 = std::unique_ptr<char, decltype(&free)>;

HRESULT open_tree(const std::shared_ptr<Session> &session, const Profile &profile, std::shared_ptr<Tree> &out) {
    auto tree = std::make_shared<Tree>();
    tree->session = session;
    tree->share = profile.share;
    std::lock_guard<std::mutex> lock(session->lock);
    if (!session->ctx) return HRESULT_FROM_WIN32(ERROR_CONNECTION_UNAVAIL);
    auto &slot = session->trees[profile.share];
    if (auto existing = slot.lock()) {
            out = std::move(existing);
            return S_OK;
    }
    tree->id = session->initialTree;
    if (profile.share != session->profile.share) {
        if (smb2_select_tree_id(session->ctx, session->initialTree) < 0) return E_FAIL;
        Utf8 fullPath(smb_utf8(profile.target().c_str()), free);
        if (!fullPath) return E_OUTOFMEMORY;
        std::unique_ptr<smb2_utf16, decltype(&free)> path(smb2_utf8_to_utf16(fullPath.get()), free);
        if (!path || path->len > UINT16_MAX / sizeof(uint16_t)) return E_INVALIDARG;
        smb2_tree_connect_request request{};
        request.path = path->val;
        request.path_length = static_cast<uint16_t>(path->len * sizeof(uint16_t));
        struct smb_connection_result result{};
        auto pdu = smb2_cmd_tree_connect_async(session->ctx, &request, smb_connection_finished, &result);
        auto status = static_cast<uint32_t>(session->request(pdu, result));
        if (status == SMB2_STATUS_ACCESS_DENIED) return HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
        if (status || smb2_get_tree_id_for_pdu(session->ctx, nullptr, &tree->id) < 0 ||
            tree->id == session->initialTree) return HRESULT_FROM_WIN32(ERROR_BAD_NET_NAME);
        tree->owns = true;
    }
    slot = tree;
    out = std::move(tree);
    return S_OK;
}

HRESULT list_directory(const Tree &tree, const std::wstring &directory, std::vector<Entry> &out) {
    auto &session = *tree.session;
    Utf8 path(smb_utf8(directory.c_str()), free);
    if (!path) return E_INVALIDARG;
    std::lock_guard<std::mutex> lock(session.lock);
    if (!tree.select()) return HRESULT_FROM_WIN32(ERROR_CONNECTION_UNAVAIL);
    auto dir = smb2_opendir(session.ctx, path.get());
    if (!dir) return HRESULT_FROM_WIN32(ERROR_BAD_NETPATH);
    struct Directory {
        smb2_context *ctx;
        smb2dir *handle;
        ~Directory() { smb2_closedir(ctx, handle); }
    } close{session.ctx, dir};
    while (auto item = smb2_readdir(session.ctx, dir)) {
        if (item->st.smb2_type != SMB2_TYPE_FILE && item->st.smb2_type != SMB2_TYPE_DIRECTORY) continue;
        WCHAR name[MaxName + 1];
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, item->name, -1, name, ARRAYSIZE(name))) continue;
        if (valid_name(name))
            out.push_back({name, item->st.smb2_size, item->st.smb2_type == SMB2_TYPE_DIRECTORY, session.profile.identity});
    }
    return S_OK;
}

HRESULT list_shares(const Tree &tree, std::vector<Entry> &out) {
    auto &session = *tree.session;
    std::lock_guard<std::mutex> lock(session.lock);
    if (!tree.select()) return HRESULT_FROM_WIN32(ERROR_CONNECTION_UNAVAIL);
    auto reply = smb2_share_enum_sync(session.ctx, SMB2_SHARE_INFO_1);
    if (!reply) return HRESULT_FROM_WIN32(ERROR_BAD_NETPATH);
    struct ShareInfo {
        smb2_context *ctx;
        smb2_share_enum_reply *reply;
        ~ShareInfo() { smb2_free_data(ctx, reply); }
    } cleanup{session.ctx, reply};
    if (reply->level != SMB2_SHARE_INFO_1 || (reply->entries_read && !reply->share_info.info_1)) return E_FAIL;
    for (uint32_t i = 0; i < reply->entries_read; ++i) {
        const auto &share = reply->share_info.info_1[i];
        if (share.type != SMB2_SHARE_TYPE_DISKTREE || !share.netname) continue;
        WCHAR name[MaxName + 1];
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, share.netname, -1, name, ARRAYSIZE(name))) continue;
        if (valid_name(name)) out.push_back({name, 0, true, session.profile.identity});
    }
    return S_OK;
}

class Enumerator final : public IEnumIDList, private Lifetime {
    std::shared_ptr<const std::vector<Entry>> entries;
    size_t position;
public:
    explicit Enumerator(std::shared_ptr<const std::vector<Entry>> list, size_t start = 0)
        : entries(std::move(list)), position(start) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IEnumIDList) return E_NOINTERFACE;
        *out = static_cast<IEnumIDList *>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE Next(ULONG count, PITEMID_CHILD *items, ULONG *fetched) override {
        if (!items || (count != 1 && !fetched)) return E_POINTER;
        ULONG n = 0;
        if (fetched) *fetched = 0;
        while (n < count && position + n < entries->size()) {
            items[n] = make_item((*entries)[position + n]);
            if (!items[n]) {
                while (n) CoTaskMemFree(items[--n]);
                return E_OUTOFMEMORY;
            }
            ++n;
        }
        position += n;
        if (fetched) *fetched = n;
        return n == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG count) override {
        size_t skipped = (std::min)(size_t(count), entries->size() - position);
        position += skipped;
        return skipped == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override { position = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(IEnumIDList **out) override {
        *out = new (std::nothrow) Enumerator(entries, position);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
};

class RemoteStream final : public IStream, private Lifetime {
    std::shared_ptr<Tree> tree;
    smb2fh *file;
    ULONGLONG size, position = 0;
public:
    RemoteStream(std::shared_ptr<Tree> share, smb2fh *handle, ULONGLONG length)
        : tree(std::move(share)), file(handle), size(length) {}
    ~RemoteStream() {
        auto &session = tree->session;
        std::lock_guard<std::mutex> lock(session->lock);
        if (tree->select()) smb2_close(session->ctx, file);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_ISequentialStream && iid != IID_IStream) return E_NOINTERFACE;
        *out = static_cast<IStream *>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE Read(void *buffer, ULONG count, ULONG *received) override {
        if (received) *received = 0;
        if (count && !buffer) return STG_E_INVALIDPOINTER;
        auto &session = tree->session;
        std::lock_guard<std::mutex> lock(session->lock);
        if (!tree->select()) return STG_E_READFAULT;
        ULONG done = 0;
        const uint32_t chunk = smb2_get_max_read_size(session->ctx);
        if (count && !chunk) return STG_E_READFAULT;
        while (done < count && position < size) {
            uint32_t request = static_cast<uint32_t>((std::min)(size - position,
                ULONGLONG((std::min)(chunk, uint32_t(count - done)))));
            int length = smb2_pread(session->ctx, file, static_cast<uint8_t *>(buffer) + done, request, position);
            if (length <= 0 || uint32_t(length) > request) return STG_E_READFAULT;
            done += length;
            position += length;
            if (received) *received = done;
        }
        return done == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Write(const void *, ULONG, ULONG *) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER *result) override {
        std::lock_guard<std::mutex> lock(tree->session->lock);
        ULONGLONG base;
        switch (origin) {
        case STREAM_SEEK_SET: base = 0; break;
        case STREAM_SEEK_CUR: base = position; break;
        case STREAM_SEEK_END: base = size; break;
        default: return STG_E_INVALIDFUNCTION;
        }
        ULONGLONG magnitude = move.QuadPart < 0 ? 0 - ULONGLONG(move.QuadPart) : ULONGLONG(move.QuadPart);
        if ((move.QuadPart < 0 && magnitude > base) || (move.QuadPart >= 0 && magnitude > UINT64_MAX - base))
            return STG_E_INVALIDFUNCTION;
        position = move.QuadPart < 0 ? base - magnitude : base + magnitude;
        if (result) result->QuadPart = position;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream *dest, ULARGE_INTEGER count, ULARGE_INTEGER *read,
                                     ULARGE_INTEGER *written) override {
        if (read) read->QuadPart = 0;
        if (written) written->QuadPart = 0;
        if (!dest) return STG_E_INVALIDPOINTER;
        BYTE buffer[32768];
        while (count.QuadPart) {
            ULONG got, sent = 0;
            HRESULT hr = Read(buffer, static_cast<ULONG>((std::min)(count.QuadPart, ULONGLONG(sizeof(buffer)))), &got);
            if (read) read->QuadPart += got;
            if (FAILED(hr)) return hr;
            if (!got) return S_FALSE;
            hr = dest->Write(buffer, got, &sent);
            if (written) written->QuadPart += sent;
            if (FAILED(hr) || sent != got) return FAILED(hr) ? hr : STG_E_MEDIUMFULL;
            count.QuadPart -= got;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG *result, DWORD) override {
        if (!result) return STG_E_INVALIDPOINTER;
        *result = {};
        result->type = STGTY_STREAM;
        result->cbSize.QuadPart = size;
        result->grfMode = STGM_READ;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IStream **) override { return E_NOTIMPL; }
};

class Selection final : public IDataObject, private Lifetime {
    std::shared_ptr<Tree> tree;
    const std::wstring directory;
    const std::vector<Entry> files;
    const CLIPFORMAT descriptor = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
    const CLIPFORMAT contents = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILECONTENTS));
    const CLIPFORMAT dropEffect = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT));
public:
    Selection(std::shared_ptr<Tree> share, const std::wstring &path, std::vector<Entry> items)
        : tree(std::move(share)), directory(path), files(std::move(items)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDataObject) return E_NOINTERFACE;
        *out = static_cast<IDataObject *>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *format) override {
        if (!format || format->ptd || format->dwAspect != DVASPECT_CONTENT) return DV_E_FORMATETC;
        if (format->cfFormat == contents) {
            if (!(format->tymed & TYMED_ISTREAM)) return DV_E_TYMED;
            return format->lindex == -1 || (format->lindex >= 0 && size_t(format->lindex) < files.size())
                ? S_OK : DV_E_LINDEX;
        }
        if (format->cfFormat == descriptor || format->cfFormat == dropEffect)
            return format->tymed & TYMED_HGLOBAL ? S_OK : DV_E_TYMED;
        return DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *format, STGMEDIUM *medium) override try {
        *medium = {};
        HRESULT hr = QueryGetData(format);
        if (FAILED(hr)) return hr;
        if (format->cfFormat == contents) {
            if (format->lindex < 0) return DV_E_LINDEX;
            const Entry &entry = files[format->lindex];
            Utf8 path(smb_utf8(append_path(directory, entry.name).c_str()), free);
            if (!path) return E_INVALIDARG;
            auto &session = tree->session;
            std::lock_guard<std::mutex> lock(session->lock);
            if (!tree->select()) return STG_E_READFAULT;
            smb2_stat_64 info{};
            if (smb2_stat(session->ctx, path.get(), &info) < 0 || info.smb2_type != SMB2_TYPE_FILE ||
                info.smb2_size != entry.size) return STG_E_FILENOTFOUND;
            auto file = smb2_open(session->ctx, path.get(), O_RDONLY);
            if (!file) return STG_E_FILENOTFOUND;
            auto stream = new (std::nothrow) RemoteStream(tree, file, info.smb2_size);
            if (!stream) { smb2_close(session->ctx, file); return E_OUTOFMEMORY; }
            medium->tymed = TYMED_ISTREAM;
            medium->pstm = stream;
            return S_OK;
        }

        bool group = format->cfFormat == descriptor;
        auto memory = GlobalAlloc(GHND, group ? FIELD_OFFSET(FILEGROUPDESCRIPTORW, fgd) +
                                  files.size() * sizeof(FILEDESCRIPTORW) : sizeof(DWORD));
        if (!memory) return E_OUTOFMEMORY;
        void *data = GlobalLock(memory);
        if (!data) { GlobalFree(memory); return E_OUTOFMEMORY; }
        if (group) {
            auto result = static_cast<FILEGROUPDESCRIPTORW *>(data);
            result->cItems = static_cast<UINT>(files.size());
            for (size_t i = 0; i < files.size(); ++i) {
                auto &item = result->fgd[i];
                item.dwFlags = FD_ATTRIBUTES | FD_FILESIZE | FD_PROGRESSUI | FD_UNICODE;
                item.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
                item.nFileSizeHigh = static_cast<DWORD>(files[i].size >> 32);
                item.nFileSizeLow = static_cast<DWORD>(files[i].size);
                wcscpy(item.cFileName, files[i].name.c_str());
            }
        } else *static_cast<DWORD *>(data) = DROPEFFECT_COPY;
        GlobalUnlock(memory);
        medium->tymed = TYMED_HGLOBAL;
        medium->hGlobal = memory;
        return S_OK;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override { return DATA_E_FORMATETC; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *out) override {
        out->ptd = nullptr;
        return DATA_S_SAMEFORMATETC;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *format, STGMEDIUM *medium, BOOL releaseMedium) override {
        if (format->cfFormat != dropEffect || medium->tymed != TYMED_HGLOBAL) return DV_E_FORMATETC;
        if (releaseMedium) ReleaseStgMedium(medium);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC **out) override {
        if (direction != DATADIR_GET) return E_NOTIMPL;
        FORMATETC formats[] = {{descriptor, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
            {contents, nullptr, DVASPECT_CONTENT, -1, TYMED_ISTREAM},
            {dropEffect, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}};
        return SHCreateStdEnumFmtEtc(ARRAYSIZE(formats), formats, out);
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }
};

struct LocalUpload {
    std::wstring path;
    std::wstring name;
};

HRESULT local_uploads(IDataObject *data, std::vector<LocalUpload> &files) {
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    struct DropMedium {
        STGMEDIUM medium{};
        ~DropMedium() { ReleaseStgMedium(&medium); }
    } source;
    HRESULT hr = data->GetData(&format, &source.medium);
    if (FAILED(hr)) return hr;
    if (source.medium.tymed != TYMED_HGLOBAL || !source.medium.hGlobal) return DV_E_TYMED;
    auto handle = source.medium.hGlobal;
    const SIZE_T size = GlobalSize(handle);
    if (size < sizeof(DROPFILES)) return DV_E_FORMATETC;
    const auto drop = static_cast<const DROPFILES *>(GlobalLock(handle));
    if (!drop) return DV_E_FORMATETC;
    struct LockedDrop {
        HGLOBAL handle;
        ~LockedDrop() { GlobalUnlock(handle); }
    } unlock{handle};

    if (drop->pFiles < sizeof(*drop) || drop->pFiles >= size) return DV_E_FORMATETC;
    const auto start = reinterpret_cast<const char *>(drop) + drop->pFiles;
    if (drop->fWide) {
        if (drop->pFiles % alignof(WCHAR)) return DV_E_FORMATETC;
        const auto first = reinterpret_cast<const WCHAR *>(start);
        const auto end = first + (size - drop->pFiles) / sizeof(WCHAR);
        if (std::adjacent_find(first, end, [](WCHAR a, WCHAR b) { return !a && !b; }) == end)
            return DV_E_FORMATETC;
    } else {
        const auto end = start + size - drop->pFiles;
        if (std::adjacent_find(start, end, [](char a, char b) { return !a && !b; }) == end)
            return DV_E_FORMATETC;
    }

    const auto fileDrop = reinterpret_cast<HDROP>(handle);
    const UINT count = DragQueryFileW(fileDrop, UINT_MAX, nullptr, 0);
    if (!count) return DV_E_FORMATETC;
    files.reserve(count);
    for (UINT index = 0; index < count; ++index) {
        const UINT length = DragQueryFileW(fileDrop, index, nullptr, 0);
        if (!length || length >= 32768) return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
        std::wstring path(length + 1, L'\0');
        if (DragQueryFileW(fileDrop, index, path.data(), length + 1) != length) return DV_E_FORMATETC;
        path.resize(length);
        auto separator = path.find_last_of(L"\\/");
        if (separator == path.npos || PathIsRelativeW(path.c_str())) return E_INVALIDARG;
        std::wstring name = path.substr(separator + 1);
        if (!valid_name(name)) return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
        DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(GetLastError());
        if (attributes & FILE_ATTRIBUTE_DIRECTORY) return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
        files.push_back({std::move(path), std::move(name)});
    }
    return S_OK;
}

class Folder final : public IShellFolder2, public IPersistFolder2, public IDropTarget, private Lifetime {
    Profile profile;
    std::wstring directory;
    std::shared_ptr<Session> session;
    std::shared_ptr<Tree> tree;
    PIDLIST_ABSOLUTE location = nullptr;
    HWND owner = nullptr;
    bool canDrop = false;

    bool accepts_uploads() const { return profile.present() && !profile.serverView; }

    HRESULT ensure_session(HWND parent) {
        if (session && session->serves(profile) && tree) return S_OK;
        tree.reset();
        if (!session || !session->serves(profile)) {
            HRESULT hr = connect_profile(parent ? parent : owner, profile, session);
            if (FAILED(hr)) return hr;
        }
        return open_tree(session, profile, tree);
    }

    static SFGAOF attributes(const Entry &item) {
        return item.folder ? SFGAO_FOLDER | SFGAO_BROWSABLE : SFGAO_CANCOPY | SFGAO_STREAM;
    }

    HRESULT list(const std::wstring &path, std::vector<Entry> &out) {
        return profile.serverView ? list_shares(*tree, out) : list_directory(*tree, path, out);
    }
public:
    Folder() : profile(read_profile()), session(find_session(profile)) {}
    Folder(Profile target, std::wstring path, std::shared_ptr<Session> connection)
        : profile(std::move(target)), directory(std::move(path)), session(std::move(connection)) {}
    ~Folder() { CoTaskMemFree(location); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IShellFolder || iid == IID_IShellFolder2)
            *out = static_cast<IShellFolder2 *>(this);
        else if (iid == IID_IPersist || iid == IID_IPersistFolder || iid == IID_IPersistFolder2)
            *out = static_cast<IPersistFolder2 *>(this);
        else if (iid == IID_IDropTarget && accepts_uploads())
            *out = static_cast<IDropTarget *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE GetClassID(CLSID *out) override { *out = FolderClass; return S_OK; }
    HRESULT STDMETHODCALLTYPE Initialize(PCIDLIST_ABSOLUTE absolute) override {
        auto copy = ILCloneFull(absolute);
        if (!copy) return E_OUTOFMEMORY;
        CoTaskMemFree(location);
        location = copy;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurFolder(PIDLIST_ABSOLUTE *out) override {
        *out = location ? ILCloneFull(location) : nullptr;
        return *out ? S_OK : location ? E_OUTOFMEMORY : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE EnumObjects(HWND parent, SHCONTF flags, IEnumIDList **out) override try {
        *out = nullptr;
        auto entries = std::make_shared<std::vector<Entry>>();
        HRESULT hr = ensure_session(parent);
        if (SUCCEEDED(hr)) {
            hr = list(directory, *entries);
            if (FAILED(hr)) return hr;
            entries->erase(std::remove_if(entries->begin(), entries->end(), [flags](const Entry &entry) {
                return !(flags & (entry.folder ? SHCONTF_FOLDERS : SHCONTF_NONFOLDERS));
            }), entries->end());
        } else if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED) &&
                   hr != HRESULT_FROM_WIN32(ERROR_BAD_NET_NAME)) return hr;
        *out = new (std::nothrow) Enumerator(entries);
        return *out ? S_OK : E_OUTOFMEMORY;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

    HRESULT STDMETHODCALLTYPE ParseDisplayName(HWND parent, IBindCtx *, LPWSTR display, ULONG *eaten,
                                                PIDLIST_RELATIVE *out, ULONG *requested) override try {
        *out = nullptr;
        if (eaten) *eaten = 0;
        if (!display || !*display) return E_INVALIDARG;
        if (directory.empty() && !profile.serverView &&
            !wcsncmp(display, ServerPrefix, ARRAYSIZE(ServerPrefix) - 1)) {
            std::wstring server(display + ARRAYSIZE(ServerPrefix) - 1);
            if (!valid_server(server)) return E_INVALIDARG;
            Entry entry{server, 0, true, FolderClass, true};
            *out = make_item(entry);
            if (!*out) return E_OUTOFMEMORY;
            if (requested) *requested &= attributes(entry);
            if (eaten) *eaten = static_cast<ULONG>(wcslen(display));
            return S_OK;
        }
        HRESULT hr = ensure_session(parent);
        if (FAILED(hr)) return hr;
        std::wstring remaining(display), path(directory);
        std::unique_ptr<ITEMIDLIST, decltype(&CoTaskMemFree)> chain(nullptr, CoTaskMemFree);
        size_t consumed = 0;
        for (;;) {
            auto slash = remaining.find_first_of(L"\\/");
            std::wstring name = remaining.substr(0, slash);
            if (!valid_name(name)) return E_INVALIDARG;
            std::vector<Entry> entries;
            hr = list(path, entries);
            if (FAILED(hr)) return hr;
            auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry &entry) {
                return !_wcsicmp(entry.name.c_str(), name.c_str());
            });
            if (found == entries.end()) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            auto item = make_item(*found);
            if (!item) return E_OUTOFMEMORY;
            if (chain) {
                auto combined = ILCombine(chain.get(), item);
                CoTaskMemFree(item);
                if (!combined) return E_OUTOFMEMORY;
                chain.reset(combined);
            } else chain.reset(item);
            consumed += name.size();
            if (slash == remaining.npos) {
                if (requested) *requested &= attributes(*found);
                if (eaten) *eaten = static_cast<ULONG>(consumed);
                *out = chain.release();
                return S_OK;
            }
            if (!found->folder || profile.serverView) return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
            path = append_path(path, found->name);
            remaining.erase(0, slash + 1);
            ++consumed;
        }
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

    HRESULT STDMETHODCALLTYPE BindToObject(PCUIDLIST_RELATIVE items, IBindCtx *, REFIID iid, void **out) override try {
        *out = nullptr;
        if (!items || !items->mkid.cb) return E_INVALIDARG;
        std::wstring path = directory;
        Profile target = profile;
        auto connection = session;
        for (auto item = items; item->mkid.cb; item = next_item(item)) {
            Entry entry;
            if (!read_item(item, target.identity, entry) || !entry.folder) return E_INVALIDARG;
            if (entry.server) {
                if (item != items || !path.empty() || target.serverView) return E_INVALIDARG;
                target = server_profile(entry.name);
                connection = find_session(target);
            } else if (target.serverView) {
                target.share = entry.name;
                target.serverView = false;
            } else path = append_path(path, entry.name);
        }
        if (!connection) connection = find_session(target);
        auto child = new (std::nothrow) Folder(std::move(target), std::move(path), std::move(connection));
        if (!child) return E_OUTOFMEMORY;
        child->owner = owner;
        child->location = location ? ILCombine(location, items) : nullptr;
        HRESULT hr = location && !child->location ? E_OUTOFMEMORY : child->QueryInterface(iid, out);
        child->Release();
        return hr;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

    HRESULT STDMETHODCALLTYPE BindToStorage(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **out) override {
        *out = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE CompareIDs(LPARAM, PCUIDLIST_RELATIVE first, PCUIDLIST_RELATIVE second) override try {
        Entry a, b;
        if (!read_item(first, profile.identity, a) || !read_item(second, profile.identity, b)) return E_INVALIDARG;
        int order = a.folder != b.folder ? (a.folder ? -1 : 1) : _wcsicmp(a.name.c_str(), b.name.c_str());
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, static_cast<USHORT>((order > 0) - (order < 0)));
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

    HRESULT STDMETHODCALLTYPE CreateViewObject(HWND window, REFIID iid, void **out) override {
        *out = nullptr;
        if (window) owner = window;
        if (iid == IID_IDropTarget) return QueryInterface(iid, out);
        if (iid == IID_IContextMenu && accepts_uploads()) {
            DEFCONTEXTMENU menu{};
            menu.hwnd = owner;
            menu.pidlFolder = location;
            menu.psf = this;
            return SHCreateDefaultContextMenu(&menu, iid, out);
        }
        if (iid != IID_IShellView) return E_NOINTERFACE;
        SFV_CREATE create{sizeof(create), this, nullptr, nullptr};
        return SHCreateShellFolderView(&create, reinterpret_cast<IShellView **>(out));
    }
    HRESULT STDMETHODCALLTYPE GetAttributesOf(UINT count, PCUITEMID_CHILD_ARRAY items, SFGAOF *out) override try {
        if (!out) return E_POINTER;
        if (!count) *out &= SFGAO_FOLDER | SFGAO_BROWSABLE | (accepts_uploads() ? SFGAO_DROPTARGET : 0);
        for (UINT i = 0; i < count; ++i) {
            Entry item;
            if (!read_item(items[i], profile.identity, item)) return E_INVALIDARG;
            *out &= attributes(item);
        }
        return S_OK;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE GetUIObjectOf(HWND window, UINT count, PCUITEMID_CHILD_ARRAY items,
                                             REFIID iid, UINT *, void **out) override try {
        *out = nullptr;
        if (!count) return E_NOINTERFACE;
        if ((iid == IID_IExtractIconW || iid == IID_IExtractIconA) && count == 1) {
            Entry item;
            if (!read_item(items[0], profile.identity, item)) return E_INVALIDARG;
            return SHCreateFileExtractIconW(item.name.c_str(), item.folder ? FILE_ATTRIBUTE_DIRECTORY :
                                           FILE_ATTRIBUTE_NORMAL, iid, out);
        }
        if (iid == IID_IContextMenu) {
            DEFCONTEXTMENU menu{};
            menu.hwnd = window;
            menu.pidlFolder = location;
            menu.psf = this;
            menu.cidl = count;
            menu.apidl = items;
            Entry item;
            HKEY folder = nullptr;
            if (count == 1 && read_item(items[0], profile.identity, item) && item.folder &&
                !RegOpenKeyExW(HKEY_CLASSES_ROOT, L"Folder", 0, KEY_READ, &folder)) {
                menu.cKeys = 1;
                menu.aKeys = &folder;
            }
            HRESULT result = SHCreateDefaultContextMenu(&menu, iid, out);
            if (folder) RegCloseKey(folder);
            return result;
        }
        if (iid != IID_IDataObject) return E_NOINTERFACE;
        HRESULT hr = ensure_session(window);
        if (FAILED(hr)) return hr;
        std::vector<Entry> files;
        files.reserve(count);
        for (UINT i = 0; i < count; ++i) {
            Entry item;
            if (!read_item(items[i], profile.identity, item) || item.folder) return E_NOINTERFACE;
            files.push_back(std::move(item));
        }
        *out = static_cast<IDataObject *>(new (std::nothrow) Selection(tree, directory, std::move(files)));
        return *out ? S_OK : E_OUTOFMEMORY;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD keys, POINTL point, DWORD *effect) override {
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        canDrop = accepts_uploads() && data && data->QueryGetData(&format) == S_OK;
        return DragOver(keys, point, effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL, DWORD *effect) override {
        if (!effect) return E_POINTER;
        *effect = canDrop && !(keys & MK_SHIFT) ? *effect & DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        canDrop = false;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD keys, POINTL point, DWORD *effect) override try {
        if (!effect) return E_POINTER;
        DragEnter(data, keys, point, effect);
        bool copy = *effect == DROPEFFECT_COPY;
        *effect = DROPEFFECT_NONE;
        DragLeave();
        if (!copy) return S_OK;

        std::vector<LocalUpload> files;
        HRESULT hr = local_uploads(data, files);
        if (SUCCEEDED(hr)) {
            hr = ensure_session(owner);
            if (FAILED(hr)) return hr;
        }
        size_t completed = 0;
        BOOL temporaryLeft = FALSE;
        if (SUCCEEDED(hr)) {
            auto &session = *tree->session;
            std::lock_guard<std::mutex> lock(session.lock);
            if (!tree->select()) hr = HRESULT_FROM_WIN32(ERROR_CONNECTION_UNAVAIL);
            for (; SUCCEEDED(hr) && completed < files.size(); ++completed) {
                const auto &file = files[completed];
                Utf8 path(smb_utf8(append_path(directory, file.name).c_str()), free);
                hr = path ? smb_upload_file(session.ctx, file.path.c_str(), path.get(), &temporaryLeft)
                          : E_OUTOFMEMORY;
                if (FAILED(hr)) break;
            }
        }
        if (completed && location) SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, location, nullptr);
        if (SUCCEEDED(hr)) {
            *effect = DROPEFFECT_COPY;
            return S_OK;
        }

        std::wstring message = L"Could not paste files into the SMB folder.";
        if (hr == HRESULT_FROM_WIN32(ERROR_DIRECTORY))
            message += L"\nPaste individual files, not folders.";
        else if (hr == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS))
            message += L"\nA file with the same name already exists.";
        else {
            WCHAR detail[256];
            if (FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                               HRESULT_CODE(hr), 0, detail, ARRAYSIZE(detail), nullptr))
                message += std::wstring(L"\n") + detail;
        }
        if (completed) message += L"\nFiles already copied were kept.";
        if (temporaryLeft) message += L"\nThe server could not remove a temporary upload file.";
        MessageBoxW(owner, message.c_str(), FolderName, MB_ICONERROR);
        return hr;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

    HRESULT STDMETHODCALLTYPE GetDisplayNameOf(PCUITEMID_CHILD item, SHGDNF flags, STRRET *out) override try {
        if (!item || !item->mkid.cb) return shell_string(profile.serverView ? profile.target() : FolderName, out);
        Entry entry;
        if (!read_item(item, profile.identity, entry)) return E_INVALIDARG;
        if ((flags & SHGDN_FORPARSING) && !(flags & SHGDN_INFOLDER)) {
            if (entry.server) return shell_string(L"\\\\" + entry.name, out);
            if (profile.serverView) return shell_string(profile.target() + L"\\" + entry.name, out);
            std::wstring path = append_path(directory, entry.name);
            std::replace(path.begin(), path.end(), L'/', L'\\');
            return shell_string(L"::{47CF339F-7A55-47BE-A571-6529A07D9649}\\" + path, out);
        }
        return shell_string(entry.name, out);
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE SetNameOf(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) override {
        return E_ACCESSDENIED;
    }
    HRESULT STDMETHODCALLTYPE GetDefaultSearchGUID(GUID *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumSearches(IEnumExtraSearch **) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDefaultColumn(DWORD, ULONG *sort, ULONG *display) override {
        *sort = *display = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDefaultColumnState(UINT column, SHCOLSTATEF *out) override {
        if (column) return E_INVALIDARG;
        *out = SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDetailsEx(PCUITEMID_CHILD, const SHCOLUMNID *, VARIANT *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDetailsOf(PCUITEMID_CHILD item, UINT column, SHELLDETAILS *out) override try {
        if (column) return E_INVALIDARG;
        out->fmt = LVCFMT_LEFT;
        out->cxChar = 42;
        return item ? GetDisplayNameOf(item, SHGDN_INFOLDER, &out->str) : shell_string(L"Name", &out->str);
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE MapColumnToSCID(UINT, SHCOLUMNID *) override { return E_NOTIMPL; }
};

class Factory final : public IClassFactory, private Lifetime {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory *>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return retain(); }
    ULONG STDMETHODCALLTYPE Release() override { return release(this); }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID iid, void **out) override try {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto folder = new (std::nothrow) Folder;
        if (!folder) return E_OUTOFMEMORY;
        HRESULT hr = folder->QueryInterface(iid, out);
        folder->Release();
        return hr;
    } catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) ++objectCount;
        else --objectCount;
        return S_OK;
    }
};

LONG write_registry(const std::wstring &subkey, const WCHAR *name, const WCHAR *value) {
    HKEY key;
    LONG status = RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE,
                                  nullptr, &key, nullptr);
    if (status) return status;
    status = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value),
                            static_cast<DWORD>((wcslen(value) + 1) * sizeof(WCHAR)));
    RegCloseKey(key);
    return status;
}
} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}

extern "C" HRESULT WINAPI DllCanUnloadNow() {
    return objectCount == 0 ? S_OK : S_FALSE;
}

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out) {
    *out = nullptr;
    if (clsid != FolderClass) return CLASS_E_CLASSNOTAVAILABLE;
    auto factory = new (std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(iid, out);
    factory->Release();
    return hr;
}

extern "C" HRESULT WINAPI DllRegisterServer() try {
    WCHAR path[32768];
    DWORD length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return E_FAIL;
    std::wstring key(ClassKey);
    LONG status = write_registry(key, nullptr, FolderName);
    if (!status) status = write_registry(key + L"\\InprocServer32", nullptr, path);
    if (!status) status = write_registry(key + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    if (!status) {
        HKEY shellFolder;
        status = RegCreateKeyExW(HKEY_CURRENT_USER, (key + L"\\ShellFolder").c_str(), 0, nullptr,
                                  0, KEY_SET_VALUE, nullptr, &shellFolder, nullptr);
        if (!status) {
            const DWORD attributes = SFGAO_FOLDER | SFGAO_BROWSABLE;
            status = RegSetValueExW(shellFolder, L"Attributes", 0, REG_DWORD,
                                    reinterpret_cast<const BYTE *>(&attributes), sizeof(attributes));
            RegCloseKey(shellFolder);
        }
    }
    if (!status) status = write_registry(NamespaceKey, nullptr, FolderName);
    if (status) {
        SHDeleteKeyW(HKEY_CURRENT_USER, NamespaceKey);
        SHDeleteKeyW(HKEY_CURRENT_USER, ClassKey);
    }
    return HRESULT_FROM_WIN32(status);
} catch (const std::bad_alloc &) { return E_OUTOFMEMORY; }

extern "C" HRESULT WINAPI DllUnregisterServer() {
    LONG folder = SHDeleteKeyW(HKEY_CURRENT_USER, NamespaceKey);
    LONG server = SHDeleteKeyW(HKEY_CURRENT_USER, ClassKey);
    if (folder && folder != ERROR_FILE_NOT_FOUND) return HRESULT_FROM_WIN32(folder);
    return server == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(server);
}
