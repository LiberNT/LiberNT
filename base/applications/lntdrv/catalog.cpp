/*
 * PROJECT:     LiberNT Driver Installer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Microsoft Update Catalog client
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "catalog.hpp"
#include "text.hpp"
#include "trust.hpp"

#include <bcrypt.h>
#include <wincrypt.h>

#include <algorithm>
#include <cstring>
#include <set>
#include <wctype.h>

namespace lntdrv
{

namespace
{

const WCHAR CatalogRoot[] = L"https://www.catalog.update.microsoft.com/";
const WCHAR UpdateService[] = L"https://fe3cr.delivery.mp.microsoft.com/ClientWebService/client.asmx";
const WCHAR SecuredUpdateService[] = L"https://fe3cr.delivery.mp.microsoft.com/ClientWebService/client.asmx/secured";
const char ServiceNamespace[] = "http://www.microsoft.com/SoftwareDistribution/Server/ClientWebService";
const char ServiceCaller[] = "E:Id=LiberNT%20Driver%20Installer&";
const char ServiceUtility[] =
    "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd";
const size_t MaximumPage = 8 * 1024 * 1024;
const size_t MaximumDetails = 100;
const size_t WantedMatches = 3;
const unsigned MaximumPages = 4;
const unsigned DetailWorkers = 6;
const WCHAR DetailsKey[] = L"SOFTWARE\\LiberNT\\Drivers\\Catalog";
const WCHAR SearchesKey[] = L"SOFTWARE\\LiberNT\\Drivers\\Catalog\\Searches";
const WCHAR ThrottleKey[] = L"SOFTWARE\\LiberNT\\Drivers\\Catalog\\Throttle";
const WCHAR UnfitKey[] = L"SOFTWARE\\LiberNT\\Drivers\\Unfit";
const WCHAR SearchLock[] = L"Local\\LiberNT.DriverCatalog.Search";
const unsigned MaximumAttempts = 3;
const size_t RowsPerPage = 25;
const unsigned DownloadConnections = 8;
const ULONGLONG MinimumSegment = 1024 * 1024;
const size_t ListedHardwareIds = 300;
const ULONGLONG ThrottleWindow = 300 * 1000;
const ULONGLONG ThrottleMargin = 10 * 1000;
const ULONGLONG ThrottlePoll = 30 * 1000;
const ULONGLONG ThrottleSpread = 10 * 1000;
const ULONGLONG SearchLifetime = 24ULL * 60 * 60 * 10000000;
const size_t SearchFields = 8;

std::string Utf8(const std::wstring &text)
{
    if (text.empty())
        return std::string();
    int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0, NULL, NULL);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &out[0], size, NULL, NULL);
    return out;
}

std::wstring Wide(const std::string &text)
{
    if (text.empty())
        return std::wstring();
    int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &out[0], size);
    return out;
}

std::wstring Upper(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(), ::towupper);
    return text;
}

std::string UrlEncode(const std::string &text)
{
    static const char Hex[] = "0123456789ABCDEF";
    std::string out;

    for (unsigned char c : text)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
        {
            out += (char)c;
        }
        else
        {
            out += '%';
            out += Hex[c >> 4];
            out += Hex[c & 15];
        }
    }
    return out;
}

std::wstring HtmlText(const std::string &html)
{
    std::string out;
    bool space = false;

    for (size_t i = 0; i < html.size(); i++)
    {
        char c = html[i];

        if (c == '<')
        {
            size_t end = html.find('>', i);
            if (end == std::string::npos)
                break;
            i = end;
            space = true;
            continue;
        }
        if (c == '&')
        {
            size_t end = html.find(';', i);
            if (end != std::string::npos && end - i <= 8)
            {
                std::string name = html.substr(i + 1, end - i - 1);
                char decoded = 0;

                if (name == "amp")
                    decoded = '&';
                else if (name == "lt")
                    decoded = '<';
                else if (name == "gt")
                    decoded = '>';
                else if (name == "quot")
                    decoded = '"';
                else if (name == "apos" || name == "#39")
                    decoded = '\'';
                else if (name == "nbsp")
                    decoded = ' ';
                if (decoded)
                {
                    c = decoded;
                    i = end;
                }
            }
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            space = true;
            continue;
        }
        if (space && !out.empty())
            out += ' ';
        space = false;
        out += c;
    }
    return Wide(out);
}

bool IsGuid(const std::string &text)
{
    if (text.size() != 36)
        return false;
    for (size_t i = 0; i < text.size(); i++)
    {
        char c = text[i];
        if (i == 8 || i == 13 || i == 18 || i == 23)
        {
            if (c != '-')
                return false;
        }
        else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
        {
            return false;
        }
    }
    return true;
}

std::string Inner(const std::string &html, const std::string &key, const char *close)
{
    size_t pos = html.find(key);
    if (pos == std::string::npos)
        return std::string();
    pos = html.find('>', pos + key.size());
    if (pos == std::string::npos)
        return std::string();
    size_t end = html.find(close, pos + 1);
    if (end == std::string::npos)
        return std::string();
    return html.substr(pos + 1, end - pos - 1);
}

std::wstring Cell(const std::string &row, const std::string &id, int column)
{
    return HtmlText(Inner(row, "id=\"" + id + "_C" + Utf8(NumberText(column)) + "_R", "</td>"));
}

bool LastPage(const std::string &html)
{
    std::wstring summary = HtmlText(Inner(html, "id=\"ctl00_catalogBody_searchDuration\"", "</span>"));
    unsigned page = 0, pages = 0;
    size_t pos = summary.find(L"(page ");

    if (pos == std::wstring::npos || swscanf(summary.c_str() + pos, L"(page %u of %u)", &page, &pages) != 2)
        return true;
    return page >= pages;
}

std::vector<std::wstring> Split(const std::wstring &text, WCHAR separator)
{
    std::vector<std::wstring> parts;
    size_t start = 0;

    for (;;)
    {
        size_t end = text.find(separator, start);

        parts.push_back(text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start));
        if (end == std::wstring::npos)
            return parts;
        start = end + 1;
    }
}

ULONGLONG FileTimeNow()
{
    FILETIME now;
    ULARGE_INTEGER value;

    GetSystemTimeAsFileTime(&now);
    value.LowPart = now.dwLowDateTime;
    value.HighPart = now.dwHighDateTime;
    return value.QuadPart;
}

}

std::wstring EncodeSearchPage(const std::vector<CatalogUpdate> &updates, bool last, ULONGLONG time)
{
    std::wstring text = NumberText(time) + (last ? L"\t1\n" : L"\t0\n");

    for (const CatalogUpdate &update : updates)
    {
        const std::wstring *fields[] = { &update.Id,          &update.Title,   &update.Products, &update.Classification,
                                         &update.LastUpdated, &update.Version, &update.Size };

        for (const std::wstring *field : fields)
        {
            if (field->find_first_of(L"\t\n") != std::wstring::npos)
                return std::wstring();
            text += *field + L"\t";
        }
        text += NumberText(update.Bytes) + L"\n";
    }
    return text;
}

bool DecodeSearchPage(const std::wstring &text, const std::wstring &query, ULONGLONG now,
                      std::vector<CatalogUpdate> &updates, bool &last)
{
    std::vector<std::wstring> lines = Split(text, L'\n'), header;
    ULONGLONG time;

    updates.clear();
    last = true;
    if (lines.size() < 2 || !lines.back().empty())
        return false;
    header = Split(lines[0], L'\t');
    if (header.size() != 2 || (header[1] != L"0" && header[1] != L"1"))
        return false;
    time = _wcstoui64(header[0].c_str(), NULL, 10);
    if (!time || now < time || now - time >= SearchLifetime)
        return false;
    for (size_t i = 1; i + 1 < lines.size(); i++)
    {
        std::vector<std::wstring> fields = Split(lines[i], L'\t');
        CatalogUpdate update;

        if (fields.size() != SearchFields || fields[0].empty())
        {
            updates.clear();
            return false;
        }
        update.Id = fields[0];
        update.Title = fields[1];
        update.Products = fields[2];
        update.Classification = fields[3];
        update.LastUpdated = fields[4];
        update.Version = fields[5];
        update.Size = fields[6];
        update.Bytes = _wcstoui64(fields[7].c_str(), NULL, 10);
        update.Query = query;
        updates.push_back(update);
    }
    last = header[1] == L"1";
    return true;
}

DWORD ParseResults(const std::string &html, const std::wstring &query, std::vector<CatalogUpdate> &updates,
                   size_t &rows)
{
    static const std::string Marker = "<tr id=\"";
    static const std::string Details = "goToDetails(\"";
    bool table = html.find("id=\"ctl00_catalogBody_updateMatches\"") != std::string::npos;
    size_t pos = 0, before = updates.size();

    rows = 0;
    if (!table)
    {
        if (html.find("id=\"ctl00_catalogBody_noResultText\"") != std::string::npos)
            return ERROR_SUCCESS;
        return html.find("id=\"ctl00_catalogBody_searchThrottled\"") != std::string::npos ? ERROR_LNTDRV_CATALOG_THROTTLED
                                                                                           : ERROR_LNTDRV_CATALOG_FORMAT;
    }
    while ((pos = html.find(Marker, pos)) != std::string::npos)
    {
        size_t start = pos + Marker.size(), end;
        std::string id = html.substr(start, 36), row, bytes;
        CatalogUpdate update;

        if (!IsGuid(id) || html.compare(start + 36, 2, "_R") != 0)
        {
            pos = start;
            continue;
        }
        end = html.find("</tr>", start);
        if (end == std::string::npos)
            end = html.size();
        row = html.substr(pos, end - pos);
        update.Id = Wide(id);
        update.Title = Cell(row, id, 1);
        update.Products = Cell(row, id, 2);
        update.Classification = Cell(row, id, 3);
        update.LastUpdated = Cell(row, id, 4);
        update.Version = Cell(row, id, 5);
        update.Size = HtmlText(Inner(row, "id=\"" + id + "_size\"", "</span>"));
        bytes = Inner(row, "id=\"" + id + "_originalSize\"", "</span>");
        update.Bytes = _strtoui64(bytes.c_str(), NULL, 10);
        update.Query = query;
        rows++;
        if (!update.Title.empty())
            updates.push_back(update);
        pos = end;
    }
    for (pos = 0; !rows && (pos = html.find(Details, pos)) != std::string::npos;)
    {
        std::string id = html.substr(pos + Details.size(), 36);
        size_t open = html.find('>', pos), close = html.find("</a>", pos);
        CatalogUpdate update;

        pos += Details.size();
        if (!IsGuid(id) || open == std::string::npos || close == std::string::npos || close < open)
            continue;
        update.Id = Wide(id);
        update.Title = HtmlText(html.substr(open + 1, close - open - 1));
        update.Query = query;
        if (!update.Title.empty())
            updates.push_back(update);
    }
    if (!rows)
        rows = updates.size() - before;
    return rows ? ERROR_SUCCESS : ERROR_LNTDRV_CATALOG_FORMAT;
}

namespace
{

bool AllowedDownloadHost(const std::wstring &host)
{
    static const WCHAR *const Suffixes[] = { L".windowsupdate.com", L".microsoft.com" };
    std::wstring lower = host;

    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    for (const WCHAR *suffix : Suffixes)
    {
        size_t length = wcslen(suffix);
        if (lower.size() > length && lower.compare(lower.size() - length, length, suffix) == 0)
            return true;
    }
    return false;
}

struct NamedBuild
{
    const WCHAR *Name;
    ULONG Build;
};

template <size_t Count>
ULONG FindBuild(const std::wstring &entry, const NamedBuild (&table)[Count], ULONG fallback)
{
    for (const NamedBuild &named : table)
    {
        if (entry.find(named.Name) != std::wstring::npos)
            return named.Build;
    }
    return fallback;
}

template <size_t Count>
bool ContainsAny(const std::wstring &entry, const WCHAR *const (&names)[Count])
{
    for (const WCHAR *name : names)
    {
        if (entry.find(name) != std::wstring::npos)
            return true;
    }
    return false;
}

void CopyDetails(CatalogUpdate &update, const CatalogUpdate &details)
{
    update.Architecture = details.Architecture;
    update.Model = details.Model;
    update.DriverVersion = details.DriverVersion;
    update.HardwareIds = details.HardwareIds;
    update.Detailed = true;
    UseDriverVersion(update);
}

bool LoadDetails(CatalogUpdate &update)
{
    std::vector<WCHAR> value;
    DWORD type = 0, size = 0;
    HKEY key;
    LONG error;
    std::wstring text, ids;
    size_t first, second, third;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, DetailsKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    error = RegQueryValueExW(key, update.Id.c_str(), NULL, &type, NULL, &size);
    if (error == ERROR_SUCCESS && type == REG_SZ && size)
    {
        value.resize(size / sizeof(WCHAR) + 1, L'\0');
        error = RegQueryValueExW(key, update.Id.c_str(), NULL, &type, (LPBYTE)value.data(), &size);
    }
    RegCloseKey(key);
    if (error != ERROR_SUCCESS || type != REG_SZ || value.empty())
        return false;
    text = value.data();
    first = text.find(L'|');
    second = first == std::wstring::npos ? first : text.find(L'|', first + 1);
    third = second == std::wstring::npos ? second : text.find(L'|', second + 1);
    if (third == std::wstring::npos)
        return false;
    update.Architecture = text.substr(0, first);
    update.Model = text.substr(first + 1, second - first - 1);
    update.DriverVersion = text.substr(third + 1);
    update.HardwareIds.clear();
    ids = text.substr(second + 1, third - second - 1);
    for (size_t start = 0; start < ids.size();)
    {
        size_t end = ids.find(L';', start);

        if (end == std::wstring::npos)
            end = ids.size();
        if (end > start)
            update.HardwareIds.push_back(ids.substr(start, end - start));
        start = end + 1;
    }
    update.Detailed = true;
    UseDriverVersion(update);
    return true;
}

void SaveDetails(const CatalogUpdate &update)
{
    std::wstring text = update.Architecture + L"|" + update.Model + L"|";
    HKEY key;

    for (size_t i = 0; i < update.HardwareIds.size(); i++)
        text += (i ? L";" : L"") + update.HardwareIds[i];
    text += L"|" + update.DriverVersion;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, DetailsKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(key, update.Id.c_str(), 0, REG_SZ, (const BYTE *)text.c_str(),
                   (DWORD)((text.size() + 1) * sizeof(WCHAR)));
    RegCloseKey(key);
}

bool LoadSearch(const std::wstring &name, const std::wstring &query, std::vector<CatalogUpdate> &updates, bool &last)
{
    std::vector<WCHAR> value;
    DWORD type = 0, size = 0;
    HKEY key;
    LONG error;
    bool loaded = false;

    updates.clear();
    last = true;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, SearchesKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;
    error = RegQueryValueExW(key, name.c_str(), NULL, &type, NULL, &size);
    if (error == ERROR_SUCCESS && type == REG_SZ && size)
    {
        value.resize(size / sizeof(WCHAR) + 1, L'\0');
        error = RegQueryValueExW(key, name.c_str(), NULL, &type, (LPBYTE)value.data(), &size);
        loaded = error == ERROR_SUCCESS && type == REG_SZ &&
                 DecodeSearchPage(value.data(), query, FileTimeNow(), updates, last);
        if (!loaded)
            RegDeleteValueW(key, name.c_str());
    }
    /* TODO: prune expired searches that are never read again */
    RegCloseKey(key);
    return loaded;
}

void SaveSearch(const std::wstring &name, const std::vector<CatalogUpdate> &updates, bool last)
{
    std::wstring text = EncodeSearchPage(updates, last, FileTimeNow());
    HKEY key;

    if (text.empty() ||
        RegCreateKeyExW(HKEY_CURRENT_USER, SearchesKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
    {
        return;
    }
    RegSetValueExW(key, name.c_str(), 0, REG_SZ, (const BYTE *)text.c_str(), (DWORD)((text.size() + 1) * sizeof(WCHAR)));
    RegCloseKey(key);
}

ULONGLONG NowMilliseconds()
{
    return FileTimeNow() / 10000;
}

ULONGLONG LoadWindowStart()
{
    ULONGLONG value = 0;
    DWORD type = 0, size = sizeof(value);
    HKEY key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, ThrottleKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(key, L"WindowStart", NULL, &type, (LPBYTE)&value, &size) != ERROR_SUCCESS ||
        type != REG_QWORD || size != sizeof(value))
    {
        value = 0;
    }
    RegCloseKey(key);
    return value;
}

void SaveWindowStart(ULONGLONG value)
{
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, ThrottleKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(key, L"WindowStart", 0, REG_QWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);
}

std::set<std::wstring> &RunningSearches()
{
    static std::set<std::wstring> running;
    return running;
}

bool ClaimSearch(const std::wstring &key)
{
    return RunningSearches().insert(key).second;
}

void ReleaseSearch(const std::wstring &key)
{
    RunningSearches().erase(key);
}

struct DetailsWork
{
    std::vector<CatalogUpdate *> *Items;
    volatile LONG Next;
    volatile LONG *Cancel;
    volatile LONG Error;
};

DWORD WINAPI DetailsWorker(LPVOID parameter)
{
    DetailsWork *work = (DetailsWork *)parameter;
    Catalog catalog;

    catalog.SetCancel(work->Cancel);
    for (;;)
    {
        LONG index = InterlockedIncrement(&work->Next);
        DWORD error;

        if (index >= (LONG)work->Items->size())
            break;
        error = catalog.QueryDetails(*(*work->Items)[index]);
        if (error == ERROR_CANCELLED || StopsCatalogScan(error))
            InterlockedExchange(&work->Error, (LONG)error);
    }
    return 0;
}

bool TransientError(DWORD error, DWORD status, unsigned attempt)
{
    return error == ERROR_INTERNET_TIMEOUT || error == ERROR_INTERNET_CONNECTION_RESET ||
           error == ERROR_INTERNET_CONNECTION_ABORTED || (error == ERROR_INTERNET_CANNOT_CONNECT && attempt == 0) ||
           (error == ERROR_BAD_NET_RESP && (status == 408 || status == 429 || status >= 500));
}

std::wstring Key(const CatalogUpdate &update)
{
    return update.Title + L"|" + update.Version + L"|" + NumberText(update.Bytes);
}

class InternetHandle
{
public:
    explicit InternetHandle(HINTERNET handle) : m_Handle(handle) {}
    ~InternetHandle()
    {
        if (m_Handle)
            InternetCloseHandle(m_Handle);
    }
    InternetHandle(const InternetHandle &) = delete;
    InternetHandle &operator=(const InternetHandle &) = delete;
    HINTERNET Get() const { return m_Handle; }

private:
    HINTERNET m_Handle;
};


std::string XmlEscape(const std::string &text)
{
    std::string out;

    for (char c : text)
    {
        switch (c)
        {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string ServiceTime(LONGLONG seconds)
{
    FILETIME fileTime;
    ULARGE_INTEGER value;
    SYSTEMTIME time;
    char text[40];

    GetSystemTimeAsFileTime(&fileTime);
    value.LowPart = fileTime.dwLowDateTime;
    value.HighPart = fileTime.dwHighDateTime;
    value.QuadPart += seconds * 10000000LL;
    fileTime.dwLowDateTime = value.LowPart;
    fileTime.dwHighDateTime = value.HighPart;
    if (!FileTimeToSystemTime(&fileTime, &time))
        return std::string();
    snprintf(text, sizeof(text), "%04u-%02u-%02uT%02u:%02u:%02uZ", time.wYear, time.wMonth, time.wDay, time.wHour,
             time.wMinute, time.wSecond);
    return text;
}

std::string MessageId()
{
    BYTE bytes[16] = { 0 };
    char text[40];

    BCryptGenRandom(NULL, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    bytes[6] = (BYTE)((bytes[6] & 0x0F) | 0x40);
    bytes[8] = (BYTE)((bytes[8] & 0x3F) | 0x80);
    snprintf(text, sizeof(text), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", bytes[0],
             bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10],
             bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return text;
}

std::string DeviceAttributes()
{
    SystemTarget system = CurrentSystem();
    DWORD revision = 0, size = sizeof(revision);
    char version[48];

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR",
                     RRF_RT_REG_DWORD, NULL, &revision, &size) != ERROR_SUCCESS)
    {
        revision = 0;
    }
    snprintf(version, sizeof(version), "%lu.%lu.%lu.%lu", system.Major, system.Minor, system.Build,
             (ULONG)revision);
    return std::string("E:OSVersion=") + version +
           "&OSArchitecture=" + Utf8(NativeArchitecture()) +
           "&InstallationType=" + (system.Server ? "Server" : "Client") + "&";
}

std::string ServiceEnvelope(const std::wstring &url, const char *action, const std::string &body)
{
    return std::string("<s:Envelope xmlns:a=\"http://www.w3.org/2005/08/addressing\" "
                       "xmlns:s=\"http://www.w3.org/2003/05/soap-envelope\"><s:Header>"
                       "<a:Action s:mustUnderstand=\"1\">") +
           ServiceNamespace + "/" + action + "</a:Action><a:MessageID>urn:uuid:" + MessageId() +
           "</a:MessageID><a:To s:mustUnderstand=\"1\">" + XmlEscape(Utf8(url)) +
           "</a:To><o:Security s:mustUnderstand=\"1\" "
           "xmlns:o=\"http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd\">"
           "<u:Timestamp xmlns:u=\"" + ServiceUtility + "\"><u:Created>" + ServiceTime(0) +
           "</u:Created><u:Expires>" + ServiceTime(300) + "</u:Expires></u:Timestamp>"
           "<wuws:WindowsUpdateTicketsToken u:id=\"ClientMSA\" xmlns:u=\"" + ServiceUtility +
           "\" xmlns:wuws=\"http://schemas.microsoft.com/msus/2014/10/WindowsUpdateAuthorization\">"
           "<TicketType Name=\"AAD\" Version=\"1.0\" Policy=\"MBI_SSL\"></TicketType>"
           "</wuws:WindowsUpdateTicketsToken></o:Security></s:Header><s:Body>" + body + "</s:Body></s:Envelope>";
}

std::string IdStrings(const std::vector<std::wstring> &ids)
{
    std::string out;

    for (const std::wstring &id : ids)
        out += "<string>" + XmlEscape(Utf8(id)) + "</string>";
    return out;
}

size_t OpenTag(const std::string &xml, const std::string &name, size_t from)
{
    std::string open = "<" + name;

    for (size_t pos = xml.find(open, from); pos != std::string::npos; pos = xml.find(open, pos + 1))
    {
        size_t after = pos + open.size();
        if (after < xml.size() && (xml[after] == '>' || xml[after] == ' ' || xml[after] == '/'))
            return pos;
    }
    return std::string::npos;
}

std::vector<std::string> Elements(const std::string &xml, const std::string &name)
{
    std::vector<std::string> found;
    std::string close = "</" + name + ">";
    size_t pos = 0;

    while ((pos = OpenTag(xml, name, pos)) != std::string::npos)
    {
        size_t start = xml.find('>', pos), end;
        if (start == std::string::npos)
            break;
        if (xml[start - 1] == '/')
        {
            found.push_back(std::string());
            pos = start + 1;
            continue;
        }
        end = xml.find(close, start + 1);
        if (end == std::string::npos)
            break;
        found.push_back(xml.substr(start + 1, end - start - 1));
        pos = end + close.size();
    }
    return found;
}

std::string Element(const std::string &xml, const std::string &name)
{
    std::vector<std::string> found = Elements(xml, name);
    return found.empty() ? std::string() : found.front();
}

std::vector<std::string> Tags(const std::string &xml, const std::string &name)
{
    std::vector<std::string> found;
    size_t pos = 0;

    while ((pos = OpenTag(xml, name, pos)) != std::string::npos)
    {
        size_t end = xml.find('>', pos);
        if (end == std::string::npos)
            break;
        found.push_back(xml.substr(pos, end - pos + 1));
        pos = end + 1;
    }
    return found;
}

std::string Attribute(const std::string &tag, const std::string &name)
{
    std::string key = " " + name + "=\"";
    size_t pos = tag.find(key), end;

    if (pos == std::string::npos)
        return std::string();
    pos += key.size();
    end = tag.find('"', pos);
    return end == std::string::npos ? std::string() : XmlText(tag.substr(pos, end - pos));
}

std::vector<BYTE> Base64(const std::string &text)
{
    std::vector<BYTE> bytes;
    DWORD size = 0;

    if (!text.empty() && CryptStringToBinaryA(text.c_str(), (DWORD)text.size(), CRYPT_STRING_BASE64, NULL, &size,
                                              NULL, NULL) && size)
    {
        bytes.resize(size);
        if (!CryptStringToBinaryA(text.c_str(), (DWORD)text.size(), CRYPT_STRING_BASE64, bytes.data(), &size, NULL,
                                  NULL))
        {
            bytes.clear();
        }
        else
        {
            bytes.resize(size);
        }
    }
    return bytes;
}

std::wstring ServiceDate(const std::string &date)
{
    unsigned year = 0, month = 0, day = 0;

    if (sscanf(date.c_str(), "%u-%u-%u", &year, &month, &day) != 3)
        return std::wstring();
    return NumberText(month) + L"/" + NumberText(day) + L"/" + NumberText(year);
}

}

std::string XmlText(const std::string &xml)
{
    static const struct
    {
        const char *Name;
        char Value;
    } Entities[] = { { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' }, { "&amp;", '&' } };
    std::string out;

    for (size_t i = 0; i < xml.size(); i++)
    {
        bool replaced = false;

        if (xml[i] == '&')
        {
            for (const auto &entity : Entities)
            {
                size_t length = strlen(entity.Name);
                if (xml.compare(i, length, entity.Name) == 0)
                {
                    out += entity.Value;
                    i += length - 1;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && i + 2 < xml.size() && xml[i + 1] == '#')
            {
                size_t end = xml.find(';', i);
                bool hex = xml[i + 2] == 'x' || xml[i + 2] == 'X';
                unsigned long code = end == std::string::npos
                                         ? 0
                                         : strtoul(xml.substr(i + (hex ? 3 : 2), end - i - (hex ? 3 : 2)).c_str(),
                                                   NULL, hex ? 16 : 10);

                if (code)
                {
                    std::wstring wide(1, (WCHAR)(code <= 0xFFFF ? code : L'?'));
                    out += Utf8(wide);
                    i = end;
                    replaced = true;
                }
            }
        }
        if (!replaced)
            out += xml[i];
    }
    return out;
}

DWORD ParseUpdateOffers(const std::string &xml, std::vector<CatalogUpdate> &updates)
{
    std::map<std::string, CatalogUpdate> offers;
    std::vector<std::string> order;
    std::string fresh, extended;

    updates.clear();
    if (OpenTag(xml, "SyncUpdatesResult", 0) == std::string::npos)
        return ERROR_LNTDRV_CATALOG_FORMAT;
    fresh = Element(xml, "NewUpdates");
    extended = Element(xml, "ExtendedUpdateInfo");
    for (const std::string &info : Elements(fresh, "UpdateInfo"))
    {
        std::string revision = Element(info, "ID"), core = XmlText(Element(info, "Xml"));
        std::vector<std::string> identity = Tags(core, "UpdateIdentity"), driver = Tags(core, "d.WindowsDriverMetaData");
        CatalogUpdate update;

        if (revision.empty() || identity.empty() || driver.empty() || offers.count(revision))
            continue;
        update.Id = Wide(Attribute(identity.front(), "UpdateID"));
        update.Revision = Wide(Attribute(identity.front(), "RevisionNumber"));
        update.Version = Wide(Attribute(driver.front(), "DriverVerVersion"));
        update.DriverVersion = update.Version;
        update.LastUpdated = ServiceDate(Attribute(driver.front(), "DriverVerDate"));
        update.Classification = Wide(Attribute(driver.front(), "Class"));
        update.Model = Wide(XmlText(Element(Element(info, "DriverMetadata"), "Model")));
        for (const std::string &id : Elements(Element(info, "HardwareIds"), "string"))
            update.HardwareIds.push_back(Upper(Wide(XmlText(id))));
        update.Detailed = true;
        if (update.Id.empty() || update.Revision.empty() || update.HardwareIds.empty())
            continue;
        offers[revision] = update;
        order.push_back(revision);
    }
    for (const std::string &entry : Elements(Element(extended, "Updates"), "Update"))
    {
        auto offer = offers.find(Element(entry, "ID"));
        std::string fragment;

        if (offer == offers.end())
            continue;
        fragment = XmlText(Element(entry, "Xml"));
        if (offer->second.Title.empty())
            offer->second.Title = Wide(XmlText(Element(fragment, "Title")));
        for (const std::string &tag : Tags(fragment, "File"))
        {
            CatalogFile file;

            if (_stricmp(Attribute(tag, "DigestAlgorithm").c_str(), "SHA1") != 0)
                continue;
            file.FileName = Wide(Attribute(tag, "FileName"));
            file.Sha1 = Base64(Attribute(tag, "Digest"));
            if (file.FileName.empty() || file.Sha1.size() != 20)
                continue;
            offer->second.Bytes += _strtoui64(Attribute(tag, "Size").c_str(), NULL, 10);
            offer->second.Files.push_back(file);
        }
    }
    for (const std::string &revision : order)
    {
        CatalogUpdate &update = offers[revision];

        if (update.Files.empty())
            continue;
        if (update.Title.empty())
            update.Title = update.Model;
        updates.push_back(update);
    }
    return ERROR_SUCCESS;
}

DWORD ParseFileLocations(const std::string &xml, const CatalogUpdate &update, std::vector<CatalogFile> &files)
{
    std::vector<std::string> locations = Elements(xml, "FileLocation");

    files.clear();
    if (OpenTag(xml, "GetExtendedUpdateInfo2Result", 0) == std::string::npos)
        return ERROR_LNTDRV_CATALOG_FORMAT;
    for (const CatalogFile &wanted : update.Files)
    {
        CatalogFile file = wanted;
        URL_COMPONENTSW parts = { sizeof(parts) };

        for (const std::string &location : locations)
        {
            if (Base64(Element(location, "FileDigest")) == wanted.Sha1)
            {
                file.Url = Wide(XmlText(Element(location, "Url")));
                break;
            }
        }
        parts.dwHostNameLength = 1;
        if (file.Url.empty())
            return ERROR_NOT_FOUND;
        if (!InternetCrackUrlW(file.Url.c_str(), 0, 0, &parts) ||
            !AllowedDownloadHost(std::wstring(parts.lpszHostName, parts.dwHostNameLength)))
        {
            return ERROR_INVALID_DATA;
        }
        files.push_back(file);
    }
    return files.empty() ? ERROR_NOT_FOUND : ERROR_SUCCESS;
}

void UseDriverVersion(CatalogUpdate &update)
{
    if ((update.Version.empty() || !iswdigit(update.Version[0])) && !update.DriverVersion.empty() &&
        iswdigit(update.DriverVersion[0]))
    {
        update.Version = update.DriverVersion;
    }
}

/* The catalog's name for what an update installs, not the name the device has before it */
std::wstring OfferedName(const CatalogUpdate &update)
{
    return update.Model.empty() ? update.Title : update.Model;
}

std::wstring HardwareIdCore(const std::wstring &id)
{
    static const WCHAR *Tokens[] = { L"&DEV_", L"&PID_" };
    std::wstring upper = Upper(id);

    for (const WCHAR *token : Tokens)
    {
        size_t at = upper.find(token);
        size_t end;

        if (at == std::wstring::npos)
            continue;
        end = upper.find(L'&', at + wcslen(token));
        return id.substr(0, end == std::wstring::npos ? id.size() : end);
    }
    return std::wstring();
}

std::vector<std::wstring> CatalogSearchTerms(const std::vector<std::wstring> &ids)
{
    std::vector<std::wstring> terms;

    for (const std::wstring &id : ids)
    {
        std::wstring core = HardwareIdCore(id);
        const std::wstring &term = core.empty() ? id : core;
        bool seen = std::find_if(terms.begin(), terms.end(), [&term](const std::wstring &other) {
                        return _wcsicmp(other.c_str(), term.c_str()) == 0;
                    }) != terms.end();

        if (!term.empty() && !seen)
            terms.push_back(term);
    }
    return terms;
}

/* The device's IDs that narrow a search term whose results run past what one search reads, most specific first;
 * catalog drivers do not list class-code IDs */
std::vector<std::wstring> CatalogNarrowerTerms(const std::wstring &term, const std::vector<std::wstring> &ids)
{
    std::vector<std::wstring> narrower;
    std::wstring prefix = Upper(term) + L"&";

    for (const std::wstring &id : ids)
    {
        std::wstring upper = Upper(id);
        bool seen = std::find_if(narrower.begin(), narrower.end(), [&upper](const std::wstring &other) {
                        return Upper(other) == upper;
                    }) != narrower.end();

        if (!seen && upper.compare(0, prefix.size(), prefix) == 0 && upper.find(L"&CC_") == std::wstring::npos)
            narrower.push_back(id);
    }
    return narrower;
}

/* The maker in an ID's subsystem: the low word of a PCI subsystem, the high word of an HD Audio one */
std::wstring SubsystemVendor(const std::wstring &id)
{
    std::wstring upper = Upper(id);
    size_t at = upper.find(L"&SUBSYS_");
    size_t end;
    std::wstring subsystem;

    if (at == std::wstring::npos)
        return std::wstring();
    at += wcslen(L"&SUBSYS_");
    end = upper.find(L'&', at);
    subsystem = upper.substr(at, end == std::wstring::npos ? std::wstring::npos : end - at);
    if (subsystem.size() < 4)
        return std::wstring();
    return upper.compare(0, wcslen(L"PCI\\"), L"PCI\\") == 0 ? subsystem.substr(subsystem.size() - 4)
                                                                 : subsystem.substr(0, 4);
}

/* The one maker every listed ID is a subsystem of, or nothing when the list names several or a bare device */
static std::wstring BuildMaker(const CatalogUpdate &update)
{
    std::wstring maker;

    for (const std::wstring &listed : update.HardwareIds)
    {
        std::wstring vendor = SubsystemVendor(listed);

        if (vendor.empty() || (!maker.empty() && vendor != maker))
            return std::wstring();
        maker = vendor;
    }
    return maker;
}

static bool IsUnfit(HKEY root, const std::wstring &name)
{
    HKEY key;
    DWORD type = 0, value = 0, size = sizeof(value);
    bool unfit;

    if (RegOpenKeyExW(root, UnfitKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    unfit = RegQueryValueExW(key, name.c_str(), NULL, &type, (BYTE *)&value, &size) == ERROR_SUCCESS &&
            type == REG_DWORD && value != 0;
    RegCloseKey(key);
    return unfit;
}

static DWORD RememberUnfit(HKEY root, const std::wstring &name)
{
    HKEY key;
    DWORD value = 1, error;

    error = RegCreateKeyExW(root, UnfitKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (error)
        return error;
    error = RegSetValueExW(key, name.c_str(), 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);
    return error;
}

bool IsUnfitUpdate(HKEY root, const std::wstring &updateId, const std::wstring &hardwareId)
{
    if (updateId.empty() || hardwareId.empty())
        return false;
    return IsUnfit(root, updateId + L" " + hardwareId);
}

DWORD RememberUnfitUpdate(HKEY root, const std::wstring &updateId, const std::wstring &hardwareId)
{
    if (updateId.empty() || hardwareId.empty())
        return ERROR_INVALID_PARAMETER;
    return RememberUnfit(root, updateId + L" " + hardwareId);
}

DWORD RememberUnfitMatch(HKEY root, const std::wstring &matchingId, const std::wstring &hardwareId)
{
    if (matchingId.empty() || hardwareId.empty())
        return ERROR_INVALID_PARAMETER;
    return RememberUnfit(root, L"via " + matchingId + L" " + hardwareId);
}

bool IsUnfitOffer(HKEY root, const CatalogUpdate &update, const std::vector<std::wstring> &ids)
{
    int match;

    if (ids.empty())
        return false;
    if (IsUnfitUpdate(root, update.Id, ids.front()))
        return true;
    match = HardwareIdMatch(update, ids);
    return match > 0 && IsUnfit(root, L"via " + ids[ids.size() - match] + L" " + ids.front());
}

bool SupportsHardwareIds(const CatalogUpdate &update, const std::vector<std::wstring> &ids)
{
    std::wstring maker;

    if (update.HardwareIds.empty())
        return true;
    for (const std::wstring &id : ids)
    {
        std::wstring upper = Upper(id);

        if (std::find(update.HardwareIds.begin(), update.HardwareIds.end(), upper) != update.HardwareIds.end())
            return true;
    }
    if (update.HardwareIds.size() < ListedHardwareIds)
        return false;
    maker = BuildMaker(update);
    if (!maker.empty() && std::find_if(ids.begin(), ids.end(), [&maker](const std::wstring &id) {
            return SubsystemVendor(id) == maker;
        }) == ids.end())
    {
        return false;
    }
    for (const std::wstring &id : ids)
    {
        std::wstring core = Upper(HardwareIdCore(id));

        if (core.empty())
            continue;
        for (const std::wstring &listed : update.HardwareIds)
        {
            if (listed.compare(0, core.size(), core) == 0 &&
                (listed.size() == core.size() || listed[core.size()] == L'&'))
            {
                return true;
            }
        }
    }
    return false;
}

/* How closely an update fits the device: listing one of its hardware IDs, most specific first, beats sharing only
 * the device's vendor and device ID (a truncated list, or another OEM's subsystem of the same chip): the package of
 * another subsystem has no driver this device can install. */
int HardwareIdMatch(const CatalogUpdate &update, const std::vector<std::wstring> &ids)
{
    for (size_t i = 0; i < ids.size(); i++)
    {
        if (std::find(update.HardwareIds.begin(), update.HardwareIds.end(), Upper(ids[i])) != update.HardwareIds.end())
            return (int)(ids.size() - i);
    }
    return 0;
}

bool SubsystemVendorMatch(const CatalogUpdate &update, const std::vector<std::wstring> &ids)
{
    for (const std::wstring &id : ids)
    {
        std::wstring core = Upper(HardwareIdCore(id)), vendor = SubsystemVendor(id);

        if (core.empty() || vendor.empty())
            continue;
        for (const std::wstring &listed : update.HardwareIds)
        {
            if (listed.size() > core.size() && listed.compare(0, core.size(), core) == 0 &&
                listed[core.size()] == L'&' && SubsystemVendor(listed) == vendor)
            {
                return true;
            }
        }
    }
    return false;
}

bool NeedsInfVerification(const CatalogUpdate &update, const std::vector<std::wstring> &ids)
{
    if (update.HardwareIds.empty() || update.HardwareIds.size() < ListedHardwareIds)
        return false;
    if (HardwareIdMatch(update, ids) > 0)
        return false;
    for (const std::wstring &id : ids)
    {
        std::wstring core = Upper(HardwareIdCore(id));

        if (!core.empty() &&
            std::find(update.HardwareIds.begin(), update.HardwareIds.end(), core) != update.HardwareIds.end())
        {
            return false;
        }
    }
    return true;
}

void FilterOfferedUpdates(std::vector<CatalogUpdate> &updates, const std::vector<std::wstring> &ids,
                          OfferVerifier &verifier, size_t maxOffers)
{
    std::vector<CatalogUpdate> kept;

    for (const CatalogUpdate &update : updates)
    {
        if (!NeedsInfVerification(update, ids))
        {
            kept.push_back(update);
            continue;
        }
        if (kept.size() < maxOffers && verifier(update))
            kept.push_back(update);
    }
    updates.swap(kept);
}

std::wstring TitleClass(const std::wstring &title)
{
    static const WCHAR Suffix[] = L" Driver Update (";
    size_t end = title.rfind(L" - "), start;

    if (end != std::wstring::npos && end > 0)
    {
        start = title.rfind(L" - ", end - 1);
        return start == std::wstring::npos ? std::wstring() : title.substr(start + 3, end - start - 3);
    }
    end = title.rfind(Suffix);
    if (end == std::wstring::npos || end == 0)
        return std::wstring();
    start = title.rfind(L' ', end - 1);
    start = start == std::wstring::npos ? 0 : start + 1;
    return title.substr(start, end - start);
}

bool OffersFunctionDriver(const CatalogUpdate &update)
{
    std::wstring type = TitleClass(update.Title);

    return _wcsicmp(type.c_str(), L"Extension") != 0 && _wcsicmp(type.c_str(), L"SoftwareComponent") != 0;
}

/* Best first: the closest hardware match, then the best fit for this Windows, the latest date, the newest version */
void RankUpdates(std::vector<CatalogUpdate> &updates)
{
    std::stable_sort(updates.begin(), updates.end(), [](const CatalogUpdate &left, const CatalogUpdate &right) {
        ULONG leftDate = DateKey(left.LastUpdated), rightDate = DateKey(right.LastUpdated);

        if (left.Match != right.Match)
            return left.Match > right.Match;
        if (left.SameVendor != right.SameVendor)
            return left.SameVendor;
        if (left.Fit != right.Fit)
            return left.Fit > right.Fit;
        if (leftDate != rightDate)
            return leftDate > rightDate;
        return CompareVersions(left.Version, right.Version) > 0;
    });
}

std::vector<std::pair<ULONGLONG, ULONGLONG>> DownloadRanges(ULONGLONG size)
{
    std::vector<std::pair<ULONGLONG, ULONGLONG>> ranges;
    ULONGLONG count = std::min<ULONGLONG>(DownloadConnections, size / MinimumSegment), start = 0;

    if (count < 2)
        return ranges;
    for (ULONGLONG i = 0; i < count; i++)
    {
        ULONGLONG length = size / count + (i < size % count ? 1 : 0);

        ranges.push_back(std::make_pair(start, start + length - 1));
        start += length;
    }
    return ranges;
}

ULONGLONG ThrottleDelay(ULONGLONG windowStart, ULONGLONG now)
{
    if (windowStart && now - windowStart < ThrottleWindow + ThrottleMargin)
        return ThrottleWindow + ThrottleMargin - (now - windowStart);
    return ThrottlePoll;
}

ULONGLONG ThrottleWindowStart(ULONGLONG windowStart, ULONGLONG now)
{
    return !windowStart || now - windowStart >= ThrottleWindow ? now : windowStart;
}

ULONGLONG ThrottleJitter(ULONGLONG seed)
{
    seed ^= seed >> 33;
    seed *= 0xFF51AFD7ED558CCDULL;
    seed ^= seed >> 33;
    return seed % ThrottleSpread;
}

Catalog::Catalog()
    : m_Cancel(NULL), m_Throttle(NULL), m_Lock(NULL), m_Searches(0), m_DetailWorkers(DetailWorkers), m_Wait(true),
      m_Deferred(false)
{
    DWORD timeout = 30000;

    ULONG connections = DownloadConnections + 2;

    m_Session = InternetOpenW(L"LiberNT-Driver-Installer/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    InternetSetOptionW(NULL, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &connections, sizeof(connections));
    InternetSetOptionW(NULL, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &connections, sizeof(connections));
    if (m_Session)
    {
        InternetSetOptionW(m_Session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
        InternetSetOptionW(m_Session, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
        InternetSetOptionW(m_Session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    }
    m_Lock = CreateMutexW(NULL, FALSE, SearchLock);
}

Catalog::~Catalog()
{
    if (m_Lock)
        CloseHandle(m_Lock);
    if (m_Session)
        InternetCloseHandle(m_Session);
}

void Catalog::SetCancel(volatile LONG *cancel)
{
    m_Cancel = cancel;
}

void Catalog::SetThrottleCallback(ThrottleCallback *callback)
{
    m_Throttle = callback;
}

void Catalog::SetThrottleWait(bool wait)
{
    m_Wait = wait;
}

void Catalog::SetDetailWorkers(unsigned workers)
{
    m_DetailWorkers = workers ? workers : 1;
}

volatile LONG *Catalog::Cancel() const
{
    return m_Cancel;
}

ThrottleCallback *Catalog::Throttle() const
{
    return m_Throttle;
}

bool Catalog::Deferred() const
{
    return m_Deferred;
}

DWORD Catalog::WaitForSearchWindow()
{
    DWORD error;

    if (!m_Deferred)
        return ERROR_SUCCESS;
    error = WaitThrottle(ThrottleDelay(LoadWindowStart(), NowMilliseconds()) +
                         ThrottleJitter(GetTickCount64() ^ ((ULONGLONG)GetCurrentProcessId() << 32)));
    if (!error)
        m_Deferred = false;
    return error;
}

bool Catalog::Cancelled() const
{
    return m_Cancel && InterlockedCompareExchange(m_Cancel, 0, 0) != 0;
}

DWORD Catalog::LockSearches(bool &locked)
{
    locked = false;
    if (!m_Lock)
        return ERROR_SUCCESS;
    for (;;)
    {
        DWORD wait = WaitForSingleObject(m_Lock, 100);

        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED)
        {
            locked = true;
            return ERROR_SUCCESS;
        }
        if (wait != WAIT_TIMEOUT)
            return ERROR_SUCCESS;
        if (Cancelled())
            return ERROR_CANCELLED;
    }
}

DWORD Catalog::WaitThrottle(ULONGLONG delay)
{
    ULONGLONG end = GetTickCount64() + delay;

    if (m_Throttle)
        (*m_Throttle)((DWORD)((delay + 999) / 1000));
    while (!Cancelled() && GetTickCount64() < end)
        Sleep(100);
    if (m_Throttle)
        (*m_Throttle)(0);
    return Cancelled() ? ERROR_CANCELLED : ERROR_SUCCESS;
}

DWORD Catalog::OpenRequest(LPCWSTR verb, const std::wstring &url, HINTERNET &connection, HINTERNET &request)
{
    LPCWSTR accept[] = { L"*/*", NULL };
    URL_COMPONENTSW parts = { sizeof(parts) };
    WCHAR host[256], path[2048], extra[2048];
    DWORD flags;

    connection = NULL;
    request = NULL;
    if (!m_Session)
        return GetLastError() ? GetLastError() : ERROR_INTERNET_INTERNAL_ERROR;
    parts.lpszHostName = host;
    parts.dwHostNameLength = _countof(host);
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = _countof(path);
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = _countof(extra);
    if (!InternetCrackUrlW(url.c_str(), 0, 0, &parts))
        return GetLastError();
    if (parts.nScheme != INTERNET_SCHEME_HTTPS && parts.nScheme != INTERNET_SCHEME_HTTP)
        return ERROR_INTERNET_UNRECOGNIZED_SCHEME;
    connection = InternetConnectW(m_Session, std::wstring(host, parts.dwHostNameLength).c_str(), parts.nPort, NULL,
                                  NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!connection)
        return GetLastError();
    flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_UI | INTERNET_FLAG_NO_COOKIES |
            INTERNET_FLAG_IGNORE_REDIRECT_TO_HTTP | INTERNET_FLAG_IGNORE_REDIRECT_TO_HTTPS |
            (parts.nScheme == INTERNET_SCHEME_HTTPS ? INTERNET_FLAG_SECURE : 0);
    request = HttpOpenRequestW(connection, verb,
                               (std::wstring(path, parts.dwUrlPathLength) +
                                std::wstring(extra, parts.dwExtraInfoLength)).c_str(),
                               NULL, NULL, accept, flags, 0);
    if (!request)
        return GetLastError();
    return ERROR_SUCCESS;
}

DWORD Catalog::SendOnce(LPCWSTR verb, const std::wstring &url, const std::string &body, Sink &sink, DWORD &status,
                        LPCWSTR headers)
{
    static const WCHAR Form[] = L"Content-Type: application/x-www-form-urlencoded\r\n";
    HINTERNET connectionHandle, requestHandle;
    DWORD size = sizeof(status), error;
    ULONGLONG total = 0;
    WCHAR length[32] = L"";
    std::vector<BYTE> buffer(64 * 1024);

    status = 0;
    error = OpenRequest(verb, url, connectionHandle, requestHandle);
    InternetHandle connection(connectionHandle), request(requestHandle);
    if (error)
        return error;
    if (!HttpSendRequestW(request.Get(), body.empty() ? NULL : (headers ? headers : Form), body.empty() ? 0 : (DWORD)-1L,
                          body.empty() ? NULL : (LPVOID)body.data(), (DWORD)body.size()))
    {
        return GetLastError();
    }
    if (!HttpQueryInfoW(request.Get(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL))
        return GetLastError();
    if (status != 200)
        return status == 404 ? ERROR_FILE_NOT_FOUND : ERROR_BAD_NET_RESP;
    size = sizeof(length) - sizeof(WCHAR);
    if (HttpQueryInfoW(request.Get(), HTTP_QUERY_CONTENT_LENGTH, length, &size, NULL))
        total = _wcstoui64(length, NULL, 10);

    for (;;)
    {
        DWORD read = 0;

        if (Cancelled())
            return ERROR_CANCELLED;
        if (!InternetReadFile(request.Get(), buffer.data(), (DWORD)buffer.size(), &read))
            return GetLastError();
        if (!read)
            break;
        error = sink.Write(buffer.data(), read, total);
        if (error)
            return error;
    }
    return ERROR_SUCCESS;
}

DWORD Catalog::Send(LPCWSTR verb, const std::wstring &url, const std::string &body, Sink &sink, LPCWSTR headers)
{
    DWORD error = ERROR_SUCCESS;

    for (unsigned attempt = 0; attempt < MaximumAttempts; attempt++)
    {
        DWORD status = 0;

        if (Cancelled())
            return ERROR_CANCELLED;
        if (attempt)
        {
            for (DWORD waited = 0; waited < 1000 * attempt && !Cancelled(); waited += 100)
                Sleep(100);
            if (Cancelled())
                return ERROR_CANCELLED;
            error = sink.Reset();
            if (error)
                return error;
        }
        error = SendOnce(verb, url, body, sink, status, headers);
        if (!TransientError(error, status, attempt))
            break;
    }
    return error;
}

DWORD Catalog::Fetch(LPCWSTR verb, const std::wstring &url, const std::string &body, std::string &text,
                     LPCWSTR headers)
{
    class TextSink : public Sink
    {
    public:
        explicit TextSink(std::string &out) : m_Text(out) {}

        DWORD Write(const BYTE *data, DWORD size, ULONGLONG)
        {
            if (m_Text.size() + size > MaximumPage)
                return ERROR_BUFFER_OVERFLOW;
            m_Text.append((const char *)data, size);
            return ERROR_SUCCESS;
        }

        DWORD Reset()
        {
            m_Text.clear();
            return ERROR_SUCCESS;
        }

    private:
        std::string &m_Text;
    };
    TextSink sink(text);

    text.clear();
    return Send(verb, url, body, sink, headers);
}

DWORD Catalog::CallService(const std::wstring &url, const char *action, const std::string &body, std::string &text)
{
    static const WCHAR Soap[] = L"Content-Type: application/soap+xml; charset=utf-8\r\n";

    return Fetch(L"POST", url, ServiceEnvelope(url, action, body), text, Soap);
}

DWORD Catalog::OpenServiceSession()
{
    std::string text;
    DWORD error;

    if (!m_Cookie.empty())
        return ERROR_SUCCESS;
    error = CallService(UpdateService, "GetCookie",
                        std::string("<GetCookie xmlns=\"") + ServiceNamespace + "\"><lastChange>" +
                            ServiceTime(-24 * 60 * 60) + "</lastChange><currentTime>" + ServiceTime(0) +
                            "</currentTime><protocolVersion>2.0</protocolVersion></GetCookie>",
                        text);
    if (error)
        return error;
    m_Cookie = Element(text, "GetCookieResult");
    return m_Cookie.empty() ? ERROR_LNTDRV_CATALOG_FORMAT : ERROR_SUCCESS;
}

DWORD Catalog::QueryOffers(SearchPlan &plan)
{
    std::vector<CatalogUpdate> offers;
    std::string device, text;
    std::wstring name = plan.Ids.empty() ? std::wstring() : plan.Ids.front();
    DWORD error = ERROR_SUCCESS;

    plan.Offered = true;
    if (plan.HardwareIds.empty() && plan.CompatibleIds.empty())
        return ERROR_SUCCESS;
    device = "<Device><HardwareIDs>" + IdStrings(plan.HardwareIds) + "</HardwareIDs><CompatibleIDs>" +
             IdStrings(plan.CompatibleIds) + "</CompatibleIDs></Device>";
    for (unsigned attempt = 0; attempt < 2; attempt++)
    {
        bool reused = !m_Cookie.empty();

        error = OpenServiceSession();
        if (error)
            break;
        error = CallService(
            UpdateService, "SyncUpdates",
            std::string("<SyncUpdates xmlns=\"") + ServiceNamespace + "\"><cookie>" + m_Cookie +
                "</cookie><parameters><ExpressQuery>false</ExpressQuery><SystemSpec>" + device +
                "</SystemSpec><SkipSoftwareSync>true</SkipSoftwareSync><ExtendedUpdateInfoParameters>"
                "<XmlUpdateFragmentTypes><XmlUpdateFragmentType>Extended</XmlUpdateFragmentType>"
                "<XmlUpdateFragmentType>LocalizedProperties</XmlUpdateFragmentType></XmlUpdateFragmentTypes>"
                "<Locales><string>en-US</string></Locales></ExtendedUpdateInfoParameters><ProductsParameters>"
                "<SyncCurrentVersionOnly>false</SyncCurrentVersionOnly><DeviceAttributes>" +
                XmlEscape(DeviceAttributes()) + "</DeviceAttributes><CallerAttributes>" + XmlEscape(ServiceCaller) +
                "</CallerAttributes><Products></Products></ProductsParameters></parameters></SyncUpdates>",
            text);
        if (error != ERROR_BAD_NET_RESP || !reused)
            break;
        m_Cookie.clear();
    }
    if (!error)
        error = ParseUpdateOffers(text, offers);
    if (error)
    {
        Trace(L"scan: " + name + L": Windows Update query failed: " + CodeText(error));
        return error;
    }
    for (CatalogUpdate &offer : offers)
    {
        if (IsUnfitOffer(HKEY_LOCAL_MACHINE, offer, plan.Ids))
        {
            plan.Unfit++;
            continue;
        }
        offer.Architecture = NativeArchitecture();
        offer.Match = HardwareIdMatch(offer, plan.Ids);
        plan.Supported = true;
        plan.Updates.push_back(offer);
    }
    Trace(L"scan: " + name + L": Windows Update offers " + NumberText(plan.Updates.size()) + L" update(s)");
    return ERROR_SUCCESS;
}

DWORD Catalog::SearchPage(const std::wstring &query, unsigned page, std::vector<CatalogUpdate> &updates, bool &last)
{
    std::wstring key = query + L"#" + NumberText(page);
    auto cached = m_Pages.find(key);
    std::wstring url = std::wstring(CatalogRoot) + L"Search.aspx?q=" + Wide(UrlEncode(Utf8(query))) +
                       L"&scol=DateComputed&sdir=desc" + (page ? L"&p=" + NumberText(page) : std::wstring());
    std::string html;
    size_t rows = 0;
    DWORD error;

    updates.clear();
    last = true;
    if (cached != m_Pages.end())
    {
        updates = cached->second.first;
        last = cached->second.second;
        return ERROR_SUCCESS;
    }
    for (;;)
    {
        bool locked, claimed = true;

        error = LockSearches(locked);
        if (error)
            return error;
        if (LoadSearch(key, query, updates, last))
        {
            if (locked)
                ReleaseMutex(m_Lock);
            m_Pages[key] = std::make_pair(updates, last);
            return ERROR_SUCCESS;
        }
        if (!m_Wait && m_Deferred)
        {
            if (locked)
                ReleaseMutex(m_Lock);
            return ERROR_LNTDRV_CATALOG_THROTTLED;
        }
        if (locked)
        {
            claimed = ClaimSearch(key);
            ReleaseMutex(m_Lock);
        }
        if (!claimed)
        {
            if (Cancelled())
                return ERROR_CANCELLED;
            Sleep(100);
            continue;
        }
        error = Fetch(L"GET", url, std::string(), html);
        if (!error)
            error = ParseResults(html, query, updates, rows);
        if (locked)
            LockSearches(locked);
        if (locked)
            ReleaseSearch(key);
        if (!error)
        {
            m_Searches++;
            m_Deferred = false;
            SaveWindowStart(ThrottleWindowStart(LoadWindowStart(), NowMilliseconds()));
            last = rows < RowsPerPage || LastPage(html);
            SaveSearch(key, updates, last);
        }
        if (locked)
            ReleaseMutex(m_Lock);
        if (error != ERROR_LNTDRV_CATALOG_THROTTLED)
            break;
        if (!m_Wait)
        {
            m_Deferred = true;
            return error;
        }
        error = WaitThrottle(ThrottleDelay(LoadWindowStart(), NowMilliseconds()) +
                             ThrottleJitter(GetTickCount64() ^ ((ULONGLONG)GetCurrentProcessId() << 32)));
        if (error)
            return error;
    }
    if (error)
        return error;
    m_Pages[key] = std::make_pair(updates, last);
    return ERROR_SUCCESS;
}

DWORD Catalog::QueryDetails(CatalogUpdate &update)
{
    auto cached = m_Details.find(update.Id);
    std::string html;
    std::wstring models;
    size_t pos, end;
    DWORD error;

    if (cached != m_Details.end())
    {
        CopyDetails(update, cached->second);
        return ERROR_SUCCESS;
    }
    if (LoadDetails(update))
    {
        m_Details[update.Id] = update;
        return ERROR_SUCCESS;
    }
    error = Fetch(L"GET", std::wstring(CatalogRoot) + L"ScopedViewInline.aspx?updateid=" + update.Id, std::string(),
                  html);
    if (error)
        return error;
    pos = html.find("id=\"archDiv\"");
    if (pos == std::string::npos)
        return ERROR_LNTDRV_CATALOG_FORMAT;
    pos = html.find("</span>", pos);
    end = pos == std::string::npos ? pos : html.find("</div>", pos);
    if (end == std::string::npos)
        return ERROR_LNTDRV_CATALOG_FORMAT;
    update.Architecture = HtmlText(html.substr(pos + 7, end - pos - 7));
    models = HtmlText(Inner(html, "id=\"ScopedViewHandler_driverModel\"", "</span>"));
    update.Model = models.substr(0, models.find(L','));
    while (!update.Model.empty() && update.Model[update.Model.size() - 1] == L' ')
        update.Model.pop_back();
    update.DriverVersion = HtmlText(Inner(html, "id=\"ScopedViewHandler_version\"", "</span>"));
    update.HardwareIds.clear();
    pos = html.find("id=\"driverhwIDs\"");
    if (pos != std::string::npos)
    {
        static const std::string Item = "<div style=\"padding-bottom: 0.3em;\">";
        size_t stop = html.find("ScopedViewHandler_labelSupportedUpdateIDs", pos);
        std::string block = html.substr(pos, stop == std::string::npos ? std::string::npos : stop - pos);

        for (size_t at = block.find(Item); at != std::string::npos; at = block.find(Item, at + Item.size()))
        {
            size_t close = block.find("</div>", at);
            std::wstring id;

            if (close == std::string::npos)
                break;
            id = Upper(HtmlText(block.substr(at + Item.size(), close - at - Item.size())));
            if (!id.empty())
                update.HardwareIds.push_back(id);
        }
    }
    update.Detailed = true;
    UseDriverVersion(update);
    m_Details[update.Id] = update;
    SaveDetails(update);
    return ERROR_SUCCESS;
}

DWORD Catalog::QueryAllDetails(std::vector<CatalogUpdate> &updates)
{
    std::vector<CatalogUpdate *> pending;
    std::vector<HANDLE> threads;
    DetailsWork work = { &pending, -1, m_Cancel, ERROR_SUCCESS };

    for (CatalogUpdate &update : updates)
    {
        auto cached = m_Details.find(update.Id);

        if (cached != m_Details.end())
        {
            CopyDetails(update, cached->second);
        }
        else if (LoadDetails(update))
        {
            m_Details[update.Id] = update;
        }
        else
        {
            pending.push_back(&update);
        }
    }
    for (size_t i = 0; i < pending.size() && i < m_DetailWorkers; i++)
    {
        HANDLE thread = CreateThread(NULL, 0, DetailsWorker, &work, 0, NULL);
        if (thread)
            threads.push_back(thread);
    }
    if (threads.empty())
        DetailsWorker(&work);
    else
        WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, INFINITE);
    for (HANDLE thread : threads)
        CloseHandle(thread);
    for (CatalogUpdate *update : pending)
    {
        if (update->Detailed)
            m_Details[update->Id] = *update;
    }
    if (Cancelled())
        return ERROR_CANCELLED;
    return (DWORD)work.Error;
}

DWORD Catalog::Finish(SearchPlan &plan) const
{
    std::wstring device = plan.Ids.empty() ? std::wstring() : plan.Ids.front();
    std::wstring skipped = plan.OtherMakers ? L", " + NumberText(plan.OtherMakers) +
                                                  L" other maker's build(s) of the chip skipped"
                                            : std::wstring();

    if (plan.Unfit)
        skipped += L", " + NumberText(plan.Unfit) + L" update(s) already found without a driver for it skipped";

    plan.Complete = true;
    if (!plan.Updates.empty())
    {
        RankUpdates(plan.Updates);
        const CatalogUpdate &best = plan.Updates.front();

        Trace(L"scan: " + device + L": " + NumberText(plan.Updates.size()) + L" update(s) fit" + skipped +
              L"; best " + best.Title + L" " + best.Version + L", update " + best.Id +
              (best.Match ? L", lists " + plan.Ids[plan.Ids.size() - best.Match]
                          : L", lists only the chip (list cut at " + NumberText(best.HardwareIds.size()) +
                                L" IDs)"));
        plan.Error = ERROR_SUCCESS;
        return plan.Error;
    }
    if (!plan.Rows)
        plan.Error = plan.Failure ? plan.Failure : ERROR_NOT_FOUND;
    else if (!plan.Fits)
        plan.Error = ERROR_LNTDRV_OTHER_WINDOWS;
    else if (!plan.Supported)
        plan.Error = ERROR_NOT_FOUND;
    else
        plan.Error = ERROR_LNTDRV_OTHER_ARCH;
    for (const std::wstring &other : plan.Others)
        plan.OtherArchitectures += (plan.OtherArchitectures.empty() ? L"" : L", ") + other;
    Trace(L"scan: " + device + L": no update" + skipped + L" (" + (plan.Rows ? L"rows found" : L"no rows") +
          (plan.Fits ? L", fits this Windows" : L"") + (plan.Supported ? L", lists the device" : L"") + L"): " +
          CodeText(plan.Error));
    return plan.Error;
}

DWORD Catalog::NextTerm(SearchPlan &plan) const
{
    if (!plan.Updates.empty())
        return Finish(plan);
    plan.Term++;
    plan.Page = 0;
    plan.Detailed = 0;
    plan.Seen.clear();
    if (plan.Term >= plan.Terms.size())
        return Finish(plan);
    return ERROR_SUCCESS;
}

DWORD Catalog::Advance(SearchPlan &plan)
{
    SystemTarget system = CurrentSystem();
    std::vector<CatalogUpdate> found, fresh;
    bool last = true;
    DWORD error;

    if (plan.Complete)
        return plan.Error;
    if (!plan.Offered)
    {
        error = QueryOffers(plan);
        if (error == ERROR_CANCELLED)
            return error;
        if (!plan.Updates.empty())
            return Finish(plan);
    }
    if (plan.Term >= plan.Terms.size())
        return Finish(plan);
    error = SearchPage(plan.Terms[plan.Term], plan.Page, found, last);
    if (error == ERROR_CANCELLED || StopsCatalogScan(error))
        return error;
    if (error)
    {
        plan.Failure = error;
        return NextTerm(plan);
    }
    plan.Rows = plan.Rows || !found.empty();
    for (CatalogUpdate &row : found)
    {
        std::wstring key = Key(row);

        row.Fit = ProductFit(row.Products, system);
        if (row.Fit <= 0 || std::find(plan.Seen.begin(), plan.Seen.end(), key) != plan.Seen.end())
            continue;
        plan.Seen.push_back(key);
        fresh.push_back(row);
    }
    plan.Fits = plan.Fits || !fresh.empty();
    if (fresh.size() > MaximumDetails - plan.Detailed)
        fresh.resize(MaximumDetails - plan.Detailed);
    plan.Detailed += fresh.size();
    error = QueryAllDetails(fresh);
    if (error)
        return error;
    for (const CatalogUpdate &update : fresh)
    {
        if (!update.Detailed || !OffersFunctionDriver(update))
            continue;
        if (!SupportsHardwareIds(update, plan.Ids))
        {
            if (update.HardwareIds.size() >= ListedHardwareIds && !BuildMaker(update).empty())
                plan.OtherMakers++;
            continue;
        }
        if (IsUnfitOffer(HKEY_LOCAL_MACHINE, update, plan.Ids))
        {
            plan.Unfit++;
            continue;
        }
        plan.Supported = true;
        if (ArchitectureMatches(update.Architecture))
        {
            plan.Updates.push_back(update);
            plan.Updates.back().Match = HardwareIdMatch(update, plan.Ids);
            plan.Updates.back().SameVendor = SubsystemVendorMatch(update, plan.Ids);
            continue;
        }
        if (plan.OtherModel.empty() && HardwareIdMatch(update, plan.Ids) > 0)
            plan.OtherModel = update.Model;
        if (std::find(plan.Others.begin(), plan.Others.end(), update.Architecture) == plan.Others.end())
            plan.Others.push_back(update.Architecture);
    }
    plan.Page++;
    if (plan.Updates.size() >= WantedMatches || last || plan.Page >= MaximumPages || plan.Detailed >= MaximumDetails)
    {
        if (plan.Updates.empty() && !last)
        {
            for (const std::wstring &term : CatalogNarrowerTerms(plan.Terms[plan.Term], plan.Ids))
            {
                if (std::find_if(plan.Terms.begin(), plan.Terms.end(), [&term](const std::wstring &other) {
                        return _wcsicmp(other.c_str(), term.c_str()) == 0;
                    }) == plan.Terms.end())
                {
                    plan.Terms.push_back(term);
                }
            }
        }
        return NextTerm(plan);
    }
    return ERROR_SUCCESS;
}

DWORD Catalog::FindUpdates(const SearchPlan &seed, std::vector<CatalogUpdate> &updates)
{
    SearchPlan plan;

    updates.clear();
    m_OtherArchitectures.clear();
    m_OtherModel.clear();
    plan.Ids = seed.Ids;
    plan.Terms = CatalogSearchTerms(seed.Ids);
    plan.HardwareIds = seed.HardwareIds;
    plan.CompatibleIds = seed.CompatibleIds;
    while (!plan.Complete)
    {
        DWORD error = Advance(plan);

        if (error == ERROR_CANCELLED || (!plan.Complete && StopsCatalogScan(error)))
            return error;
    }
    updates = plan.Updates;
    m_OtherArchitectures = plan.OtherArchitectures;
    m_OtherModel = plan.OtherModel;
    return plan.Error;
}

unsigned Catalog::Searches() const
{
    return m_Searches;
}

void Catalog::AddSearches(unsigned count)
{
    m_Searches += count;
}

const std::wstring &Catalog::OtherArchitectures() const
{
    return m_OtherArchitectures;
}

const std::wstring &Catalog::OtherModel() const
{
    return m_OtherModel;
}

DWORD Catalog::QueryFiles(const std::wstring &id, std::vector<CatalogFile> &files)
{
    static const std::string Marker = "downloadInformation[0].files[";
    std::string idA = Utf8(id), text, body;
    std::map<unsigned, CatalogFile> found;
    size_t pos = 0;
    DWORD error;

    files.clear();
    body = "updateIDs=" + UrlEncode("[{\"size\":0,\"languages\":\"\",\"uidInfo\":\"" + idA +
                                    "\",\"updateID\":\"" + idA + "\"}]");
    error = Fetch(L"POST", std::wstring(CatalogRoot) + L"DownloadDialog.aspx", body, text);
    if (error)
        return error;

    while ((pos = text.find(Marker, pos)) != std::string::npos)
    {
        size_t index = pos + Marker.size(), close = text.find("].", index), field, quote, end;
        unsigned number;
        std::string name, value;

        pos = index;
        if (close == std::string::npos || close == index || close - index > 3)
            continue;
        number = (unsigned)strtoul(text.substr(index, close - index).c_str(), NULL, 10);
        field = close + 2;
        quote = text.find('\'', field);
        if (quote == std::string::npos || text.find('\n', field) < quote)
            continue;
        end = text.find('\'', quote + 1);
        if (end == std::string::npos)
            continue;
        name = text.substr(field, text.find_first_of(" =", field) - field);
        value = text.substr(quote + 1, end - quote - 1);
        if (name == "url")
            found[number].Url = Wide(value);
        else if (name == "fileName")
            found[number].FileName = Wide(value);
        else if (name == "digest")
        {
            DWORD size = 0;
            if (CryptStringToBinaryA(value.c_str(), (DWORD)value.size(), CRYPT_STRING_BASE64, NULL, &size, NULL,
                                     NULL) && size == 20)
            {
                found[number].Sha1.resize(size);
                CryptStringToBinaryA(value.c_str(), (DWORD)value.size(), CRYPT_STRING_BASE64, found[number].Sha1.data(),
                                     &size, NULL, NULL);
            }
        }
        pos = end;
    }
    if (found.empty() && text.find("downloadInformation") == std::string::npos)
        return ERROR_LNTDRV_CATALOG_FORMAT;

    for (const auto &entry : found)
    {
        const CatalogFile &file = entry.second;
        URL_COMPONENTSW parts = { sizeof(parts) };

        parts.dwHostNameLength = 1;
        if (file.Url.empty() || file.Sha1.size() != 20 || !InternetCrackUrlW(file.Url.c_str(), 0, 0, &parts) ||
            !AllowedDownloadHost(std::wstring(parts.lpszHostName, parts.dwHostNameLength)))
        {
            return ERROR_INVALID_DATA;
        }
        files.push_back(file);
    }
    return files.empty() ? ERROR_NOT_FOUND : ERROR_SUCCESS;
}

DWORD Catalog::QueryFiles(const CatalogUpdate &update, std::vector<CatalogFile> &files)
{
    std::string text;
    DWORD error;

    if (update.Revision.empty())
        return QueryFiles(update.Id, files);
    files.clear();
    error = CallService(SecuredUpdateService, "GetExtendedUpdateInfo2",
                        std::string("<GetExtendedUpdateInfo2 xmlns=\"") + ServiceNamespace +
                            "\"><updateIDs><UpdateIdentity><UpdateID>" + XmlEscape(Utf8(update.Id)) +
                            "</UpdateID><RevisionNumber>" + XmlEscape(Utf8(update.Revision)) +
                            "</RevisionNumber></UpdateIdentity></updateIDs><infoTypes>"
                            "<XmlUpdateFragmentType>FileUrl</XmlUpdateFragmentType>"
                            "<XmlUpdateFragmentType>FileDecryption</XmlUpdateFragmentType></infoTypes>"
                            "<deviceAttributes>" + XmlEscape(DeviceAttributes()) +
                            "</deviceAttributes><callerAttributes>" + XmlEscape(ServiceCaller) +
                            "</callerAttributes></GetExtendedUpdateInfo2>",
                        text);
    if (error)
        return error;
    return ParseFileLocations(text, update, files);
}

DWORD Catalog::QuerySize(const std::wstring &url, ULONGLONG &size, bool &ranges)
{
    HINTERNET connectionHandle, requestHandle;
    WCHAR text[64] = L"";
    DWORD status = 0, length = sizeof(status), error;

    size = 0;
    ranges = false;
    error = OpenRequest(L"HEAD", url, connectionHandle, requestHandle);
    InternetHandle connection(connectionHandle), request(requestHandle);
    if (error)
        return error;
    if (!HttpSendRequestW(request.Get(), NULL, 0, NULL, 0))
        return GetLastError();
    if (!HttpQueryInfoW(request.Get(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &length, NULL))
        return GetLastError();
    if (status != 200)
        return ERROR_BAD_NET_RESP;
    length = sizeof(text) - sizeof(WCHAR);
    if (HttpQueryInfoW(request.Get(), HTTP_QUERY_CONTENT_LENGTH, text, &length, NULL))
        size = _wcstoui64(text, NULL, 10);
    text[0] = L'\0';
    length = sizeof(text) - sizeof(WCHAR);
    if (HttpQueryInfoW(request.Get(), HTTP_QUERY_ACCEPT_RANGES, text, &length, NULL))
        ranges = _wcsicmp(text, L"bytes") == 0;
    return ERROR_SUCCESS;
}

DWORD Catalog::FetchRange(Segment &segment, HANDLE file, DWORD &status)
{
    ULONGLONG from = segment.From + segment.Done;
    std::wstring range = L"Range: bytes=" + NumberText(from) + L"-" + NumberText(segment.To) + L"\r\n";
    std::wstring expected = L"bytes " + NumberText(from) + L"-";
    HINTERNET connectionHandle, requestHandle;
    WCHAR answered[128] = L"";
    DWORD size = sizeof(status), error;
    LARGE_INTEGER offset;
    std::vector<BYTE> buffer(64 * 1024);

    status = 0;
    error = OpenRequest(L"GET", *segment.Url, connectionHandle, requestHandle);
    InternetHandle connection(connectionHandle), request(requestHandle);
    if (error)
        return error;
    if (!HttpSendRequestW(request.Get(), range.c_str(), (DWORD)-1L, NULL, 0))
        return GetLastError();
    if (!HttpQueryInfoW(request.Get(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL))
        return GetLastError();
    if (status != 206)
        return ERROR_BAD_NET_RESP;
    size = sizeof(answered) - sizeof(WCHAR);
    if (!HttpQueryInfoW(request.Get(), HTTP_QUERY_CONTENT_RANGE, answered, &size, NULL) ||
        _wcsnicmp(answered, expected.c_str(), expected.size()) != 0)
    {
        return ERROR_BAD_NET_RESP;
    }
    offset.QuadPart = (LONGLONG)from;
    if (!SetFilePointerEx(file, offset, NULL, FILE_BEGIN))
        return GetLastError();
    for (;;)
    {
        DWORD read = 0, written = 0;

        if (Cancelled())
            return ERROR_CANCELLED;
        if (!InternetReadFile(request.Get(), buffer.data(), (DWORD)buffer.size(), &read))
            return GetLastError();
        if (!read)
            break;
        if (segment.From + segment.Done + read > segment.To + 1)
            return ERROR_BAD_NET_RESP;
        if (!WriteFile(file, buffer.data(), read, &written, NULL) || written != read)
            return GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
        segment.Done += read;
        InterlockedExchangeAdd64(segment.Received, (LONG64)read);
    }
    return segment.From + segment.Done == segment.To + 1 ? ERROR_SUCCESS : ERROR_INTERNET_CONNECTION_RESET;
}

DWORD Catalog::FetchSegment(Segment &segment)
{
    HANDLE file = CreateFileW(segment.Path->c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    unsigned failures = 0;
    DWORD error = ERROR_SUCCESS;

    if (file == INVALID_HANDLE_VALUE)
        return GetLastError();
    while (failures < MaximumAttempts)
    {
        ULONGLONG before = segment.Done;
        DWORD status = 0;

        for (DWORD waited = 0; waited < 1000 * failures && !Cancelled(); waited += 100)
            Sleep(100);
        if (Cancelled())
        {
            error = ERROR_CANCELLED;
            break;
        }
        error = FetchRange(segment, file, status);
        if (!error || !TransientError(error, status, failures))
            break;
        failures = segment.Done > before ? 1 : failures + 1;
    }
    CloseHandle(file);
    return error;
}

DWORD WINAPI Catalog::SegmentMain(LPVOID parameter)
{
    Segment *segment = (Segment *)parameter;

    segment->Error = segment->Owner->FetchSegment(*segment);
    return 0;
}

DWORD Catalog::DownloadSegments(const std::wstring &url, const std::wstring &path, ULONGLONG size,
                                ProgressCallback *progress)
{
    std::vector<std::pair<ULONGLONG, ULONGLONG>> ranges = DownloadRanges(size);
    std::vector<Segment> segments(ranges.size());
    std::vector<HANDLE> threads;
    volatile LONG64 received = 0;
    LARGE_INTEGER end;
    HANDLE file;
    DWORD error = ERROR_SUCCESS;

    file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return GetLastError();
    end.QuadPart = (LONGLONG)size;
    if (!SetFilePointerEx(file, end, NULL, FILE_BEGIN) || !SetEndOfFile(file))
        error = GetLastError();
    CloseHandle(file);
    if (error)
        return error;
    for (size_t i = 0; i < ranges.size(); i++)
    {
        HANDLE thread;

        segments[i] = Segment{ this, &url, &path, ranges[i].first, ranges[i].second, 0, &received, ERROR_SUCCESS };
        thread = CreateThread(NULL, 0, SegmentMain, &segments[i], 0, NULL);
        if (thread)
            threads.push_back(thread);
        else
            segments[i].Error = FetchSegment(segments[i]);
    }
    while (!threads.empty())
    {
        DWORD wait = WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, 100);

        if (progress)
            (*progress)((ULONGLONG)InterlockedCompareExchange64(&received, 0, 0), size);
        if (wait == WAIT_TIMEOUT)
            continue;
        if (wait >= WAIT_OBJECT_0 + threads.size())
        {
            for (HANDLE thread : threads)
                WaitForSingleObject(thread, INFINITE);
        }
        break;
    }
    for (HANDLE thread : threads)
        CloseHandle(thread);
    for (const Segment &segment : segments)
    {
        if (segment.Error)
            return segment.Error;
    }
    if (progress)
        (*progress)(size, size);
    return ERROR_SUCCESS;
}

DWORD Catalog::DownloadStream(const std::wstring &url, const std::wstring &path, ProgressCallback *progress)
{
    class FileSink : public Sink
    {
    public:
        FileSink(HANDLE handle, ProgressCallback *progress) : m_Handle(handle), m_Progress(progress), m_Received(0) {}

        DWORD Write(const BYTE *data, DWORD size, ULONGLONG total)
        {
            DWORD written = 0;

            if (!WriteFile(m_Handle, data, size, &written, NULL) || written != size)
                return GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
            m_Received += size;
            if (m_Progress)
                (*m_Progress)(m_Received, total);
            return ERROR_SUCCESS;
        }

        DWORD Reset()
        {
            m_Received = 0;
            if (SetFilePointer(m_Handle, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER || !SetEndOfFile(m_Handle))
                return GetLastError();
            return ERROR_SUCCESS;
        }

    private:
        HANDLE m_Handle;
        ProgressCallback *m_Progress;
        ULONGLONG m_Received;
    };
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD error;

    if (handle == INVALID_HANDLE_VALUE)
        return GetLastError();
    {
        FileSink sink(handle, progress);

        error = Send(L"GET", url, std::string(), sink);
    }
    CloseHandle(handle);
    return error;
}

DWORD Catalog::Download(const CatalogFile &file, const std::wstring &path, ProgressCallback *progress)
{
    std::vector<BYTE> digest;
    std::wstring partial = path + L".partial";
    ULONGLONG size = 0;
    bool ranges = false;
    DWORD error;

    if (HashFile(path, BCRYPT_SHA1_ALGORITHM, digest) == ERROR_SUCCESS && digest == file.Sha1)
    {
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (progress && GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
        {
            ULONGLONG length = ((ULONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow;
            (*progress)(length, length);
        }
        return ERROR_SUCCESS;
    }
    if (QuerySize(file.Url, size, ranges) == ERROR_SUCCESS && ranges && DownloadRanges(size).size() > 1)
        error = DownloadSegments(file.Url, partial, size, progress);
    else
        error = DownloadStream(file.Url, partial, progress);
    if (!error)
        error = HashFile(partial, BCRYPT_SHA1_ALGORITHM, digest);
    if (!error && (file.Sha1.empty() || digest != file.Sha1))
        error = ERROR_CRC;
    if (!error && !MoveFileExW(partial.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        error = GetLastError();
    if (error)
        DeleteFileW(partial.c_str());
    return error;
}

std::wstring NativeArchitecture()
{
    SYSTEM_INFO info;

    GetNativeSystemInfo(&info);
    switch (info.wProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_AMD64:
            return L"AMD64";
        case PROCESSOR_ARCHITECTURE_ARM64:
            return L"ARM64";
        case PROCESSOR_ARCHITECTURE_INTEL:
            return L"X86";
        default:
            return std::wstring();
    }
}

SystemTarget CurrentSystem()
{
    typedef LONG(WINAPI * GET_VERSION)(OSVERSIONINFOEXW *);
    GET_VERSION getVersion = (GET_VERSION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOEXW info = { sizeof(info) };
    SystemTarget system;

    if (getVersion && getVersion(&info) == 0)
    {
        system.Major = info.dwMajorVersion;
        system.Minor = info.dwMinorVersion;
        system.Build = info.dwBuildNumber;
        system.Server = info.wProductType != VER_NT_WORKSTATION;
    }
    if (!system.Build)
        system.Build = MAXDWORD;
    return system;
}

bool ArchitectureMatches(const std::wstring &architecture)
{
    std::wstring native = NativeArchitecture(), upper = Upper(architecture), token;
    bool known = false;

    upper += L',';
    for (WCHAR c : upper)
    {
        if (c == L',' || c == L' ' || c == L'/' || c == L';')
        {
            if (token == L"X64")
                token = L"AMD64";
            if (token == L"AMD64" || token == L"ARM64" || token == L"X86")
            {
                known = true;
                if (token == native)
                    return true;
            }
            token.clear();
        }
        else
        {
            token += c;
        }
    }
    return !known;
}

int ProductFit(const std::wstring &products, const SystemTarget &system)
{
    static const NamedBuild Client11[] = {
        { L"25H2", 26200 }, { L"24H2", 26100 }, { L"GERMANIUM", 26100 }, { L"23H2", 22631 },
        { L"22H2", 22621 }, { L"NICKEL", 22621 }, { L"21H2", 22000 }, { L"COBALT", 22000 },
    };
    static const NamedBuild Client10[] = {
        { L"VIBRANIUM", 19041 }, { L"22H2", 19045 }, { L"21H2", 19044 }, { L"21H1", 19043 },
        { L"20H2", 19042 }, { L"2004", 19041 }, { L"1909", 18363 }, { L"1903", 18362 },
        { L"1809", 17763 }, { L"1803", 17134 }, { L"1709", 16299 }, { L"FALL CREATORS", 16299 },
        { L"1703", 15063 }, { L"CREATORS", 15063 }, { L"1607", 14393 }, { L"ANNIVERSARY", 14393 },
        { L"1511", 10586 },
    };
    static const NamedBuild Servers[] = {
        { L"2025", 26100 }, { L"23H2", 25398 }, { L"2022", 20348 }, { L"IRON", 20348 }, { L"2019", 17763 },
        { L"1809", 17763 }, { L"1803", 17134 }, { L"1709", 16299 }, { L"2016", 14393 },
    };
    static const WCHAR *const LegacyServers[] = { L"2000", L"2003", L"2008", L"2012" };
    std::wstring upper = Upper(products);
    size_t pos = upper.find(L"WINDOWS");

    while (pos != std::wstring::npos)
    {
        size_t next = upper.find(L"WINDOWS", pos + 7);
        std::wstring entry = upper.substr(pos, next == std::wstring::npos ? std::wstring::npos : next - pos);
        bool client = false, server = false;
        ULONG build = 0;

        pos = next;
        if (entry.find(L"SERVER") != std::wstring::npos)
        {
            if (ContainsAny(entry, LegacyServers))
                continue;
            server = true;
            build = FindBuild(entry, Servers, 14393);
        }
        else if (entry.compare(0, 10, L"WINDOWS 11") == 0 || entry.compare(0, 9, L"WINDOWS -") == 0)
        {
            client = true;
            build = FindBuild(entry, Client11, 22000);
        }
        else if (entry.compare(0, 10, L"WINDOWS 10") == 0)
        {
            client = true;
            server = entry.compare(0, 20, L"WINDOWS 10 AND LATER") == 0;
            build = FindBuild(entry, Client10, 10240);
        }
        else
        {
            continue;
        }
        if (((system.Server && server) || (!system.Server && client)) && build <= system.Build)
            return 2;
    }
    return 0;
}

int CompareVersions(const std::wstring &left, const std::wstring &right)
{
    const WCHAR *a = left.c_str(), *b = right.c_str();

    while (*a || *b)
    {
        ULONGLONG x = _wcstoui64(a, (WCHAR **)&a, 10), y = _wcstoui64(b, (WCHAR **)&b, 10);

        if (x != y)
            return x > y ? 1 : -1;
        while (*a && *a != L'.')
            a++;
        while (*b && *b != L'.')
            b++;
        if (*a == L'.')
            a++;
        if (*b == L'.')
            b++;
    }
    return 0;
}

ULONG DateKey(const std::wstring &date)
{
    unsigned month = 0, day = 0, year = 0;

    if (swscanf(date.c_str(), L"%u/%u/%u", &month, &day, &year) != 3)
        return 0;
    return year * 10000 + month * 100 + day;
}

}
