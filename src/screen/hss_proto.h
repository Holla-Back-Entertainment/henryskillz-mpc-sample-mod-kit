/* hss_proto.h: the screen-stream wire format and the BMP writer, shared by hs_screen.c and the
 * host check (check-screen.c). Pure functions: no I/O, no allocation.
 *
 * Stream (TCP 8091), all little-endian:
 *   hello:  "HSS1" u16 width u16 height u8 format        (1 = RGB565, 2 = XRGB8888)
 *   packet: "HSR1" u16 first_row u16 row_count  then row_count * width pixels in that format
 * The first packets after hello cover the whole frame; after that only rows that changed. */
#ifndef HSS_PROTO_H
#define HSS_PROTO_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { HSS_RGB565 = 1, HSS_XRGB8888 = 2 };
enum { HSS_HELLO_LEN = 9, HSS_PKT_HDR = 8 };
#define HSS_MERGE_GAP 2   /* unchanged rows between two changed runs that are cheaper sent than split */

static inline int hss_bpp(int fmt) { return fmt == HSS_RGB565 ? 2 : 4; }

static inline void hss_put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static inline size_t hss_hello(uint8_t *out, int w, int h, int fmt)
{
    memcpy(out, "HSS1", 4);
    hss_put16(out + 4, (unsigned)w);
    hss_put16(out + 6, (unsigned)h);
    out[8] = (uint8_t)fmt;
    return HSS_HELLO_LEN;
}

/* Worst case for one frame: every row in its own packet. */
static inline size_t hss_max_frame(int w, int h, int fmt)
{
    return (size_t)h * ((size_t)w * hss_bpp(fmt) + HSS_PKT_HDR);
}

static inline size_t hss_put_run(uint8_t *out, const uint8_t *frame, size_t row_bytes, int y0, int n)
{
    memcpy(out, "HSR1", 4);
    hss_put16(out + 4, (unsigned)y0);
    hss_put16(out + 6, (unsigned)n);
    memcpy(out + HSS_PKT_HDR, frame + (size_t)y0 * row_bytes, (size_t)n * row_bytes);
    return HSS_PKT_HDR + (size_t)n * row_bytes;
}

/* Packets that turn `prev` into `cur` (both packed: width * bpp bytes per row). With full set,
 * or prev NULL, every row goes. Returns bytes written to out (0: nothing changed). out must hold
 * hss_max_frame(); cap is checked anyway and the encoder stops short rather than overflow. */
static inline size_t hss_encode(const uint8_t *prev, const uint8_t *cur, int w, int h, int fmt,
                                int full, uint8_t *out, size_t cap)
{
    size_t rb = (size_t)w * hss_bpp(fmt), n = 0;
    if (full || !prev) {
        if (cap < HSS_PKT_HDR + rb * (size_t)h) return 0;
        return hss_put_run(out, cur, rb, 0, h);
    }
    int y = 0;
    while (y < h) {
        while (y < h && !memcmp(prev + (size_t)y * rb, cur + (size_t)y * rb, rb)) ++y;
        if (y >= h) break;
        int y0 = y, last = y;                       /* last changed row of this run */
        for (++y; y < h && y - last <= HSS_MERGE_GAP + 1; ++y)
            if (memcmp(prev + (size_t)y * rb, cur + (size_t)y * rb, rb)) last = y;
        int rows = last - y0 + 1;
        if (n + HSS_PKT_HDR + rb * (size_t)rows > cap) break;
        n += hss_put_run(out + n, cur, rb, y0, rows);
        y = last + 1;
    }
    return n;
}

/* ---------- BMP: 24-bit, bottom-up, any input format ---------- */
static inline size_t hss_bmp_size(int w, int h) { return 54 + (size_t)((w * 3 + 3) & ~3) * h; }

static inline void hss_put32(uint8_t *p, uint32_t v) { hss_put16(p, v & 0xffff); hss_put16(p + 2, v >> 16); }

static inline size_t hss_bmp(const uint8_t *frame, int w, int h, int fmt, uint8_t *out)
{
    size_t stride = (size_t)((w * 3 + 3) & ~3), size = hss_bmp_size(w, h);
    memset(out, 0, 54);
    out[0] = 'B'; out[1] = 'M';
    hss_put32(out + 2, (uint32_t)size);
    hss_put32(out + 10, 54);
    hss_put32(out + 14, 40);
    hss_put32(out + 18, (uint32_t)w);
    hss_put32(out + 22, (uint32_t)h);
    hss_put16(out + 26, 1);
    hss_put16(out + 28, 24);
    hss_put32(out + 34, (uint32_t)(size - 54));
    hss_put32(out + 38, 2835); hss_put32(out + 42, 2835);
    size_t rb = (size_t)w * hss_bpp(fmt);
    for (int y = 0; y < h; ++y) {
        const uint8_t *s = frame + (size_t)y * rb;
        uint8_t *d = out + 54 + (size_t)(h - 1 - y) * stride;
        for (int x = 0; x < w; ++x, d += 3) {
            if (fmt == HSS_RGB565) {
                unsigned v = s[2 * x] | s[2 * x + 1] << 8, r = v >> 11, g = (v >> 5) & 63, b = v & 31;
                d[0] = (uint8_t)(b << 3 | b >> 2); d[1] = (uint8_t)(g << 2 | g >> 4); d[2] = (uint8_t)(r << 3 | r >> 2);
            } else { d[0] = s[4 * x]; d[1] = s[4 * x + 1]; d[2] = s[4 * x + 2]; }   /* XRGB LE = B G R X */
        }
        memset(d, 0, stride - (size_t)w * 3);
    }
    return size;
}
#endif
