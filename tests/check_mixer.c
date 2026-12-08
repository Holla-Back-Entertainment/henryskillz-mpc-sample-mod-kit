#define _GNU_SOURCE
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include "../src/common/qol_map.h"

static const struct qol_map *mock_map(uintptr_t *);
#define qol_map(...) mock_map(__VA_ARGS__)
#define qol_owns mock_owns
static int mock_owns(const void *fn, uintptr_t base) { return fn && base; }
static void *mock_lookup(void *handle, const char *name);
#define dlsym mock_lookup
#include "../src/mixer/graphic_mixer.c"
#undef dlsym

static int updates, paints, draw_stock = 1;
static uint32_t last[W * H], stock[W * H];
static int state[4 + 8 * 30];
static int foreign_build;

static const struct qol_map *mock_map(uintptr_t *base)
{
    static const struct qol_map map = {
        .mix_snapshot = 4, .mix_selected = 0, .mix_editing = 12 + 120 * 2,
        .strip_bytes = 120, .mixer = 32,
    };
    *base = (uintptr_t)state;
    return foreign_build ? NULL : &map;
}

static void sink(int mode, const void *buf, int flag)
{
    if (mode == 32 && buf && flag) {
        ++paints;
        memcpy(last, buf, sizeof last);
    }
}

static void stock_frame(int view, int mode, const char *label, int a, int b, void *c, void *d, void *e)
{
    (void)view; (void)mode; (void)label;
    (void)a; (void)b; (void)c; (void)d; (void)e;
    ++updates;
    if (draw_stock) overlay_update(32, stock, 1);
}

static void *mock_lookup(void *handle, const char *name)
{
    assert(handle == RTLD_NEXT);
    if (!strcmp(name, "mixview_frame")) return stock_frame;
    if (!strcmp(name, "overlay_update")) return sink;
    return NULL;
}

int main(int argc, char **argv)
{
    (void)argv;
    foreign_build = argc > 1;
    state[2] = 1; /* one strip */
    float value = 1.0f;
    memcpy((uint8_t *)state + 16 + 48, &value, sizeof value);
    value = .00003162277f; /* -45 dBFS in the power snapshot */
    memcpy((uint8_t *)state + 16 + 56, &value, sizeof value);

    mixview_frame(0, 0, "", 0, 0, NULL, NULL, NULL);
    assert(updates == 1);
    assert(paints == 1);
    if (foreign_build) {
        assert(last[40 * W + 9] == 0);
        return 0;
    }
    assert(last[40 * W + 9] == rgb(224,224,216));
    assert(last[83 * W + 29] == rgb(50,205,91));
    draw_stock = 0;
    mixview_frame(0, 0, "", 0, 0, NULL, NULL, NULL);
    assert(paints == 1);
    value = .5f;
    memcpy((uint8_t *)state + 16 + 48, &value, sizeof value);
    mixview_frame(0, 0, "", 0, 0, NULL, NULL, NULL);
    assert(updates == 3 && paints == 2);
    assert(last[45 * W + 9] == rgb(224,224,216));
    return 0;
}
