/* hs_screen.c: streams the Sample's screen over the USB network (hs-screen.so, LD_PRELOAD).
 *
 *   TCP 8091   raw stream: hello, full frame, then changed rows only (format in hss_proto.h), <= 30 fps
 *   HTTP 8092  GET /screen.bmp (one current frame), GET /view (page for an OBS Browser Source)
 *
 * What is captured: the buffer that is really on the glass. ioctl() is interposed and two DRM calls
 * are watched after the kernel accepted them: PAGE_FLIP (0xB0, the fb id the kernel was given, so a
 * hook later in the chain that swaps in its own buffer, like hs-seq, is seen as it is) and DIRTYFB
 * (0xB1: SampQOL's overlays and hs-seq's meters draw on the shown buffer and then send one; the
 * SPI panel only updates on those two). drmModePageFlip is interposed too, as a fallback for a flip
 * that did not come through ioctl().
 *
 * Rules learned on this hardware:
 *  1. No lock is ever held across the real call. Nothing here waits: the copy is guarded by a
 *     try-flag; a thread that finds it taken marks the frame missed and returns.
 *  2. The flip path does a memcpy into our buffer and bumps a sequence number. Mapping buffers,
 *     allocation, sockets and logging all happen on our own thread.
 *  3. Size and pixel format come from DRM (GETFB on the first shown buffer), not from constants.
 *  4. libc/libdl/pthread only; every hook chains with dlsym(RTLD_NEXT). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "hss_proto.h"

#define STREAM_PORT 8091
#define HTTP_PORT   8092
#define TICK_MS     33          /* ~30 fps cap */
#define STUCK_MS    3000        /* a stream client that takes nothing for this long is dropped */
#define HTTP_MS     5000
#define HTTP_KEEP_MS 3000       /* copies keep running this long after the last /screen.bmp */
#define MAX_STREAM  3
#define MAX_HTTP    6
#define MAX_W       1024
#define MAX_H       1024
#define LOG         "/tmp/hs-screen.log"

/* ---------- DRM ioctls ---------- */
struct fbcmd { uint32_t fb_id, width, height, pitch, bpp, depth, handle; };
struct mapdumb { uint32_t handle, pad; uint64_t offset; };
struct gemclose { uint32_t handle, pad; };
struct cliprect { uint16_t x1, y1, x2, y2; };
struct dirtycmd { uint32_t fb_id, flags, color, num_clips; uint64_t clips_ptr; };
struct flipcmd { uint32_t crtc_id, fb_id, flags, reserved; uint64_t user_data; };
struct crtccmd { uint64_t set_connectors_ptr; uint32_t count_connectors, crtc_id, fb_id; };   /* head only */
#define GETFB     _IOWR('d', 0xAD, struct fbcmd)
#define MAP_DUMB  _IOWR('d', 0xB3, struct mapdumb)
#define GEM_CLOSE _IOW('d', 0x09, struct gemclose)
enum { NR_SETCRTC = 0xA2, NR_RMFB = 0xAF, NR_FLIP = 0xB0, NR_DIRTY = 0xB1 };

typedef int (*ioctl_fn)(int, unsigned long, ...);
typedef int (*flip_fn)(int, uint32_t, uint32_t, uint32_t, void *);
static ioctl_fn real_ioctl;

/* ---------- shared between the flip path and our thread ---------- */
struct slot { _Atomic uint32_t id; int fd; const uint8_t *px; uint32_t pitch; size_t len; };
static struct slot slots[16];

static int g_w, g_h, g_fmt;                 /* set once by our thread before `shot` is published */
static size_t g_rb;                         /* packed row bytes */
static uint8_t *_Atomic shot;               /* last frame on the glass, packed */
static atomic_uint shot_seq;                /* seqlock: odd while a copy runs */
static atomic_flag busy = ATOMIC_FLAG_INIT; /* one copier at a time; others never wait */
static atomic_int missed;                   /* a copy was skipped because busy was taken */
static atomic_int want;                     /* copies only run while someone watches */
static _Atomic uint64_t shown;              /* fd << 32 | fb id on the glass */
static _Atomic uint64_t need_map;           /* a shown fb we have no mapping for yet */
static atomic_uint n_flip, n_dirty, n_grab, n_missed;

static inline uint64_t pack(int fd, uint32_t fb) { return (uint64_t)(uint32_t)fd << 32 | fb; }

static struct slot *find(uint64_t key)
{
    for (int i = 0; i < 16; ++i)
        if (atomic_load_explicit(&slots[i].id, memory_order_acquire) == (uint32_t)key && slots[i].fd == (int)(key >> 32))
            return &slots[i];
    return NULL;
}

/* Copy rows [y0, y1) of the shown fb into `shot`. Never waits. */
static void grab(int y0, int y1)
{
    uint8_t *dst = atomic_load_explicit(&shot, memory_order_acquire);
    if (!dst) return;
    for (int round = 0; round < 3; ++round) {
        if (atomic_flag_test_and_set_explicit(&busy, memory_order_acquire)) {
            atomic_store_explicit(&missed, 1, memory_order_release);
            atomic_fetch_add_explicit(&n_missed, 1, memory_order_relaxed);
            return;
        }
        uint64_t key = atomic_load_explicit(&shown, memory_order_acquire);
        struct slot *s = find(key);
        if (s && s->px) {
            if (y0 < 0) y0 = 0;
            if (y1 > g_h) y1 = g_h;
            unsigned q = atomic_load_explicit(&shot_seq, memory_order_relaxed);
            atomic_store_explicit(&shot_seq, q + 1, memory_order_relaxed);
            atomic_thread_fence(memory_order_release);
            for (int y = y0; y < y1; ++y) memcpy(dst + (size_t)y * g_rb, s->px + (size_t)y * s->pitch, g_rb);
            atomic_store_explicit(&shot_seq, q + 2, memory_order_release);
            atomic_fetch_add_explicit(&n_grab, 1, memory_order_relaxed);
        } else if (!s) atomic_store_explicit(&need_map, key, memory_order_release);
        atomic_flag_clear_explicit(&busy, memory_order_release);
        if (!atomic_exchange_explicit(&missed, 0, memory_order_acq_rel)) return;
        y0 = 0; y1 = g_h;                   /* another update came in while we copied: take it all */
    }
}

static void on_shown(int fd, uint32_t fb, int y0, int y1, int flip)
{
    uint64_t key = pack(fd, fb);
    if (flip) {
        atomic_store_explicit(&shown, key, memory_order_release);
        atomic_fetch_add_explicit(&n_flip, 1, memory_order_relaxed);
    } else {
        if (atomic_load_explicit(&shown, memory_order_acquire) != key) return;   /* not on the glass */
        atomic_fetch_add_explicit(&n_dirty, 1, memory_order_relaxed);
    }
    if (!find(key)) { atomic_store_explicit(&need_map, key, memory_order_release); return; }
    if (atomic_load_explicit(&want, memory_order_relaxed)) grab(y0, y1);
}

static __thread int flip_ioctl_seen;

int ioctl(int fd, unsigned long req, ...)
{
    va_list ap;
    va_start(ap, req);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (!real_ioctl) real_ioctl = (ioctl_fn)dlsym(RTLD_NEXT, "ioctl");
    int rc = real_ioctl(fd, req, arg);
    if (rc || ((req >> 8) & 0xff) != 'd' || !arg) return rc;
    switch (req & 0xff) {
    case NR_FLIP:
        flip_ioctl_seen = 1;
        on_shown(fd, ((struct flipcmd *)arg)->fb_id, 0, MAX_H, 1);
        break;
    case NR_DIRTY: {
        struct dirtycmd *d = arg;
        int y0 = 0, y1 = MAX_H;
        if (d->num_clips && d->clips_ptr) {
            const struct cliprect *c = (const struct cliprect *)(uintptr_t)d->clips_ptr;
            y0 = MAX_H; y1 = 0;
            for (uint32_t i = 0; i < d->num_clips && i < 64; ++i) {
                if (c[i].y1 < y0) y0 = c[i].y1;
                if (c[i].y2 > y1) y1 = c[i].y2;
            }
            if (d->num_clips > 64) { y0 = 0; y1 = MAX_H; }
        }
        on_shown(fd, d->fb_id, y0, y1, 0);
        break;
    }
    case NR_SETCRTC:
        if (((struct crtccmd *)arg)->fb_id) on_shown(fd, ((struct crtccmd *)arg)->fb_id, 0, MAX_H, 1);
        break;
    case NR_RMFB: {
        struct slot *s = find(pack(fd, *(uint32_t *)arg));
        if (s) atomic_store_explicit(&s->id, 0, memory_order_release);   /* our thread unmaps it later */
        break;
    }
    }
    return rc;
}

int drmModePageFlip(int fd, uint32_t crtc, uint32_t fb, uint32_t flags, void *ud)
{
    static flip_fn real;
    if (!real) real = (flip_fn)dlsym(RTLD_NEXT, "drmModePageFlip");
    flip_ioctl_seen = 0;
    int rc = real(fd, crtc, fb, flags, ud);
    if (!rc && !flip_ioctl_seen) on_shown(fd, fb, 0, MAX_H, 1);   /* the flip bypassed ioctl() */
    return rc;
}

/* ---------- our thread ---------- */
static void hlog(const char *fmt, ...)
{
    FILE *f = fopen(LOG, "a");
    if (!f) return;
    time_t t = time(NULL);
    char ts[32];
    strftime(ts, sizeof ts, "%F %T", localtime(&t));
    fprintf(f, "%s ", ts);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f);
    fclose(f);
}

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }

static uint8_t *cur, *prev, *pkt, *hframe, *bmp;   /* our thread only */
static size_t pkt_max;

/* Map a newly seen fb. The first one sets the geometry. */
static void map_fb(uint64_t key)
{
    int fd = (int)(key >> 32);
    uint32_t id = (uint32_t)key;
    if (find(key)) return;
    struct fbcmd f = { .fb_id = id };
    if (real_ioctl(fd, GETFB, &f)) { hlog("GETFB %u failed: %s", id, strerror(errno)); return; }
    int fmt = f.bpp == 32 && f.depth == 24 ? HSS_XRGB8888 : f.bpp == 16 && f.depth == 16 ? HSS_RGB565 : 0;
    const uint8_t *px = NULL;
    size_t len = (size_t)f.pitch * f.height;
    if (f.handle) {
        struct mapdumb m = { .handle = f.handle };
        if (!real_ioctl(fd, MAP_DUMB, &m)) {
            void *p = mmap(0, len, PROT_READ, MAP_SHARED, fd, m.offset);
            if (p != MAP_FAILED) px = p;
        }
        struct gemclose g = { .handle = f.handle };     /* the mapping keeps its own reference */
        real_ioctl(fd, GEM_CLOSE, &g);
    }
    int first = !atomic_load_explicit(&shot, memory_order_acquire);
    hlog("fb %u: %ux%u bpp %u depth %u pitch %u format %s%s%s", id, f.width, f.height, f.bpp, f.depth, f.pitch,
         fmt == HSS_XRGB8888 ? "XRGB8888" : fmt == HSS_RGB565 ? "RGB565" : "unsupported",
         px ? "" : " (not mapped)", first ? " -> stream geometry" : "");
    if (px && first && fmt && f.width && f.height && f.width <= MAX_W && f.height <= MAX_H) {
        g_w = (int)f.width; g_h = (int)f.height; g_fmt = fmt; g_rb = (size_t)g_w * hss_bpp(fmt);
        size_t fs = g_rb * g_h;
        pkt_max = hss_max_frame(g_w, g_h, g_fmt);
        uint8_t *s = calloc(1, fs);
        cur = calloc(1, fs); prev = calloc(1, fs); hframe = calloc(1, fs);
        pkt = malloc(pkt_max); bmp = malloc(hss_bmp_size(g_w, g_h));
        if (!s || !cur || !prev || !hframe || !pkt || !bmp) { hlog("out of memory"); return; }
        atomic_store_explicit(&shot, s, memory_order_release);
    }
    if (px && (!g_w || f.width != (uint32_t)g_w || f.height != (uint32_t)g_h || fmt != g_fmt)) {
        hlog("fb %u does not match the stream geometry: not captured", id);
        munmap((void *)px, len); px = NULL;
    }
    for (int i = 0; i < 16; ++i) {
        if (atomic_load_explicit(&slots[i].id, memory_order_acquire)) continue;
        if (slots[i].px) {                  /* an fb removed by RMFB: unmap once no copy uses it */
            while (atomic_flag_test_and_set_explicit(&busy, memory_order_acquire)) { struct timespec t = {0, 1000000}; nanosleep(&t, NULL); }
            munmap((void *)slots[i].px, slots[i].len);
            slots[i].px = NULL;
            atomic_flag_clear_explicit(&busy, memory_order_release);
        }
        slots[i].fd = fd; slots[i].px = px; slots[i].pitch = f.pitch; slots[i].len = len;
        atomic_store_explicit(&slots[i].id, id, memory_order_release);
        return;
    }
    hlog("no free slot for fb %u", id);
    if (px) munmap((void *)px, len);
}

/* Consistent copy of `shot` into dst. Returns the sequence it got, or 0 if no frame yet. */
static unsigned snapshot(uint8_t *dst)
{
    uint8_t *s = atomic_load_explicit(&shot, memory_order_acquire);
    if (!s) return 0;
    unsigned a = 0;
    for (int i = 0; i < 8; ++i) {
        a = atomic_load_explicit(&shot_seq, memory_order_acquire);
        if (a & 1) { struct timespec t = {0, 200000}; nanosleep(&t, NULL); continue; }
        memcpy(dst, s, g_rb * g_h);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&shot_seq, memory_order_relaxed) == a) return a | 0x80000000u;
    }
    return a | 0x80000000u;                 /* torn at worst; the next change repairs it */
}

struct client {
    int fd, hello;
    uint8_t *buf;
    size_t len, off, cap;
    int need_full;
    long progress, t0;
    char req[1024];
    size_t rlen;
};
static struct client sc[MAX_STREAM], hc[MAX_HTTP];

static void drop(struct client *c, const char *why)
{
    if (c->fd < 0) return;
    if (why) hlog("client %d dropped: %s", c->fd, why);
    close(c->fd);
    free(c->buf);
    memset(c, 0, sizeof *c);
    c->fd = -1;
}

static int listen_on(int port)
{
    int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0), one = 1;
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4)) {
        hlog("port %d: %s", port, strerror(errno));
        close(s);
        return -1;
    }
    return s;
}

static int accept_into(int ls, struct client *arr, int n)
{
    int fd = accept4(ls, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd < 0) return -1;
    for (int i = 0; i < n; ++i)
        if (arr[i].fd < 0) {
            memset(&arr[i], 0, sizeof arr[i]);
            arr[i].fd = fd; arr[i].t0 = arr[i].progress = now_ms();
            int one = 1;
            setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            return i;
        }
    close(fd);                              /* full */
    return -1;
}

/* Send what the socket takes now. 0 ok, -1 dead. */
static int pump(struct client *c)
{
    while (c->off < c->len) {
        ssize_t n = send(c->fd, c->buf + c->off, c->len - c->off, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) { c->off += (size_t)n; c->progress = now_ms(); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
        if (n < 0 && errno == EINTR) continue;
        return -1;
    }
    c->off = c->len = 0;
    return 0;
}

static const char VIEW[] =
    "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content=\"width=device-width\">"
    "<title>Sample screen</title><style>html,body{margin:0;height:100%;background:#000;overflow:hidden}"
    "canvas{display:block;width:100vw;height:100vh;object-fit:contain;image-rendering:pixelated}</style></head>"
    "<body><canvas id=c></canvas><script>\n"
    "var c=document.getElementById('c'),x=c.getContext('2d'),i=new Image(),t=0;\n"
    "function next(){t=performance.now();i.src='/screen.bmp?'+Math.round(t)}\n"
    "i.onload=function(){if(c.width!=i.naturalWidth){c.width=i.naturalWidth;c.height=i.naturalHeight}"
    "x.drawImage(i,0,0);setTimeout(next,Math.max(0,66-(performance.now()-t)))};\n"
    "i.onerror=function(){setTimeout(next,500)};next();\n"
    "</script></body></html>\n";

static long http_until;

static void http_answer(struct client *c)
{
    const char *type = "text/plain", *status = "404 Not Found";
    const uint8_t *body = (const uint8_t *)"not found\n";
    size_t blen = 10;
    if (!strncmp(c->req, "GET /screen.bmp", 15) && (c->req[15] == ' ' || c->req[15] == '?')) {
        if (!atomic_load_explicit(&shot, memory_order_acquire)) { status = "503 Service Unavailable"; body = (const uint8_t *)"no frame yet\n"; blen = 13; }
        else {
            http_until = now_ms() + HTTP_KEEP_MS;
            if (!atomic_exchange(&want, 1)) grab(0, g_h);    /* copies were off: take the glass now */
            snapshot(hframe);
            blen = hss_bmp(hframe, g_w, g_h, g_fmt, bmp);
            body = bmp; type = "image/bmp"; status = "200 OK";
        }
    } else if (!strncmp(c->req, "GET /view", 9) && (c->req[9] == ' ' || c->req[9] == '?' || c->req[9] == '/')) {
        body = (const uint8_t *)VIEW; blen = sizeof VIEW - 1; type = "text/html; charset=utf-8"; status = "200 OK";
    }
    char head[256];
    int hl = snprintf(head, sizeof head, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                      "Cache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\nConnection: close\r\n\r\n", status, type, blen);
    c->buf = malloc((size_t)hl + blen);
    if (!c->buf) { drop(c, "out of memory"); return; }
    memcpy(c->buf, head, (size_t)hl);
    memcpy(c->buf + hl, body, blen);
    c->len = (size_t)hl + blen; c->off = 0; c->cap = c->len;
}

static void *serve(void *unused)
{
    (void)unused;
    for (int i = 0; i < MAX_STREAM; ++i) sc[i].fd = -1;
    for (int i = 0; i < MAX_HTTP; ++i) hc[i].fd = -1;
    int ls = listen_on(STREAM_PORT), lh = listen_on(HTTP_PORT);
    hlog("started pid %d: stream %d, http %d", (int)getpid(), ls >= 0 ? STREAM_PORT : -1, lh >= 0 ? HTTP_PORT : -1);
    unsigned last_seq = 0;
    long next_tick = 0, next_stats = now_ms() + 10000;
    unsigned long frames = 0, bytes = 0;
    for (;;) {
        uint64_t m = atomic_exchange_explicit(&need_map, 0, memory_order_acq_rel);
        if (m) { map_fb(m); if (atomic_load(&want)) grab(0, g_h); }

        long t = now_ms();
        int streams = 0;
        for (int i = 0; i < MAX_STREAM; ++i) streams += sc[i].fd >= 0;
        int w = streams > 0 || t < http_until;
        if (w && !atomic_exchange(&want, 1)) grab(0, g_h);  /* copies were off: take the glass now */
        if (!w) atomic_store(&want, 0);
        if (w && atomic_load_explicit(&missed, memory_order_acquire) && atomic_exchange(&missed, 0)) grab(0, g_h);

        if (streams && g_w && t >= next_tick) {
            next_tick = t + TICK_MS;
            unsigned q = atomic_load_explicit(&shot_seq, memory_order_acquire) | 0x80000000u;
            int changed = q != last_seq;
            size_t plen = 0;
            if (changed) {
                last_seq = snapshot(cur);
                plen = hss_encode(prev, cur, g_w, g_h, g_fmt, 0, pkt, pkt_max);
            }
            for (int i = 0; i < MAX_STREAM; ++i) {
                struct client *c = &sc[i];
                if (c->fd < 0) continue;
                if (!c->buf) {
                    c->cap = HSS_HELLO_LEN + pkt_max;
                    if (!(c->buf = malloc(c->cap))) { drop(c, "out of memory"); continue; }
                }
                if (c->len) { if (changed) c->need_full = 1; continue; }   /* still sending: catch up later */
                if (!c->hello) { c->len = hss_hello(c->buf, g_w, g_h, g_fmt); c->hello = 1; c->need_full = 1; }
                if (c->need_full) {
                    c->len += hss_encode(NULL, changed ? cur : prev, g_w, g_h, g_fmt, 1, c->buf + c->len, c->cap - c->len);
                    c->need_full = 0;
                } else if (plen) { memcpy(c->buf, pkt, plen); c->len = plen; }
                if (c->len) { c->progress = t; frames++; bytes += c->len; }
            }
            if (changed) { uint8_t *x = prev; prev = cur; cur = x; }
        }

        struct pollfd p[2 + MAX_STREAM + MAX_HTTP];
        int np = 0;
        p[np++] = (struct pollfd){ .fd = ls, .events = POLLIN };
        p[np++] = (struct pollfd){ .fd = lh, .events = POLLIN };
        for (int i = 0; i < MAX_STREAM; ++i) p[np++] = (struct pollfd){ .fd = sc[i].fd, .events = POLLIN | (sc[i].len ? POLLOUT : 0) };
        for (int i = 0; i < MAX_HTTP; ++i) p[np++] = (struct pollfd){ .fd = hc[i].fd, .events = hc[i].len ? POLLOUT : POLLIN };
        int timeout = streams ? (int)(next_tick > t ? next_tick - t : 0) : w ? 20 : 50;
        if (timeout > 50) timeout = 50;
        if (poll(p, (nfds_t)np, timeout) < 0 && errno != EINTR) { struct timespec s = {0, 50000000}; nanosleep(&s, NULL); continue; }
        t = now_ms();

        if (ls >= 0 && (p[0].revents & POLLIN)) {
            int i = accept_into(ls, sc, MAX_STREAM);
            if (i >= 0) hlog("stream client %d connected", sc[i].fd);
        }
        if (lh >= 0 && (p[1].revents & POLLIN)) accept_into(lh, hc, MAX_HTTP);
        for (int i = 0; i < MAX_STREAM; ++i) {
            struct client *c = &sc[i];
            if (c->fd < 0) continue;
            short re = p[2 + i].revents;
            if (re & POLLIN) {
                char junk[256];
                ssize_t n = recv(c->fd, junk, sizeof junk, MSG_DONTWAIT);
                if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) { drop(c, "closed"); continue; }
            }
            if (re & (POLLERR | POLLHUP)) { drop(c, "closed"); continue; }
            if (c->len && pump(c)) { drop(c, "send failed"); continue; }
            if (c->len && t - c->progress > STUCK_MS) drop(c, "too slow");
        }
        for (int i = 0; i < MAX_HTTP; ++i) {
            struct client *c = &hc[i];
            if (c->fd < 0) continue;
            short re = p[2 + MAX_STREAM + i].revents;
            if (!c->len && (re & POLLIN)) {
                ssize_t n = recv(c->fd, c->req + c->rlen, sizeof c->req - 1 - c->rlen, MSG_DONTWAIT);
                if (n <= 0 && !(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) { drop(c, NULL); continue; }
                if (n > 0) { c->rlen += (size_t)n; c->req[c->rlen] = 0; }
                if (strstr(c->req, "\r\n\r\n") || strstr(c->req, "\n\n") || c->rlen >= sizeof c->req - 1) http_answer(c);
                if (c->fd < 0) continue;
            }
            if (c->len && pump(c)) { drop(c, NULL); continue; }
            if (c->fd >= 0 && c->buf && !c->len) { shutdown(c->fd, SHUT_WR); drop(c, NULL); continue; }
            if (c->fd >= 0 && t - c->t0 > HTTP_MS) drop(c, "http timeout");
        }

        if (t >= next_stats) {
            if (streams || frames)
                hlog("10 s: flips %u dirty %u copies %u missed %u | stream clients %d updates %lu bytes %lu",
                     atomic_exchange(&n_flip, 0), atomic_exchange(&n_dirty, 0), atomic_exchange(&n_grab, 0),
                     atomic_exchange(&n_missed, 0), streams, frames, bytes);
            else { atomic_store(&n_flip, 0); atomic_store(&n_dirty, 0); atomic_store(&n_grab, 0); atomic_store(&n_missed, 0); }
            frames = bytes = 0;
            next_stats = t + 10000;
        }
    }
    return NULL;
}

/* Only the stock app serves: preloads are inherited by setarch and anything the app spawns. */
__attribute__((constructor)) static void hs_screen_init(void)
{
    if (!real_ioctl) real_ioctl = (ioctl_fn)dlsym(RTLD_NEXT, "ioctl");
    const char *want_name = getenv("HS_SCREEN_PROC");
    if (strcmp(program_invocation_short_name, want_name && *want_name ? want_name : "MPC Sample")) return;
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, serve, NULL)) hlog("thread failed");
    pthread_attr_destroy(&a);
}
