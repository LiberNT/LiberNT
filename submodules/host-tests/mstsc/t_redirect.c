/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remote Desktop client: names and blobs of a server redirection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "session.h"

static const char name[] = "a-terminal-server-with-a-long-name.of-a-department.of-a-company.of-a-country.example.com."
                           "and-more-labels.and-more-labels";

static void put_redirect(unsigned int flags)
{
    begin_pdu(RDP_PDU_REDIRECT);
    put16(0);
    put32(flags);
}

static void send_full(const char *address, const char *user, unsigned int blob)
{
    put_redirect(LB_TARGET_NET_ADDRESS | LB_LOAD_BALANCE_INFO | LB_USERNAME | LB_DOMAIN | LB_PASSWORD | LB_TARGET_FQDN);
    put_name(address);
    put32(5);
    put_fill(blob, 5);
    put_name(user);
    put_name("domain");
    put32(7);
    put_fill(blob + 1, 7);
    put_name(name);
    end_pdu();
}

static void full(void)
{
    static const uint8 info[5] = { 9, 9, 9, 9, 9 }, cookie[7] = { 10, 10, 10, 10, 10, 10, 10 };

    start_session(64, 48, 32);
    send_full("192.0.2.1", "first", 3);
    send_full("192.0.2.200", "second", 9);
    run_session();
    CHECK(session_windows == 1);
    CHECK(!session_unread && !session_ended);
    CHECK(g_redirect_server && !strcmp(g_redirect_server, name));
    CHECK(g_redirect_username && !strcmp(g_redirect_username, "second"));
    CHECK(g_redirect_domain && !strcmp(g_redirect_domain, "domain"));
    CHECK(g_redirect_lb_info_len == 5 && g_redirect_lb_info && !memcmp(g_redirect_lb_info, info, 5));
    CHECK(g_redirect_cookie_len == 7 && g_redirect_cookie && !memcmp(g_redirect_cookie, cookie, 7));
    CHECK(g_redirect);
}

static void information_only(void)
{
    start_session(64, 48, 32);
    put_redirect(LB_USERNAME | LB_NOREDIRECT);
    put_name("user");
    end_pdu();
    run_session();
    CHECK(!session_ended);
    CHECK(!g_redirect);
    CHECK(g_redirect_username && !strcmp(g_redirect_username, "user"));
}

static void empty_name(void)
{
    start_session(64, 48, 32);
    put_redirect(LB_USERNAME);
    put32(0);
    end_pdu();
    run_session();
    CHECK(!session_ended);
    CHECK(g_redirect_username && !g_redirect_username[0]);
}

static void length_past_end(unsigned int flags, unsigned int length)
{
    start_session(64, 48, 32);
    put_redirect(flags);
    put32(length);
    put_fill(0x41, 6);
    end_pdu();
    run_session();
    CHECK(session_windows == 1);
    CHECK(session_ended);
    CHECK(!g_redirect);
}

static void address_past_end(void) { length_past_end(LB_TARGET_NET_ADDRESS, 1000); }
static void address_negative(void) { length_past_end(LB_TARGET_NET_ADDRESS, 0xfffffff0); }
static void user_past_end(void) { length_past_end(LB_USERNAME, 8); }
static void domain_past_end(void) { length_past_end(LB_DOMAIN, 0x80000000); }
static void name_past_end(void) { length_past_end(LB_TARGET_FQDN, 0x7fffffff); }
static void info_past_end(void) { length_past_end(LB_LOAD_BALANCE_INFO, 0xffffffff); }
static void cookie_past_end(void) { length_past_end(LB_PASSWORD, 7); }

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    run_case("two complete redirections", full);
    run_case("information only", information_only);
    run_case("empty name", empty_name);
    run_case("address past the end", address_past_end);
    run_case("negative address length", address_negative);
    run_case("user name past the end", user_past_end);
    run_case("domain past the end", domain_past_end);
    run_case("host name past the end", name_past_end);
    run_case("balancing information past the end", info_past_end);
    run_case("password past the end", cookie_past_end);
    return finish("mstsc.redirect");
}
