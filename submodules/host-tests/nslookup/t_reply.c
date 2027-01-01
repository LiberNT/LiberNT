/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     nslookup: replies are parsed within the packet and the output buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <sys/mman.h>
#include <sys/wait.h>
#include <hostcrt.h>

#define main nslookup_main
#include "base/applications/network/nslookup/nslookup.c"
#include "base/applications/network/nslookup/utility.c"
#undef main
#include <hostkernel32.h>

int dup(int);
int dup2(int, int);
pid_t fork(void);
unsigned int alarm(unsigned int);
void _exit(int) __attribute__((noreturn));

#define CHECK(condition) do { results->checks++; if (!(condition)) { results->failures++; \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static struct { int checks, failures; } *results;

typedef struct
{
    UCHAR data[600];
    int length;
} REPLY;

static REPLY replies[4];
static int reply_count, reply_next;
static UCHAR query[600];
static int query_length;
static char output[0x20000];

int WSAAPI WSAStartup(WORD version, LPWSADATA data) { return 0; }
int WSAAPI WSACleanup(void) { return 0; }
int WSAAPI WSAGetLastError(void) { return WSAETIMEDOUT; }
SOCKET WSAAPI socket(int family, int type, int protocol) { return 3; }
int WSAAPI closesocket(SOCKET s) { return 0; }
int WSAAPI bind(SOCKET s, const struct sockaddr *address, int length) { return 0; }
int WSAAPI setsockopt(SOCKET s, int level, int option, const char *value, int length) { return 0; }

int WSAAPI
sendto(SOCKET s, const char *data, int length, int flags, const struct sockaddr *to, int to_length)
{
    memcpy(query, data, length);
    query_length = length;
    return length;
}

int WSAAPI
recvfrom(SOCKET s, char *data, int length, int flags, struct sockaddr *from, int *from_length)
{
    REPLY *reply;

    if (reply_next == reply_count) return SOCKET_ERROR;
    reply = &replies[reply_next++];
    if (length > reply->length) length = reply->length;
    memcpy(data, reply->data, length);
    if (length >= 2) memcpy(data, query, 2);
    return length;
}

ULONG WINAPI
GetAdaptersAddresses(ULONG family, ULONG flags, PVOID reserved, PIP_ADAPTER_ADDRESSES list, PULONG size)
{
    return ERROR_NOT_SUPPORTED;
}

DWORD WINAPI
GetNetworkParams(PFIXED_INFO info, PULONG length)
{
    if (!info)
    {
        *length = sizeof(*info);
        return ERROR_BUFFER_OVERFLOW;
    }
    memset(info, 0, sizeof(*info));
    strcpy(info->DnsServerList.IpAddress.String, "127.0.0.1");
    return NO_ERROR;
}

static void put(REPLY *r, const void *data, int length)
{
    memcpy(&r->data[r->length], data, length);
    r->length += length;
}

static void put16(REPLY *r, int value)
{
    UCHAR bytes[2] = { value >> 8, value };
    put(r, bytes, 2);
}

static void put_name(REPLY *r, const char *name)
{
    while (*name)
    {
        UCHAR length = strcspn(name, ".");
        put(r, &length, 1);
        put(r, name, length);
        name += length;
        if (*name) name++;
    }
    put(r, "", 1);
}

static REPLY *begin(int rcode, int answers, int authority, int additional, const char *question, int type)
{
    REPLY *r = &replies[reply_count++];

    put16(r, 0);
    put16(r, 0x8180 | rcode);
    put16(r, 1);
    put16(r, answers);
    put16(r, authority);
    put16(r, additional);
    put_name(r, question);
    put16(r, type);
    put16(r, 1);
    return r;
}

static void put_record(REPLY *r, int type, int length)
{
    put16(r, 0xc00c);
    put16(r, type);
    put16(r, 1);
    put16(r, 0);
    put16(r, 300);
    put16(r, length);
}

static void add_server(void)
{
    REPLY *r = begin(0, 1, 0, 0, "1.0.0.127.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, 13);
    put_name(r, "dns.example");
}

static void add_pointer(void)
{
    REPLY *r = begin(0, 1, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, 14);
    put_name(r, "host.example");
}

static int run(const char *a, const char *b, const char *c)
{
    char *arguments[] = { "nslookup", (char *)a, (char *)b, (char *)c, NULL };
    int count = 1, saved, result;
    size_t length;
    FILE *file = tmpfile();

    while (count < 4 && arguments[count]) count++;
    fflush(stdout);
    saved = dup(1);
    dup2(fileno(file), 1);
    result = nslookup_main(count, arguments);
    fflush(stdout);
    dup2(saved, 1);
    rewind(file);
    length = fread(output, 1, sizeof(output) - 1, file);
    output[length] = 0;
    fclose(file);
    return result;
}

static int printed(const char *text)
{
    return strstr(output, text) != NULL;
}

static void valid_pointer(void)
{
    add_server();
    add_pointer();
    run("-type=PTR", "1.2.3.4", "127.0.0.1");
    CHECK(printed("Server:  dns.example\n"));
    CHECK(printed("Address:  127.0.0.1\n"));
    CHECK(printed("4.3.2.1.in-addr.arpa     name = host.example\n"));
}

static void valid_reverse(void)
{
    add_server();
    add_pointer();
    run("1.2.3.4", "127.0.0.1", NULL);
    CHECK(printed("Name:    host.example\n"));
    CHECK(printed("Address:  1.2.3.4\n"));
}

static void valid_server_name(void)
{
    REPLY *r = begin(0, 1, 0, 0, "dns.example", TYPE_A);

    put_record(r, TYPE_A, 4);
    put(r, "\x7f\0\0\x01", 4);
    add_pointer();
    run("1.2.3.4", "dns.example", NULL);
    CHECK(printed("Server:  dns.example\nAddress:  127.0.0.1\n"));
    CHECK(printed("Name:    host.example\n"));
}

static void valid_debug(void)
{
    REPLY *r;

    add_server();
    r = begin(0, 2, 2, 1, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, 14);
    put_name(r, "host.example");
    put_record(r, TYPE_A, 4);
    put(r, "\x0a\0\0\x07", 4);
    put_record(r, TYPE_NS, 12);
    put_name(r, "ns.example");
    put_record(r, TYPE_SOA, 12 + 14 + 20);
    put_name(r, "ns.example");
    put_name(r, "mail.example");
    r->length += 20;
    put_record(r, TYPE_A, 4);
    put(r, "\x0a\0\0\x08", 4);
    run("-debug", "1.2.3.4", "127.0.0.1");
    CHECK(printed("        name = host.example\n"));
    CHECK(printed("        internet address = 10.0.0.7\n"));
    CHECK(printed("        nameserver = ns.example\n"));
    CHECK(printed("        primary name server = ns.example\n"));
    CHECK(printed("        responsible mail addr = mail.example\n"));
    CHECK(printed("        internet address = 10.0.0.8\n"));
    CHECK(printed("        ttl = 300 ()\n"));
}

static void no_server_name(void)
{
    begin(RCODE_NXDOMAIN, 0, 0, 0, "1.0.0.127.in-addr.arpa", TYPE_PTR);
    add_pointer();
    run("1.2.3.4", "127.0.0.1", NULL);
    CHECK(printed("Server:  UnKnown\nAddress:  127.0.0.1\n"));
    CHECK(printed("Name:    host.example\n"));
}

static void no_answer(void)
{
    add_server();
    begin(0, 0, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    run("1.2.3.4", "127.0.0.1", NULL);
    CHECK(printed("Name:    \nAddress:  1.2.3.4\n"));
}

static void put_long_labels(REPLY *r, int labels, int size)
{
    UCHAR length = size;
    char text[200];

    memset(text, 'A', sizeof(text));
    while (labels--)
    {
        put(r, &length, 1);
        put(r, text, size);
    }
    put(r, "", 1);
}

static void long_labels_server(void)
{
    REPLY *r = begin(0, 1, 0, 0, "1.0.0.127.in-addr.arpa", TYPE_PTR);

    put_record(r, TYPE_PTR, 256);
    put_long_labels(r, 2, 191);
    add_pointer();
    run("1.2.3.4", "127.0.0.1", NULL);
    CHECK(printed("Address:  127.0.0.1\n"));
    CHECK(!printed("AAAAAAAA"));
}

static void long_labels(const char *option)
{
    REPLY *r;

    add_server();
    r = begin(0, 1, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, 256);
    put_long_labels(r, 2, 191);
    run(option, "1.2.3.4", "127.0.0.1");
    CHECK(printed("Server:  dns.example\n"));
    CHECK(!printed("AAAAAAAA"));
}

static void long_labels_lookup(void) { long_labels("-type=PTR"); }
static void long_labels_debug(void) { long_labels("-debug"); }

static void longest_name(void)
{
    REPLY *r;

    add_server();
    r = begin(0, 1, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, 3 * 64 + 62 + 1);
    put_long_labels(r, 3, 63);
    r->length--;
    put_long_labels(r, 1, 61);
    run("1.2.3.4", "127.0.0.1", NULL);
    CHECK(strstr(output, "Name:    A") && strcspn(strstr(output, "Name:    A"), "\n") == 9 + 253);
}

static void loops(const char *option, const UCHAR *data, int length)
{
    REPLY *r;

    add_server();
    r = begin(0, 1, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, length);
    CHECK(r->length == 50);
    put(r, data, length);
    run(option, "1.2.3.4", "127.0.0.1");
    CHECK(printed("Server:  dns.example\n"));
}

static const UCHAR self[] = { 0xc0, 50 };
static const UCHAR growing[] = { 4, 'l', 'o', 'o', 'p', 0xc0, 50 };
static const UCHAR outside[] = { 0xff, 0xff };

static void pointer_to_itself(void) { loops("-type=PTR", self, sizeof(self)); }
static void pointer_loop(void) { loops("-type=PTR", growing, sizeof(growing)); }
static void pointer_loop_debug(void) { loops("-debug", growing, sizeof(growing)); }
static void pointer_outside(void) { loops("-type=PTR", outside, sizeof(outside)); }

static void long_server_name(void)
{
    char name[101];
    REPLY *r;

    memset(name, 'n', 100);
    name[100] = 0;
    name[50] = '.';
    r = begin(0, 1, 0, 0, name, TYPE_A);
    put_record(r, TYPE_A, 4);
    put(r, "\x7f\0\0\x01", 4);
    add_pointer();
    run("1.2.3.4", name, NULL);
    CHECK(printed("\nAddress:  127.0.0.1\n"));
    CHECK(printed("Name:    host.example\n"));
}

static void questions_past_end(void)
{
    REPLY *r;

    add_server();
    r = begin(0, 1, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    r->data[4] = r->data[5] = 0xff;
    r->data[6] = r->data[7] = 0xff;
    run("-debug", "1.2.3.4", "127.0.0.1");
    CHECK(printed("Server:  dns.example\n"));
}

static void full_packet(void)
{
    REPLY *r;

    add_server();
    r = begin(0, 1, 0, 0, "4.3.2.1.in-addr.arpa", TYPE_PTR);
    put_record(r, TYPE_PTR, 0xffff);
    while (r->length < 512) put(r, "\x3f", 1);
    run("-debug", "1.2.3.4", "127.0.0.1");
    CHECK(printed("Server:  dns.example\n"));
    CHECK(!printed("????"));
}

static void cut_short(void)
{
    REPLY whole;
    int length;

    add_server();
    add_pointer();
    whole = replies[1];
    for (length = 0; length < whole.length; length++)
    {
        reply_next = 0;
        replies[1] = whole;
        memset(&replies[1].data[length], 0x3f, sizeof(whole.data) - length);
        replies[1].length = length;
        run("-debug", "1.2.3.4", "127.0.0.1");
        CHECK(printed("Server:  dns.example\n"));
        CHECK(!printed("Name:    host"));
    }
}

static void run_case(const char *name, void (*test)(void))
{
    int status, before = results->failures;
    pid_t child;

    fflush(NULL);
    child = fork();
    if (child < 0) abort();
    if (!child)
    {
        alarm(10);
        test();
        fflush(NULL);
        _exit(0);
    }
    if (waitpid(child, &status, 0) != child) abort();
    results->checks++;
    if (!WIFEXITED(status) || WEXITSTATUS(status))
    {
        results->failures++;
        printf("%s: ended abnormally, status 0x%x\n", name, status);
    }
    printf("%s: %s\n", name, results->failures == before ? "ok" : "FAILED");
}

int main(void)
{
    results = mmap(NULL, sizeof(*results), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (results == MAP_FAILED) return 2;
    run_case("PTR lookup", valid_pointer);
    run_case("reverse lookup", valid_reverse);
    run_case("server given by name", valid_server_name);
    run_case("debug output", valid_debug);
    run_case("server without a name", no_server_name);
    run_case("reply without an answer", no_answer);
    run_case("long labels in the server name", long_labels_server);
    run_case("long labels in a PTR lookup", long_labels_lookup);
    run_case("long labels in debug output", long_labels_debug);
    run_case("longest name", longest_name);
    run_case("pointer to itself", pointer_to_itself);
    run_case("pointer loop", pointer_loop);
    run_case("pointer loop in debug output", pointer_loop_debug);
    run_case("pointer outside the reply", pointer_outside);
    run_case("server name of 100 characters", long_server_name);
    run_case("counts larger than the reply", questions_past_end);
    run_case("record larger than the reply", full_packet);
    run_case("reply cut short", cut_short);
    printf("nslookup.reply: %d checks, %d failures\n", results->checks, results->failures);
    return results->failures != 0;
}
