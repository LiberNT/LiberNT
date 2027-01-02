/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scripted server for the Remote Desktop client protocol tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <sys/mman.h>
#include <sys/wait.h>
#include "session.h"
#include "uimain.h"
#include <hostkernel32.h>

pid_t fork(void);
unsigned int alarm(unsigned int);
void _exit(int) __attribute__((noreturn));

typedef struct _PACKET
{
    uint8 *data;
    uint32 size;
    int version;
} PACKET;

static struct { int checks, failures; } *results;

static uint8 building[0x40000];
static uint32 built, pdu_length, secondary_start;
static PACKET packets[64];
static int packet_count, packet_next;
static struct stream incoming, outgoing;

RD_BOOL session_encryption = False;
int session_result = -1;
int session_windows, session_ended, session_unread, session_cursors;
unsigned int session_painted;

uint16 g_mcs_userid;
int g_tcp_port_rdp = 3389;
extern RD_BOOL g_encryption;
extern RD_BOOL g_network_error;
extern int g_server_depth;

const char *__asan_default_options(void)
{
    return "detect_leaks=0:allocator_may_return_null=1:max_allocation_size_mb=128";
}

void check(int passed, const char *file, int line, const char *text)
{
    results->checks++;
    if (!passed)
    {
        results->failures++;
        printf("%s:%d: %s\n", file, line, text);
    }
}

void run_case(const char *name, void (*test)(void))
{
    int status, before;
    pid_t child;

    if (!results)
    {
        results = mmap(NULL, sizeof(*results), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (results == MAP_FAILED) abort();
    }
    before = results->failures;
    fflush(NULL);
    child = fork();
    if (child < 0) abort();
    if (child == 0)
    {
        alarm(20);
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

int finish(const char *name)
{
    printf("%s: %d checks, %d failures\n", name, results->checks, results->failures);
    return results->failures != 0;
}

void put8(unsigned int value)
{
    if (built >= sizeof(building)) abort();
    building[built++] = value;
}

void put16(unsigned int value)
{
    put8(value & 0xff);
    put8((value >> 8) & 0xff);
}

void put32(unsigned int value)
{
    put16(value & 0xffff);
    put16(value >> 16);
}

void put_fill(unsigned int value, unsigned int count)
{
    while (count--) put8(value);
}

void put_name(const char *text)
{
    put32(2 * (strlen(text) + 1));
    do put16(*text); while (*text++);
}

void send_packet(int version)
{
    PACKET *packet = &packets[packet_count++];

    if (packet_count > (int)ARRAYSIZE(packets)) abort();
    packet->data = malloc(built ? built : 1);
    memcpy(packet->data, building, built);
    packet->size = built;
    packet->version = version;
    built = 0;
}

void begin_pdu(unsigned int type)
{
    pdu_length = built;
    put16(0);
    put16(0x10 | type);
    put16(1002);
}

void end_pdu(void)
{
    building[pdu_length] = (built - pdu_length) & 0xff;
    building[pdu_length + 1] = (built - pdu_length) >> 8;
    send_packet(3);
}

static void begin_data(unsigned int type)
{
    begin_pdu(RDP_PDU_DATA);
    put32(1);
    put8(0);
    put8(1);
    put16(0);
    put8(type);
    put8(0);
    put16(0);
}

void begin_update(unsigned int type)
{
    begin_data(RDP_DATA_PDU_UPDATE);
    put16(type);
}

void end_update(void)
{
    end_pdu();
}

void begin_orders(unsigned int count)
{
    begin_update(RDP_UPDATE_ORDERS);
    put16(0);
    put16(count);
    put16(0);
}

void begin_secondary(unsigned int type, unsigned int flags)
{
    put8(RDP_ORDER_STANDARD | RDP_ORDER_SECONDARY);
    secondary_start = built;
    put16(0);
    put16(flags);
    put8(type);
}

void end_secondary(void)
{
    unsigned int length = built - (secondary_start + 5) - 7;

    building[secondary_start] = length & 0xff;
    building[secondary_start + 1] = (length >> 8) & 0xff;
}

static void put_clip(const CLIP *clip)
{
    if (!clip) return;
    put8(0x0f);
    put16(clip->left);
    put16(clip->top);
    put16(clip->right);
    put16(clip->bottom);
}

void put_order(unsigned int type, unsigned int present, unsigned int size, const CLIP *clip)
{
    put8(RDP_ORDER_STANDARD | RDP_ORDER_CHANGE | (clip ? RDP_ORDER_BOUNDS : 0));
    put8(type);
    while (size--)
    {
        put8(present & 0xff);
        present >>= 8;
    }
    put_clip(clip);
}

void put_rect(int x, int y, int cx, int cy, unsigned int colour, const CLIP *clip)
{
    put_order(RDP_ORDER_RECT, 0x7f, 1, clip);
    put16(x);
    put16(y);
    put16(cx);
    put16(cy);
    put8(colour);
    put8(colour >> 8);
    put8(colour >> 16);
}

void put_screenblt(int x, int y, int cx, int cy, int srcx, int srcy, const CLIP *clip)
{
    put_order(RDP_ORDER_SCREENBLT, 0x7f, 1, clip);
    put16(x);
    put16(y);
    put16(cx);
    put16(cy);
    put8(0xcc);
    put16(srcx);
    put16(srcy);
}

void put_memblt(unsigned int index, int x, int y, int cx, int cy, int srcx, int srcy, const CLIP *clip)
{
    put_order(RDP_ORDER_MEMBLT, 0x1ff, 2, clip);
    put8(0);
    put8(0);
    put16(x);
    put16(y);
    put16(cx);
    put16(cy);
    put8(0xcc);
    put16(srcx);
    put16(srcy);
    put16(index);
}

void put_cached_bitmap(unsigned int index, unsigned int width, unsigned int height, unsigned int bytes, unsigned int first)
{
    unsigned int pixel;

    begin_secondary(RDP_ORDER_RAW_BMPCACHE2, (bytes + 2) << MODE_SHIFT);
    put8(width);
    put8(height);
    put8((width * height * bytes) >> 8);
    put8(width * height * bytes);
    put8(index);
    for (pixel = 0; pixel < width * height; pixel++)
    {
        put8(first + (height - 1 - pixel / width) * width + pixel % width);
        put_fill(0, bytes - 1);
    }
    end_secondary();
}

void put_bitmap(int x, int y, unsigned int width, unsigned int height, unsigned int depth, unsigned int flags,
                unsigned int size)
{
    put16(x);
    put16(y);
    put16(x + width - 1);
    put16(y + height - 1);
    put16(width);
    put16(height);
    put16(depth);
    put16(flags);
    put16(size);
}

void send_licence(void)
{
    put32(SEC_LICENSE_PKT);
    put8(LICENCE_TAG_ERROR_ALERT);
    put8(3);
    put16(16);
    put32(7);
    put32(2);
    put32(0);
    send_packet(3);
}

void send_demand_active(unsigned int width, unsigned int height, unsigned int depth)
{
    int i;

    begin_pdu(RDP_PDU_DEMAND_ACTIVE);
    put32(0x103ea);
    put16(4);
    put16(4 + 28);
    put32(0x00504452);
    put16(1);
    put16(0);
    put16(RDP_CAPSET_BITMAP);
    put16(28);
    put16(depth);
    put_fill(0, 6);
    put16(width);
    put16(height);
    put_fill(0, 12);
    end_pdu();

    for (i = 0; i < 4; i++)
    {
        begin_data(RDP_DATA_PDU_CONTROL);
        end_pdu();
    }
}

void start_session(unsigned int width, unsigned int height, unsigned int depth)
{
    send_licence();
    send_demand_active(width, height, depth);
}

void run_session(void)
{
    session_result = ui_main();
    session_unread = packet_count - packet_next;
}

STREAM mcs_recv(uint16 *channel, uint8 *rdpver)
{
    PACKET *packet;

    if (packet_next == packet_count || g_network_error) return NULL;
    packet = &packets[packet_next++];
    free(incoming.data);
    incoming.data = malloc(packet->size ? packet->size : 1);
    memcpy(incoming.data, packet->data, packet->size);
    incoming.p = incoming.data;
    incoming.end = incoming.data + packet->size;
    incoming.size = packet->size;
    *channel = MCS_GLOBAL_CHANNEL;
    if (rdpver) *rdpver = packet->version;
    return &incoming;
}

STREAM mcs_init(int length)
{
    free(outgoing.data);
    outgoing.data = outgoing.p = calloc(1, length + 8);
    outgoing.end = outgoing.data + length + 8;
    outgoing.size = length + 8;
    s_push_layer(&outgoing, mcs_hdr, 8);
    return &outgoing;
}

void mcs_send_to_channel(STREAM s, uint16 channel)
{
    (void)channel;
    CHECK(s->end <= s->data + s->size);
}

RD_BOOL mcs_connect_start(char *server, char *username, char *domain, char *password, RD_BOOL reconnect,
                          uint32 *selected_protocol)
{
    (void)server; (void)username; (void)domain; (void)password; (void)reconnect;
    *selected_protocol = 1;
    g_encryption = session_encryption;
    return True;
}

RD_BOOL mcs_connect_finalize(STREAM s)
{
    (void)s;
    return True;
}

void mcs_disconnect(void)
{
}

void mcs_reset_state(void)
{
}

char *tcp_get_address(void)
{
    return "127.0.0.1";
}

DWORD WINAPI GetModuleFileNameA(HMODULE module, LPSTR name, DWORD size)
{
    (void)module;
    snprintf(name, size, "C:\\Windows\\system32\\mstsc.exe");
    return strlen(name);
}

int mi_create_window(void)
{
    session_windows++;
    return 1;
}

int mi_main_loop(void)
{
    while (packet_next < packet_count)
    {
        if (!ui_read_wire())
        {
            session_ended = 1;
            break;
        }
    }
    ui_invalidate(0, 0, 32767, 32767);
    return 1;
}

void mi_paint_rect(char *data, int width, int height, int x, int y, int cx, int cy)
{
    int size = cx * cy * ((g_server_depth + 7) / 8);

    (void)width; (void)height; (void)x; (void)y;
    while (size--) session_painted += (uint8)*data++;
}

void *mi_create_cursor(unsigned int x, unsigned int y, int width, int height, unsigned char *andmask,
                       unsigned char *xormask)
{
    int i;

    (void)x; (void)y;
    session_cursors++;
    for (i = 0; i < width / 8 * height; i++) session_painted += andmask[i] + xormask[i];
    return NULL;
}

int mi_read_keyboard_state(void) { return 0; }
void mi_error(char *msg) { printf("  client: %s", msg); }
void mi_warning(char *msg) { (void)msg; }
void mi_begin_update(void) { }
void mi_end_update(void) { }
void mi_fill_rect(int x, int y, int cx, int cy, int colour) { (void)x; (void)y; (void)cx; (void)cy; (void)colour; }
void mi_screen_copy(int x, int y, int cx, int cy, int sx, int sy) { (void)x; (void)y; (void)cx; (void)cy; (void)sx; (void)sy; }
void mi_set_clip(int x, int y, int cx, int cy) { (void)x; (void)y; (void)cx; (void)cy; }
void mi_reset_clip(void) { }
void mi_line(int x1, int y1, int x2, int y2, int colour) { (void)x1; (void)y1; (void)x2; (void)y2; (void)colour; }
void mi_destroy_cursor(void *cursor) { (void)cursor; }
void mi_set_cursor(void *cursor) { (void)cursor; }
void mi_set_null_cursor(void) { }

void *rdssl_sha1_info_create(void) { return NULL; }
void rdssl_sha1_info_delete(void *info) { (void)info; }
void rdssl_sha1_clear(void *info) { (void)info; }
void rdssl_sha1_transform(void *info, char *data, int len) { (void)info; while (len-- > 0) session_painted += *data++; }
void rdssl_sha1_complete(void *info, char *data) { (void)info; memset(data, 0, 20); }
void *rdssl_md5_info_create(void) { return NULL; }
void rdssl_md5_info_delete(void *info) { (void)info; }
void rdssl_md5_clear(void *info) { (void)info; }
void rdssl_md5_transform(void *info, char *data, int len) { (void)info; (void)data; (void)len; }
void rdssl_md5_complete(void *info, char *data) { (void)info; memset(data, 0, 16); }
void rdssl_hmac_md5(char *key, int keylen, char *data, int len, char *output)
{
    (void)key; (void)keylen; (void)data; (void)len;
    memset(output, 0, 16);
}
void *rdssl_rc4_info_create(void) { return NULL; }
void rdssl_rc4_info_delete(void *info) { (void)info; }
void rdssl_rc4_set_key(void *info, char *key, int len) { (void)info; (void)key; (void)len; }
void rdssl_rc4_crypt(void *info, char *in, char *out, int len) { (void)info; if (len > 0) memmove(out, in, len); }
int rdssl_mod_exp(char *out, int out_len, char *in, int in_len, char *mod, int mod_len, char *exp, int exp_len)
{
    (void)in; (void)in_len; (void)mod; (void)mod_len; (void)exp; (void)exp_len;
    memset(out, 0, out_len);
    return out_len;
}
int rdssl_sign_ok(char *e, int e_len, char *n, int n_len, char *sign, int sign_len, char *sign2, int sign_len2, char *key)
{
    (void)e; (void)e_len; (void)n; (void)n_len; (void)sign; (void)sign_len; (void)sign2; (void)sign_len2; (void)key;
    return 0;
}
PCCERT_CONTEXT rdssl_cert_read(uint8 *data, uint32 len)
{
    while (len--) session_painted += *data++;
    return NULL;
}
void rdssl_cert_free(PCCERT_CONTEXT context) { (void)context; }
uint8 *rdssl_cert_to_rkey(PCCERT_CONTEXT cert, uint32 *key_len) { (void)cert; (void)key_len; return NULL; }
RD_BOOL rdssl_certs_ok(PCCERT_CONTEXT server_cert, PCCERT_CONTEXT cacert) { (void)server_cert; (void)cacert; return False; }
int rdssl_rkey_get_exp_mod(uint8 *rkey, uint8 *exponent, uint32 max_exp_len, uint8 *modulus, uint32 max_mod_len)
{
    (void)rkey; (void)exponent; (void)max_exp_len; (void)modulus; (void)max_mod_len;
    return 1;
}
void rdssl_rkey_free(uint8 *rkey) { (void)rkey; }
