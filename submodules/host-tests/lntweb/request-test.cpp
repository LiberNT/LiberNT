/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Web view host test of the requests of page scripts, with the rules of the WHATWG Fetch standard
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "pagerequest.h"

#include <cstdio>
#include <map>

using namespace lntweb;

static int Failures;

struct Reply
{
    unsigned Status;
    const char *Headers;
};

struct Case
{
    const char *Name;
    PageRequest Request;
    std::map<std::string, Reply> Site;
    const char *Sent;
    const char *Received;
};

static const char Page[] = "https://a.test/dir/page";

static PageRequest
Ask(const char *Method, const char *Url, const char *Headers = "", RequestMode Mode = RequestMode::Cors,
    RequestCookies Cookies = RequestCookies::SameOrigin, const char *Body = nullptr)
{
    PageRequest Request;

    Request.Page = Page;
    Request.Method = Method;
    Request.Url = Url;
    Request.Headers = Headers;
    Request.Mode = Mode;
    Request.Cookies = Cookies;
    Request.HasBody = Body != nullptr;
    Request.Body = Body ? Body : "";
    return Request;
}

static std::string
OneLine(std::string Text)
{
    for (size_t At; (At = Text.find("\r\n")) != std::string::npos;)
        Text.replace(At, 2, "|");
    return Text;
}

static void
Check(const Case &Test)
{
    std::string Sent, Received;
    PageRequestRunner Runner;

    Runner.Resolve = [](const std::string &Reference, const std::string &Base) {
        std::string Address = WebAddress(Reference, Base);
        return Address.empty() ? Reference : Address;
    };
    Runner.Send = [&](const NetworkRequest &Request, const NetworkReceiver &Receive) {
        auto Found = Test.Site.find(Request.Method + " " + Request.Url);

        Sent += Request.Method + " " + Request.Url + (Request.Cookies ? " cookies" : "") + " [" + OneLine(Request.Headers) + "]" +
                (Request.HasBody ? Request.Body : "") + ";";
        if (Found == Test.Site.end())
            return false;
        return Receive(Found->second.Status, Found->second.Headers, nullptr, 0) && Receive(Found->second.Status, nullptr, "text", 4);
    };
    Runner.Head = [&](const PageAnswer &Answer) {
        Received += std::string(Answer.Type) + " " + std::to_string(Answer.Status) + " " + Answer.Url + (Answer.Redirected ? " moved" : "") +
                    " [" + OneLine(Answer.Headers) + "]";
        return true;
    };
    Runner.Data = [&](const char *Data, size_t Length) {
        Received.append(Data, Length);
        return true;
    };
    bool Done = Runner.Run(Test.Request);
    if (!Done)
        Received += Runner.Refused.empty() ? "failed" : "refused";
    if (Sent != Test.Sent || Received != Test.Received)
    {
        printf("%s\n  sent     %s\n  expected %s\n  received %s\n  expected %s\n  %s\n", Test.Name, Sent.c_str(), Test.Sent, Received.c_str(),
               Test.Received, Runner.Refused.c_str());
        Failures++;
    }
}

static void
TestOrigins()
{
    static const struct { const char *Address, *Origin; } Cases[] =
    {
        { "https://a.test/x?y#z", "https://a.test" },
        { "HTTPS://A.Test:443", "https://a.test" },
        { "http://a.test:0080/", "http://a.test" },
        { "https://a.test:80/", "https://a.test:80" },
        { "http://a.test?b.test", "http://a.test" },
        { "http://user:word@a.test:81/@b.test", "http://a.test:81" },
        { "http://[::1]:80/", "http://[::1]" },
        { "http://[::1]:8080/", "http://[::1]:8080" },
        { "http://a.test@b.test@c.test/", "null" },
        { "http://a.test\\@b.test/", "null" },
        { "http://a.test\t/", "null" },
        { "http:///a.test", "null" },
        { "http:a.test", "null" },
        { "file:///C:/a.htm", "null" },
        { "about:blank", "null" },
        { "", "null" },
    };

    for (const auto &Case : Cases)
    {
        if (WebOrigin(Case.Address) != Case.Origin)
        {
            printf("the origin of %s is %s\n", Case.Address, WebOrigin(Case.Address).c_str());
            Failures++;
        }
    }
    if (SameOrigin("file:///C:/a.htm", "file:///C:/a.htm") || !SameOrigin("http://a.test", "http://a.test:80/b"))
    {
        printf("the origins are compared wrong\n");
        Failures++;
    }
}

static void
TestRequests()
{
    const Case Cases[] =
    {
        { "own site", Ask("GET", "https://a.test/x#part", "X-Own: 1\r\n"),
          { { "GET https://a.test/x#part", { 200, "HTTP/1.1 200 OK\r\nX-Any: 1\r\nSet-Cookie: s=1; HttpOnly\r\nset-cookie2: t\r\n\r\n" } } },
          "GET https://a.test/x#part cookies [X-Own: 1|];", "basic 200 https://a.test/x [HTTP/1.1 200 OK|X-Any: 1|]text" },
        { "headers of the browser", Ask("GET", "https://a.test/x", "Cookie: a\r\nHOST: b\r\nOrigin: c\r\nReferer: d\r\nSec-Fetch: e\r\n"
                                        "Proxy-X: f\r\nX-A: 1\r\nCookie : g\r\nnonsense\r\n"),
          { { "GET https://a.test/x", { 200, "HTTP/1.1 200 OK\r\n" } } },
          "GET https://a.test/x cookies [X-A: 1|];", "basic 200 https://a.test/x [HTTP/1.1 200 OK|]text" },
        { "a change on the own site", Ask("DELETE", "https://a.test/x"),
          { { "DELETE https://a.test/x", { 200, "" } } },
          "DELETE https://a.test/x cookies [Origin: https://a.test|];", "basic 200 https://a.test/x []text" },
        { "no cookies", Ask("GET", "https://a.test/x", "", RequestMode::Cors, RequestCookies::Omit),
          { { "GET https://a.test/x", { 200, "" } } },
          "GET https://a.test/x [];", "basic 200 https://a.test/x []text" },

        { "a site that says nothing", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 200, "HTTP/1.1 200 OK\r\n" } } },
          "GET https://b.test/x [Origin: https://a.test|];", "refused" },
        { "another port", Ask("GET", "https://a.test:444/x"),
          { { "GET https://a.test:444/x", { 200, "" } } },
          "GET https://a.test:444/x [Origin: https://a.test|];", "refused" },
        { "another scheme", Ask("GET", "http://a.test/x"),
          { { "GET http://a.test/x", { 200, "" } } },
          "GET http://a.test/x [Origin: https://a.test|];", "refused" },
        { "a site that allows all", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: *\r\nX-A: 1\r\nX-B: 2\r\nContent-Type: a/b\r\nSet-Cookie: c\r\n"
                                             "Access-Control-Expose-Headers: x-b, set-cookie\r\n" } } },
          "GET https://b.test/x [Origin: https://a.test|];", "cors 200 https://b.test/x [X-B: 2|Content-Type: a/b|]text" },
        { "a site that shows all headers", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: https://a.test\r\nX-A: 1\r\nAccess-Control-Expose-Headers: *\r\n" } } },
          "GET https://b.test/x [Origin: https://a.test|];",
          "cors 200 https://b.test/x [Access-Control-Allow-Origin: https://a.test|X-A: 1|Access-Control-Expose-Headers: *|]text" },
        { "a site that allows another one", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: https://c.test\r\n" } } },
          "GET https://b.test/x [Origin: https://a.test|];", "refused" },
        { "two answers about the origin", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: https://a.test\r\nAccess-Control-Allow-Origin: *\r\n" } } },
          "GET https://b.test/x [Origin: https://a.test|];", "refused" },

        { "cookies for all", Ask("GET", "https://b.test/x", "", RequestMode::Cors, RequestCookies::Include),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Credentials: true\r\n" } } },
          "GET https://b.test/x cookies [Origin: https://a.test|];", "refused" },
        { "cookies that are not allowed", Ask("GET", "https://b.test/x", "", RequestMode::Cors, RequestCookies::Include),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: https://a.test\r\n" } } },
          "GET https://b.test/x cookies [Origin: https://a.test|];", "refused" },
        { "cookies that are allowed", Ask("GET", "https://b.test/x", "", RequestMode::Cors, RequestCookies::Include),
          { { "GET https://b.test/x", { 200, "Access-Control-Allow-Origin: https://a.test\r\nAccess-Control-Allow-Credentials: true\r\n" } } },
          "GET https://b.test/x cookies [Origin: https://a.test|];", "cors 200 https://b.test/x []text" },

        { "a form", Ask("POST", "https://b.test/x", "Content-Type: text/plain;charset=UTF-8\r\n", RequestMode::Cors, RequestCookies::SameOrigin, "b"),
          { { "POST https://b.test/x", { 200, "Access-Control-Allow-Origin: *\r\n" } } },
          "POST https://b.test/x [Content-Type: text/plain;charset=UTF-8|Origin: https://a.test|]b;", "cors 200 https://b.test/x []text" },
        { "a method that is not asked for", Ask("DELETE", "https://b.test/x"),
          { { "DELETE https://b.test/x", { 200, "Access-Control-Allow-Origin: *\r\n" } },
            { "OPTIONS https://b.test/x", { 200, "Access-Control-Allow-Origin: *\r\n" } } },
          "OPTIONS https://b.test/x [Accept: */*|Access-Control-Request-Method: DELETE|Origin: https://a.test|];", "refused" },
        { "headers that are allowed", Ask("PUT", "https://b.test/x", "X-B: 1\r\nContent-Type: application/json\r\nAccept: a/b\r\n", RequestMode::Cors,
                                          RequestCookies::SameOrigin, "{}"),
          { { "PUT https://b.test/x", { 200, "Access-Control-Allow-Origin: *\r\n" } },
            { "OPTIONS https://b.test/x", { 204, "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, PUT\r\n"
                                                 "Access-Control-Allow-Headers: Content-Type,X-B\r\n" } } },
          "OPTIONS https://b.test/x [Accept: */*|Access-Control-Request-Method: PUT|Access-Control-Request-Headers: content-type,x-b|"
          "Origin: https://a.test|];PUT https://b.test/x [X-B: 1|Content-Type: application/json|Accept: a/b|Origin: https://a.test|]{};",
          "cors 200 https://b.test/x []text" },
        { "a header that is not allowed", Ask("GET", "https://b.test/x", "Authorization: a\r\n"),
          { { "OPTIONS https://b.test/x", { 204, "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Headers: *\r\n" } } },
          "OPTIONS https://b.test/x [Accept: */*|Access-Control-Request-Method: GET|Access-Control-Request-Headers: authorization|"
          "Origin: https://a.test|];", "refused" },
        { "a question with a bad status", Ask("GET", "https://b.test/x", "X-B: 1\r\n"),
          { { "OPTIONS https://b.test/x", { 404, "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Headers: *\r\n" } } },
          "OPTIONS https://b.test/x [Accept: */*|Access-Control-Request-Method: GET|Access-Control-Request-Headers: x-b|"
          "Origin: https://a.test|];", "refused" },

        { "without CORS", Ask("GET", "https://b.test/x", "X-B: 1\r\nAccept: a/b\r\n", RequestMode::NoCors),
          { { "GET https://b.test/x", { 200, "X-A: 1\r\n" } } },
          "GET https://b.test/x [Accept: a/b|];", "opaque 0  []" },
        { "a method without CORS", Ask("PUT", "https://b.test/x", "", RequestMode::NoCors), {}, "", "refused" },
        { "only the own site", Ask("GET", "https://b.test/x", "", RequestMode::SameOrigin), {}, "", "refused" },
        { "a file", Ask("GET", "file:///C:/a.txt"), {}, "", "refused" },
        { "a method for proxies", Ask("trace", "https://a.test/x"), {}, "", "refused" },

        { "moved on the own site", Ask("POST", "https://a.test/x#p", "Content-Type: a/b\r\nX-A: 1\r\n", RequestMode::Cors, RequestCookies::SameOrigin, "b"),
          { { "POST https://a.test/x#p", { 302, "Location: y\r\n" } }, { "GET https://a.test/y#p", { 200, "" } } },
          "POST https://a.test/x#p cookies [Content-Type: a/b|X-A: 1|Origin: https://a.test|]b;GET https://a.test/y#p cookies [X-A: 1|];",
          "basic 200 https://a.test/y moved []text" },
        { "moved with its body", Ask("POST", "https://a.test/x", "", RequestMode::Cors, RequestCookies::SameOrigin, "b"),
          { { "POST https://a.test/x", { 307, "Location: /y\r\n" } }, { "POST https://a.test/y", { 200, "" } } },
          "POST https://a.test/x cookies [Origin: https://a.test|]b;POST https://a.test/y cookies [Origin: https://a.test|]b;",
          "basic 200 https://a.test/y moved []text" },
        { "moved to a site that says nothing", Ask("GET", "https://a.test/x"),
          { { "GET https://a.test/x", { 302, "Location: https://b.test/y\r\n" } }, { "GET https://b.test/y", { 200, "" } } },
          "GET https://a.test/x cookies [];GET https://b.test/y [Origin: https://a.test|];", "refused" },
        { "moved back by another site", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 302, "Access-Control-Allow-Origin: *\r\nLocation: https://a.test/secret\r\n" } },
            { "GET https://a.test/secret", { 200, "" } } },
          "GET https://b.test/x [Origin: https://a.test|];GET https://a.test/secret [Origin: null|];", "refused" },
        { "moved by a site that says nothing", Ask("GET", "https://b.test/x"),
          { { "GET https://b.test/x", { 302, "Location: https://a.test/y\r\n" } }, { "GET https://a.test/y", { 200, "" } } },
          "GET https://b.test/x [Origin: https://a.test|];", "refused" },
        { "a password that is not sent on", Ask("GET", "https://a.test/x", "Authorization: a\r\n"),
          { { "GET https://a.test/x", { 302, "Location: https://b.test/y\r\n" } },
            { "GET https://b.test/y", { 200, "Access-Control-Allow-Origin: *\r\n" } } },
          "GET https://a.test/x cookies [Authorization: a|];GET https://b.test/y [Origin: https://a.test|];",
          "cors 200 https://b.test/y moved []text" },
        { "moved to a file", Ask("GET", "https://a.test/x"), { { "GET https://a.test/x", { 302, "Location: file:///C:/a.txt\r\n" } } },
          "GET https://a.test/x cookies [];", "refused" },
        { "a redirect without a target", Ask("GET", "https://a.test/x"), { { "GET https://a.test/x", { 302, "X-A: 1\r\n" } } },
          "GET https://a.test/x cookies [];", "basic 302 https://a.test/x [X-A: 1|]text" },
        { "moved without CORS", Ask("GET", "https://a.test/x", "", RequestMode::NoCors),
          { { "GET https://a.test/x", { 302, "Location: https://b.test/y\r\n" } }, { "GET https://b.test/y", { 200, "" } } },
          "GET https://a.test/x cookies [];GET https://b.test/y [];", "opaque 0  []" },
        { "a broken line", Ask("GET", "https://a.test/x"), {}, "GET https://a.test/x cookies [];", "failed" },
    };

    for (const Case &Test : Cases)
        Check(Test);

    Case Local = { "a page from a file", Ask("GET", "https://b.test/x"), { { "GET https://b.test/x", { 200, "" } } },
                   "GET https://b.test/x [Origin: null|];", "refused" };
    Local.Request.Page = "file:///C:/a.htm";
    Check(Local);

    Case Loop = { "a loop", Ask("GET", "https://a.test/x"), { { "GET https://a.test/x", { 302, "Location: /x\r\n" } } }, "", "refused" };
    std::string Sent;
    for (int Count = 0; Count <= PageRequestRunner::RedirectLimit; Count++)
        Sent += "GET https://a.test/x cookies [];";
    Loop.Sent = Sent.c_str();
    Check(Loop);
}

int
main()
{
    TestOrigins();
    TestRequests();
    printf("%d failures\n", Failures);
    return Failures != 0;
}
