/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sends the requests of page scripts and keeps the sites apart from each other
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include "webaddress.h"

#include <functional>
#include <initializer_list>
#include <set>
#include <utility>

namespace lntweb
{

typedef std::vector<std::pair<std::string, std::string>> HeaderList;

/* "https://host:port" of a web address, or "null" for every other one, which is never equal to another origin */
inline std::string
WebOrigin(const std::string &Address)
{
    std::string Scheme = LowerCase(Address.substr(0, SchemeLength(Address)));

    if ((Scheme != "http" && Scheme != "https") || Address.compare(Scheme.size(), 3, "://") != 0)
        return "null";
    size_t Start = Scheme.size() + 3, End = std::min(Address.find_first_of("/?#", Start), Address.size());
    std::string Authority = Address.substr(Start, End - Start);
    size_t User = Authority.find('@');
    /* Other parsers could find another host in these */
    if (std::any_of(Authority.begin(), Authority.end(), [](unsigned char Letter) { return Letter <= ' ' || Letter == 0x7F || Letter == '\\'; }) ||
        User != Authority.rfind('@'))
        return "null";
    if (User != std::string::npos)
        Authority.erase(0, User + 1);
    size_t Colon = Authority.find(':', Authority[0] == '[' ? std::min(Authority.find(']'), Authority.size()) : 0);
    std::string Port = Colon == std::string::npos ? std::string() : Authority.substr(Colon + 1);
    Authority.erase(std::min(Colon, Authority.size()));
    if (Authority.empty() || Port.find_first_not_of("0123456789") != std::string::npos)
        return "null";
    Port.erase(0, std::min(Port.find_first_not_of('0'), Port.size()));
    if (Port == (Scheme == "https" ? "443" : "80"))
        Port.clear();
    return Scheme + "://" + LowerCase(Authority) + (Port.empty() ? "" : ":") + Port;
}

inline bool
SameOrigin(const std::string &First, const std::string &Second)
{
    std::string Origin = WebOrigin(First);

    return Origin != "null" && Origin == WebOrigin(Second);
}

inline std::string
TrimHeader(const std::string &Text)
{
    size_t First = Text.find_first_not_of(" \t"), Last = Text.find_last_not_of(" \t");

    return First == std::string::npos ? std::string() : Text.substr(First, Last - First + 1);
}

inline bool
IsHeaderName(const std::string &Name)
{
    return !Name.empty() && IsPlain(Name, "!#$%&'*+-.^_`|~");
}

inline HeaderList
SplitHeaders(const std::string &Text)
{
    HeaderList Result;

    for (size_t Start = 0; Start < Text.size();)
    {
        size_t End = std::min(Text.find_first_of("\r\n", Start), Text.size());
        std::string Line = Text.substr(Start, End - Start);
        size_t Colon = Line.find(':');

        if (Colon != std::string::npos && IsHeaderName(Line.substr(0, Colon)))
            Result.emplace_back(Line.substr(0, Colon), TrimHeader(Line.substr(Colon + 1)));
        Start = End + 1;
    }
    return Result;
}

inline std::string
JoinHeaders(const HeaderList &Headers)
{
    std::string Result;

    for (const auto &Header : Headers)
        Result += Header.first + ": " + Header.second + "\r\n";
    return Result;
}

/* All values of a header with ", " between them; false when it is missing */
inline bool
FindHeader(const HeaderList &Headers, const char *Name, std::string &Value)
{
    bool Found = false;

    Value.clear();
    for (const auto &Header : Headers)
    {
        if (LowerCase(Header.first) != Name)
            continue;
        Value += (Found ? ", " : "") + Header.second;
        Found = true;
    }
    return Found;
}

inline std::set<std::string>
HeaderWords(const HeaderList &Headers, const char *Name, bool Lower)
{
    std::set<std::string> Words;
    std::string Value;

    FindHeader(Headers, Name, Value);
    for (size_t Start = 0; Start <= Value.size();)
    {
        size_t End = std::min(Value.find(',', Start), Value.size());
        std::string Word = TrimHeader(Value.substr(Start, End - Start));

        if (!Word.empty())
            Words.insert(Lower ? LowerCase(Word) : Word);
        Start = End + 1;
    }
    return Words;
}

inline bool
IsOneOf(const std::string &Text, std::initializer_list<const char *> Names)
{
    return std::any_of(Names.begin(), Names.end(), [&Text](const char *Name) { return Text == Name; });
}

/* Headers that only the browser itself may send */
inline bool
IsBrowserHeader(const std::string &Name)
{
    std::string Lower = LowerCase(Name);

    return Lower.compare(0, 4, "sec-") == 0 || Lower.compare(0, 6, "proxy-") == 0 ||
           IsOneOf(Lower, { "accept-charset", "accept-encoding", "access-control-request-headers", "access-control-request-method",
                            "access-control-request-private-network", "connection", "content-length", "cookie", "cookie2", "date", "dnt",
                            "expect", "host", "keep-alive", "origin", "referer", "set-cookie", "te", "trailer", "transfer-encoding",
                            "upgrade", "via" });
}

/* Headers a page may send to another site without asking that site first */
inline bool
IsSimpleHeader(const std::string &Name, const std::string &Value)
{
    std::string Lower = LowerCase(Name);

    if (Value.size() > 128)
        return false;
    if (Lower == "accept-language" || Lower == "content-language")
        return IsPlain(Value, " *,-.;=");
    if (Lower != "accept" && Lower != "content-type")
        return false;
    if (std::any_of(Value.begin(), Value.end(), [](unsigned char Letter) {
            return (Letter < ' ' && Letter != '\t') || Letter == 0x7F || strchr("\"():<>?@[\\]{}", Letter);
        }))
        return false;
    return Lower == "accept" || IsOneOf(LowerCase(TrimHeader(Value.substr(0, Value.find(';')))),
                                        { "application/x-www-form-urlencoded", "multipart/form-data", "text/plain" });
}

enum class RequestMode
{
    SameOrigin,
    NoCors,
    Cors,
};

enum class RequestCookies
{
    Omit,
    SameOrigin,
    Include,
};

struct PageRequest
{
    std::string Page;
    std::string Method;
    std::string Url;
    std::string Headers;
    std::string Body;
    bool HasBody = false;
    RequestMode Mode = RequestMode::Cors;
    RequestCookies Cookies = RequestCookies::SameOrigin;
};

/* One request on the network; the sender does not follow a redirect */
struct NetworkRequest
{
    std::string Method;
    std::string Url;
    std::string Headers;
    std::string Body;
    bool HasBody = false;
    bool Cookies = false;
};

struct PageAnswer
{
    unsigned Status = 0;
    std::string Headers;
    std::string Url;
    const char *Type = "basic";
    bool Redirected = false;
};

/* Headers is set in the first call and null in the later ones; false ends the request */
typedef std::function<bool(unsigned Status, const char *Headers, const char *Data, size_t Length)> NetworkReceiver;
/* True for a complete answer */
typedef std::function<bool(const NetworkRequest &Request, const NetworkReceiver &Receive)> NetworkSender;

class PageRequestRunner
{
public:
    static constexpr int RedirectLimit = 20;

    NetworkSender Send;
    std::function<std::string(const std::string &Reference, const std::string &Base)> Resolve;
    std::function<bool(const PageAnswer &Answer)> Head;
    std::function<bool(const char *Data, size_t Length)> Data;
    /* Why the request was refused, empty for a failure of the network */
    std::string Refused;

    /* True for a complete answer */
    bool Run(const PageRequest &Request)
    {
        NetworkRequest Next;
        const std::string Page = WebOrigin(Request.Page);
        HeaderList Headers;
        bool Redirected = false;

        m_Origin = Page;
        m_Cors = false;
        Next.Method = Request.Method;
        Next.Url = Request.Url;
        Next.Body = Request.Body;
        Next.HasBody = Request.HasBody;
        if (!IsHeaderName(Next.Method) || IsOneOf(UpperCase(Next.Method), { "CONNECT", "TRACE", "TRACK" }))
            return Refuse("the method is not allowed");
        for (const auto &Header : SplitHeaders(Request.Headers))
        {
            if (!IsBrowserHeader(Header.first) && (Request.Mode != RequestMode::NoCors || IsSimpleHeader(Header.first, Header.second)))
                Headers.push_back(Header);
        }
        for (int Count = 0; Count <= RedirectLimit; Count++)
        {
            const std::string Site = WebOrigin(Next.Url);
            bool Other = Page == "null" || Site != Page, Opaque = false;

            if (Site == "null")
                return Refuse("the address is not one of a web site");
            if (Other && Request.Mode == RequestMode::SameOrigin)
                return Refuse("the page allows only its own site");
            if (Other && Request.Mode == RequestMode::NoCors)
            {
                if (!IsOneOf(Next.Method, { "GET", "HEAD", "POST" }))
                    return Refuse("the method is not allowed without CORS");
                Opaque = true;
            }
            /* An answer that came from another site on the way stays one of another site */
            m_Cors = m_Cors || (Other && Request.Mode == RequestMode::Cors);
            m_Include = Request.Cookies == RequestCookies::Include;
            Next.Cookies = m_Include || (Request.Cookies == RequestCookies::SameOrigin && !m_Cors && !Other);
            if (m_Cors && !Ask(Next, Headers))
                return false;

            HeaderList Sent = Headers;
            if (m_Cors || !IsOneOf(Next.Method, { "GET", "HEAD" }))
                Sent.emplace_back("Origin", m_Origin);
            Next.Headers = JoinHeaders(Sent);

            std::string Location;
            unsigned Status = 0;
            bool Moved = false, Blocked = false;
            bool Done = Send(Next, [&](unsigned Code, const char *Text, const char *Bytes, size_t Length) {
                if (!Text)
                    return Opaque || Data(Bytes, Length);
                HeaderList Received = SplitHeaders(Text);
                Status = Code;
                if (m_Cors && !Allowed(Received))
                {
                    Blocked = true;
                    return false;
                }
                if (IsRedirect(Code) && FindHeader(Received, "location", Location))
                {
                    Moved = true;
                    return false;
                }
                return Head(Answer(Code, Text, Received, Next.Url, Redirected, Opaque));
            });
            if (Blocked)
                return false;
            if (!Moved)
                return Done;

            std::string Target = Resolve(Location, Next.Url);
            if (WebOrigin(Target) == "null")
                return Refuse("it was redirected to an address that is not one of a web site");
            if (m_Cors && Target.substr(0, Target.find_first_of("/?#", Target.find("://") + 3)).find('@') != std::string::npos)
                return Refuse("it was redirected to an address with a user name or password");
            if (WebOrigin(Target) != Site)
            {
                if (Site != Page)
                    m_Origin = "null";
                Remove(Headers, { "authorization" });
            }
            if ((Status <= 302 && Next.Method == "POST") || (Status == 303 && !IsOneOf(Next.Method, { "GET", "HEAD" })))
            {
                Next.Method = "GET";
                Next.Body.clear();
                Next.HasBody = false;
                Remove(Headers, { "content-encoding", "content-language", "content-location", "content-type" });
            }
            size_t Part = Next.Url.find('#');
            if (Target.find('#') == std::string::npos && Part != std::string::npos)
                Target += Next.Url.substr(Part);
            Next.Url = Target;
            Redirected = true;
        }
        return Refuse("it was redirected too often");
    }

private:
    std::string m_Origin;
    bool m_Cors = false;
    bool m_Include = false;

    static std::string UpperCase(std::string Text)
    {
        for (char &Letter : Text)
        {
            if (Letter >= 'a' && Letter <= 'z')
                Letter -= 'a' - 'A';
        }
        return Text;
    }

    static bool IsRedirect(unsigned Status)
    {
        return Status == 301 || Status == 302 || Status == 303 || Status == 307 || Status == 308;
    }

    static void Remove(HeaderList &Headers, std::initializer_list<const char *> Names)
    {
        Headers.erase(std::remove_if(Headers.begin(), Headers.end(),
                                     [&Names](const auto &Header) { return IsOneOf(LowerCase(Header.first), Names); }),
                      Headers.end());
    }

    bool Refuse(const std::string &Why)
    {
        Refused = Why;
        return false;
    }

    /* The other site names the origins that may read its answers */
    bool Allowed(const HeaderList &Headers)
    {
        std::string Value;

        if (!FindHeader(Headers, "access-control-allow-origin", Value))
            return Refuse("the site does not allow it with Access-Control-Allow-Origin");
        if (Value == "*" && !m_Include)
            return true;
        if (Value != m_Origin)
            return Refuse("the site allows it only for " + Value);
        if (m_Include && (!FindHeader(Headers, "access-control-allow-credentials", Value) || Value != "true"))
            return Refuse("the site does not allow it with cookies");
        return true;
    }

    /* Asks the other site before it gets a request that a form could not send */
    /* FIXME: the answer is not kept for the time in Access-Control-Max-Age, so every such request asks again */
    bool Ask(const NetworkRequest &Request, const HeaderList &Headers)
    {
        std::set<std::string> Names;
        std::string List;
        bool Simple = IsOneOf(Request.Method, { "GET", "HEAD", "POST" }), Passed = false;

        for (const auto &Header : Headers)
        {
            if (!IsSimpleHeader(Header.first, Header.second))
                Names.insert(LowerCase(Header.first));
        }
        if (Simple && Names.empty())
            return true;
        for (const std::string &Name : Names)
            List += (List.empty() ? "" : ",") + Name;

        NetworkRequest Question;
        Question.Method = "OPTIONS";
        Question.Url = Request.Url;
        Question.Headers = "Accept: */*\r\nAccess-Control-Request-Method: " + Request.Method + "\r\n" +
                           (List.empty() ? "" : "Access-Control-Request-Headers: " + List + "\r\n") + "Origin: " + m_Origin + "\r\n";
        Send(Question, [&](unsigned Status, const char *Text, const char *, size_t) {
            if (!Text)
                return false;
            HeaderList Received = SplitHeaders(Text);
            std::set<std::string> Methods = HeaderWords(Received, "access-control-allow-methods", false);
            std::set<std::string> Allowances = HeaderWords(Received, "access-control-allow-headers", true);
            bool AnyMethod = !m_Include && Methods.count("*"), AnyHeader = !m_Include && Allowances.count("*");

            if (!Allowed(Received))
                return false;
            if (Status < 200 || Status > 299)
                return Refuse("the site answered the question for it with status " + std::to_string(Status));
            if (!Simple && !AnyMethod && !Methods.count(Request.Method))
                return Refuse("the site does not allow the method " + Request.Method);
            for (const std::string &Name : Names)
            {
                if (!Allowances.count(Name) && (!AnyHeader || Name == "authorization"))
                    return Refuse("the site does not allow the header " + Name);
            }
            Passed = true;
            return false;
        });
        return Passed;
    }

    PageAnswer Answer(unsigned Status, const std::string &Text, const HeaderList &Received, const std::string &Url, bool Redirected,
                      bool Opaque)
    {
        PageAnswer Result;
        std::set<std::string> Shown = HeaderWords(Received, "access-control-expose-headers", true);
        bool All = !m_Cors || (!m_Include && Shown.count("*"));

        if (Opaque)
        {
            Result.Type = "opaque";
            return Result;
        }
        Result.Status = Status;
        Result.Url = Url.substr(0, Url.find('#'));
        Result.Type = m_Cors ? "cors" : "basic";
        Result.Redirected = Redirected;
        if (Text.compare(0, 5, "HTTP/") == 0)
            Result.Headers = Text.substr(0, Text.find_first_of("\r\n")) + "\r\n";
        for (const auto &Header : Received)
        {
            std::string Name = LowerCase(Header.first);

            if (IsOneOf(Name, { "set-cookie", "set-cookie2" }))
                continue;
            if (All || Shown.count(Name) || IsOneOf(Name, { "cache-control", "content-language", "content-length", "content-type",
                                                            "expires", "last-modified", "pragma" }))
                Result.Headers += Header.first + ": " + Header.second + "\r\n";
        }
        return Result;
    }
};

}
