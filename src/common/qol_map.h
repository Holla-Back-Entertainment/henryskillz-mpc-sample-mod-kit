/* Where SampQOL keeps what the kit reads, per mpcqol.so build. The build is told apart by where
 * mpcqol.so exports overlay_update; an unknown build gets NULL and every hook stays off, untouched.
 * Each 0.3.0 value is matched to its 0.2.0 twin by code in docs/dev/SAMPQOL-0.3.0-MAP.md.
 * Needs _GNU_SOURCE before the first include (dladdr, dl_iterate_phdr, RTLD_NOLOAD). */
#ifndef HS_QOL_MAP_H
#define HS_QOL_MAP_H
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <string.h>

struct qol_map {
    uintptr_t overlay_update;       /* identity: offset of the exported overlay_update */
    /* pad mixer state, offsets into mpcqol.so */
    uintptr_t padmix_open, insert_editor, insert_uid, insert_row, set_pending, editor;
    /* channel/pad mixer: snapshot (count at +4, strips from +12), per-view selected and editing */
    uintptr_t mix_snapshot, mix_selected, mix_editing;
    int strip_bytes;
    /* overlay layer ids: 320x31 header, 320x160 list, 320x40 soft keys, mixer console */
    int header, list, softkeys, mixer;
    /* return sites of the pad mixer's overlay_update / overlay_update_rect calls */
    uintptr_t at_header, at_header_list, at_header_ducker;
    uintptr_t at_list_name, at_list_name_rack, at_list_body, at_list_selector, at_list_effect;
    uintptr_t at_soft_selector, at_soft_knobs;
    uintptr_t rect_list_effect, rect_list_name, rect_soft_knobs;
};

static const struct qol_map qol_maps[] = {
    {   /* SampQOL 0.2.0, mpcqol.so sha256 fc9285ac... */
        0x61be4,
        0x1632688, 0x16328dc, 0x16328f4, 0x1632908, 0x1632960, 0x16333a0,
        0x1957ddc, 0x1957948, 0x1957930, 116,
        26, 27, 28, 33,
        0xabc60, 0xac684, 0xad644,
        0xad9e8, 0xab89c, 0xac2f0, 0xad460, 0xada58,
        0xad4ac, 0xad698,
        0xaca6c, 0xabb98, 0xad93c,
    },
    {   /* SampQOL 0.3.0, mpcqol.so sha256 facea6b4... */
        0x6e220,
        0x16d8398, 0x16d8604, 0x16d861c, 0x16d862c, 0x16d8704, 0x16d9160,
        0x19ff710, 0x19ff248, 0x19ff230, 120,
        25, 26, 27, 32,
        0xc2ec4, 0xc4d98, 0xc4890,
        0xc4b98, 0xc28b0, 0xc3558, 0xc43d8, 0xc4c80,
        0xc4434, 0xc48e8,
        0xc39fc, 0xc2df0, 0xc4b88,
    },
    {   /* SampQOL 0.6.1 (firmware 1.4.0.8), mpcqol.so sha256 cc8f3168... */
        0xc90b8,
        0x15ef420, 0x15ef4c8, 0x15ef73c, 0x15ef754, 0x15f4454, 0x169df30,
        0x1bfde74, 0x1bfd8e8, 0x1bfd8d0, 144,
        25, 26, 27, 32,
        0x14a900, 0x14db00, 0x14d5d4,
        0x14d118, 0x14a810, 0x14afe0, 0x14bef8, 0x14d138,
        0x14bf58, 0x14d630,
        0x14b514, 0x14aa10, 0x14d8f4,
    },
    {   /* SampQOL 0.6.1 (firmware 1.3.0.12), mpcqol.so sha256 c668245f... */
        0xc72d0,
        0x15f29a0, 0x15f2a48, 0x15f2cbc, 0x15f2cd4, 0x15f7bd4, 0x16a16b0,
        0x1bfe78c, 0x1bfe200, 0x1bfe1e8, 144,
        25, 26, 27, 32,
        0x14af88, 0x14e188, 0x14dc5c,
        0x14d7a0, 0x14ae98, 0x14b668, 0x14c580, 0x14d7c0,
        0x14c5e0, 0x14dcb8,
        0x14bb9c, 0x14b098, 0x14df7c,
    },
    {   /* SampQOL 0.6.1 (firmware 1.4.0.7), mpcqol.so sha256 b11e581b... */
        0xbc358,
        0x15b59e0, 0x15b5a88, 0x15b5cfc, 0x15b5d14, 0x15baa14, 0x165a290,
        0x1bba134, 0x1bb9ba8, 0x1bb9b90, 144,
        25, 26, 27, 32,
        0x139f84, 0x13d1a4, 0x13cc78,
        0x13c7bc, 0x139e94, 0x13a684, 0x13b59c, 0x13c7dc,
        0x13b5fc, 0x13ccd4,
        0x13abb8, 0x13a0b4, 0x13cf98,
    },
    {   /* SampQOL 0.6.2 (firmware 1.4.0.8), mpcqol.so sha256 f6ecb891... */
        0xc9258,
        0x15effe0, 0x15f0088, 0x15f02fc, 0x15f0314, 0x15f5014, 0x169eaf0,
        0x1bfea34, 0x1bfe4a8, 0x1bfe490, 144,
        25, 26, 27, 32,
        0x14ab08, 0x14dd08, 0x14d7dc,
        0x14d320, 0x14aa18, 0x14b1e8, 0x14c100, 0x14d340,
        0x14c160, 0x14d838,
        0x14b71c, 0x14ac18, 0x14dafc,
    },
    {   /* SampQOL 0.6.2 (firmware 1.3.0.12), mpcqol.so sha256 74ad241f... */
        0xc7468,
        0x15f35e0, 0x15f3688, 0x15f38fc, 0x15f3914, 0x15f8814, 0x16a22f0,
        0x1bff3cc, 0x1bfee40, 0x1bfee28, 144,
        25, 26, 27, 32,
        0x14b188, 0x14e388, 0x14de5c,
        0x14d9a0, 0x14b098, 0x14b868, 0x14c780, 0x14d9c0,
        0x14c7e0, 0x14deb8,
        0x14bd9c, 0x14b298, 0x14e17c,
    },
    {   /* SampQOL 0.6.2 (firmware 1.4.0.7), mpcqol.so sha256 acb52167... */
        0xbc500,
        0x15b65e0, 0x15b6688, 0x15b68fc, 0x15b6914, 0x15bb614, 0x165ae90,
        0x1bbad34, 0x1bba7a8, 0x1bba790, 144,
        25, 26, 27, 32,
        0x13a1a8, 0x13d3c8, 0x13ce9c,
        0x13c9e0, 0x13a0b8, 0x13a8a8, 0x13b7c0, 0x13ca00,
        0x13b820, 0x13cef8,
        0x13addc, 0x13a2d8, 0x13d1bc,
    },
    {   /* SampQOL 0.6.3 (firmware 1.4.0.8), mpcqol.so sha256 3094bf20... */
        0xc9354,
        0x15f0760, 0x15f0808, 0x15f0a7c, 0x15f0a94, 0x15f5794, 0x169f270,
        0x1bff1b4, 0x1bfec28, 0x1bfec10, 144,
        25, 26, 27, 32,
        0x14ac1c, 0x14de1c, 0x14d8f0,
        0x14d434, 0x14ab2c, 0x14b2fc, 0x14c214, 0x14d454,
        0x14c274, 0x14d94c,
        0x14b830, 0x14ad2c, 0x14dc10,
    },
    {   /* SampQOL 0.6.3 (firmware 1.3.0.12), mpcqol.so sha256 cfb6c3bd... */
        0xc7564,
        0x15f3d60, 0x15f3e08, 0x15f407c, 0x15f4094, 0x15f8f94, 0x16a2a70,
        0x1bffb4c, 0x1bff5c0, 0x1bff5a8, 144,
        25, 26, 27, 32,
        0x14b29c, 0x14e49c, 0x14df70,
        0x14dab4, 0x14b1ac, 0x14b97c, 0x14c894, 0x14dad4,
        0x14c8f4, 0x14dfcc,
        0x14beb0, 0x14b3ac, 0x14e290,
    },
    {   /* SampQOL 0.6.3 (firmware 1.4.0.7), mpcqol.so sha256 31ab40b5... */
        0xbc524,
        0x15b6620, 0x15b66c8, 0x15b693c, 0x15b6954, 0x15bb654, 0x165aed0,
        0x1bbad74, 0x1bba7e8, 0x1bba7d0, 144,
        25, 26, 27, 32,
        0x13a1e4, 0x13d404, 0x13ced8,
        0x13ca1c, 0x13a0f4, 0x13a8e4, 0x13b7fc, 0x13ca3c,
        0x13b85c, 0x13cf34,
        0x13ae18, 0x13a314, 0x13d1f8,
    },
};

static inline int qol_is_mpcqol(const char *path)
{
    const char *name = path ? strrchr(path, '/') : NULL;
    return path && !strcmp(name ? name + 1 : path, "mpcqol.so");
}

static inline int qol_find_image(struct dl_phdr_info *image, size_t size, void *found)
{
    (void)size;
    if (!qol_is_mpcqol(image->dlpi_name)) return 0;
    *(struct dl_phdr_info *)found = *image;
    return 1;
}

/* The map for the loaded mpcqol.so, or NULL. *base gets its load address. */
static inline const struct qol_map *qol_map(uintptr_t *base)
{
    static const struct qol_map *map;
    static uintptr_t at;
    static int done;
    if (!__atomic_load_n(&done, __ATOMIC_ACQUIRE)) {
        struct dl_phdr_info image;
        memset(&image, 0, sizeof image);
        void *lib = dl_iterate_phdr(qol_find_image, &image)
            ? dlopen(image.dlpi_name, RTLD_LAZY | RTLD_NOLOAD) : NULL;
        /* mpcqol.so's own overlay_update: the kit interposes the name, so RTLD_DEFAULT would find ours */
        void *ov = lib ? dlsym(lib, "overlay_update") : NULL;
        for (unsigned i = 0; ov && i < sizeof qol_maps / sizeof *qol_maps; ++i)
            if ((uintptr_t)ov - (uintptr_t)image.dlpi_addr == qol_maps[i].overlay_update) {
                at = (uintptr_t)image.dlpi_addr;
                map = &qol_maps[i];
            }
        if (lib) dlclose(lib);
        __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
    }
    if (base) *base = at;
    return map;
}

/* 1 when fn (an RTLD_NEXT lookup) lands in mpcqol.so loaded at base, not in another interposer. */
static inline int qol_owns(const void *fn, uintptr_t base)
{
    Dl_info info;
    return fn && base && dladdr(fn, &info) && (uintptr_t)info.dli_fbase == base;
}

#endif
