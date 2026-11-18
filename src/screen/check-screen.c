/* Screen-stream check: hello, row diff, packet encoder (decoded back), BMP writer.
 * cc -O2 -Wall -Wextra -I. check-screen.c -o /tmp/check-screen && /tmp/check-screen */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hss_proto.h"

enum { W = 320, H = 240 };
static uint8_t a[W * H * 4], b[W * H * 4], dec[W * H * 4], out[W * H * 4 + H * HSS_PKT_HDR], img[54 + W * H * 3];

static unsigned rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | (uint32_t)rd16(p + 2) << 16; }

/* Apply packets to a frame as a client would; returns the packet count, asserts on bad framing. */
static int apply(uint8_t *frame, const uint8_t *p, size_t n, int w, int h, int fmt, int *rows)
{
    size_t rb = (size_t)w * hss_bpp(fmt), i = 0;
    int pk = 0;
    *rows = 0;
    while (i < n) {
        assert(n - i >= HSS_PKT_HDR && !memcmp(p + i, "HSR1", 4));
        unsigned y0 = rd16(p + i + 4), c = rd16(p + i + 6);
        assert(c > 0 && y0 + c <= (unsigned)h);
        assert(n - i - HSS_PKT_HDR >= c * rb);
        memcpy(frame + y0 * rb, p + i + HSS_PKT_HDR, c * rb);
        i += HSS_PKT_HDR + c * rb;
        *rows += (int)c; ++pk;
    }
    assert(i == n);
    return pk;
}

static void fill(uint8_t *f, size_t n, unsigned seed) { for (size_t i = 0; i < n; ++i) f[i] = (uint8_t)((seed = seed * 1103515245u + 12345u) >> 16); }

static void check_fmt(int fmt)
{
    size_t rb = (size_t)W * hss_bpp(fmt), fs = rb * H, cap = hss_max_frame(W, H, fmt);
    int rows;
    fill(a, fs, 1);
    memcpy(b, a, fs);

    /* full frame: one packet, all rows */
    size_t n = hss_encode(NULL, a, W, H, fmt, 1, out, cap);
    assert(n == HSS_PKT_HDR + fs);
    memset(dec, 0, fs);
    assert(apply(dec, out, n, W, H, fmt, &rows) == 1 && rows == H && !memcmp(dec, a, fs));

    /* no change: nothing */
    assert(hss_encode(a, b, W, H, fmt, 0, out, cap) == 0);

    /* one pixel on row 7: one packet with exactly that row */
    b[7 * rb + 5] ^= 0xff;
    n = hss_encode(a, b, W, H, fmt, 0, out, cap);
    assert(n == HSS_PKT_HDR + rb && rd16(out + 4) == 7 && rd16(out + 6) == 1);
    memcpy(dec, a, fs);
    apply(dec, out, n, W, H, fmt, &rows);
    assert(!memcmp(dec, b, fs));

    /* rows 10 and 12 (gap 1 <= HSS_MERGE_GAP): merged into one 3-row packet */
    memcpy(b, a, fs);
    b[10 * rb] ^= 1; b[12 * rb + rb - 1] ^= 1;
    n = hss_encode(a, b, W, H, fmt, 0, out, cap);
    assert(n == HSS_PKT_HDR + 3 * rb && rd16(out + 4) == 10 && rd16(out + 6) == 3);

    /* rows 20 and 30: two packets */
    memcpy(b, a, fs);
    b[20 * rb] ^= 1; b[30 * rb] ^= 1;
    n = hss_encode(a, b, W, H, fmt, 0, out, cap);
    memcpy(dec, a, fs);
    assert(apply(dec, out, n, W, H, fmt, &rows) == 2 && rows == 2 && !memcmp(dec, b, fs));

    /* first and last rows */
    memcpy(b, a, fs);
    b[0] ^= 1; b[(H - 1) * rb + 3] ^= 1;
    n = hss_encode(a, b, W, H, fmt, 0, out, cap);
    memcpy(dec, a, fs);
    assert(apply(dec, out, n, W, H, fmt, &rows) == 2 && rows == 2 && !memcmp(dec, b, fs));

    /* random sparse changes, 200 rounds: decoded frame always equals the new one, never more rows than needed+gaps */
    unsigned s = 99;
    memcpy(dec, a, fs);
    for (int r = 0; r < 200; ++r) {
        memcpy(b, a, fs);
        int k = (int)((s = s * 1103515245u + 12345u) >> 16) % 12, changed = 0;
        int seen[H] = {0};
        for (int j = 0; j < k; ++j) {
            int y = (int)((s = s * 1103515245u + 12345u) >> 16) % H, x = (int)((s = s * 1103515245u + 12345u) >> 16) % (int)rb;
            b[y * rb + x] ^= (uint8_t)(1 + j);
            if (!seen[y]) { seen[y] = 1; ++changed; }
        }
        n = hss_encode(a, b, W, H, fmt, 0, out, cap);
        apply(dec, out, n, W, H, fmt, &rows);
        assert(!memcmp(dec, b, fs));
        assert(rows >= changed && rows <= changed + (changed ? (changed - 1) * HSS_MERGE_GAP : 0));
        memcpy(a, b, fs);
    }

    /* everything changed: the diff is one packet (rows merge), same size as a full frame */
    fill(b, fs, 7);
    n = hss_encode(a, b, W, H, fmt, 0, out, cap);
    assert(n == HSS_PKT_HDR + fs);

    /* a cap too small stops short instead of overflowing */
    assert(hss_encode(NULL, a, W, H, fmt, 1, out, fs) == 0);
}

int main(void)
{
    uint8_t h[HSS_HELLO_LEN];
    assert(hss_hello(h, 320, 240, HSS_XRGB8888) == 9);
    assert(!memcmp(h, "HSS1", 4) && rd16(h + 4) == 320 && rd16(h + 6) == 240 && h[8] == 2);
    assert(hss_hello(h, 480, 320, HSS_RGB565) == 9 && rd16(h + 4) == 480 && h[8] == 1);

    check_fmt(HSS_XRGB8888);
    check_fmt(HSS_RGB565);

    /* BMP, XRGB8888: header, bottom-up rows, B G R order */
    memset(a, 0, sizeof a);
    a[0] = 0x11; a[1] = 0x22; a[2] = 0x33; a[3] = 0xff;            /* top-left: R33 G22 B11 */
    size_t last = (size_t)(H - 1) * W * 4 + (W - 1) * 4;
    a[last] = 0xaa; a[last + 1] = 0xbb; a[last + 2] = 0xcc;           /* bottom-right */
    size_t n = hss_bmp(a, W, H, HSS_XRGB8888, img);
    assert(n == 230454 && n == hss_bmp_size(W, H));
    assert(img[0] == 'B' && img[1] == 'M' && rd32(img + 2) == n && rd32(img + 10) == 54);
    assert(rd32(img + 18) == W && rd32(img + 22) == H && rd16(img + 28) == 24);
    const uint8_t *tl = img + 54 + (size_t)(H - 1) * W * 3;           /* top row is stored last */
    assert(tl[0] == 0x11 && tl[1] == 0x22 && tl[2] == 0x33);
    const uint8_t *br = img + 54 + (W - 1) * 3;
    assert(br[0] == 0xaa && br[1] == 0xbb && br[2] == 0xcc);

    /* BMP, RGB565: full red, full green, full blue expand to 255; odd width pads rows to 4 bytes */
    uint16_t px[3] = {0xF800, 0x07E0, 0x001F};
    uint8_t f565[6];
    for (int i = 0; i < 3; ++i) { f565[2 * i] = (uint8_t)px[i]; f565[2 * i + 1] = (uint8_t)(px[i] >> 8); }
    n = hss_bmp(f565, 3, 1, HSS_RGB565, img);
    assert(n == 54 + 12);
    const uint8_t want[12] = {0, 0, 255, 0, 255, 0, 255, 0, 0, 0, 0, 0};
    assert(!memcmp(img + 54, want, 12));

    puts("check-screen: all passed");
    return 0;
}
