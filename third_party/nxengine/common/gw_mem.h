/*
 * G&W memory helpers for NXEngine.
 *
 * Two worlds:
 *   gw_alloc / gw_calloc     — bump pools (RAM_EMU → bonus → DTCM). No free.
 *                              Session data + Object/Caret freelist backing.
 *   gw_alloc_ahb / gw_free   — freeable: the core heap (nx_heap), else AHB newlib.
 *                              Spritesheet / tileset / backdrop wrappers only.
 *
 * Never put gameplay Objects on AHB (~90 KiB); never expect bump to reclaim.
 */
#ifndef NXENGINE_GW_MEM_H
#define NXENGINE_GW_MEM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void gw_mem_init(void);
void gw_mem_log(const char *tag);
void gw_mem_report(const char *tag, int stage);

int gw_is_ahb(const void *p);
void gw_free_ahb(void *p);

/* Bump only — never touches AHB. */
void *gw_alloc(size_t n);
void *gw_calloc(size_t count, size_t size);

/* AHB newlib only — freeable. */
void *gw_alloc_ahb(size_t n);
void *gw_calloc_ahb(size_t count, size_t size);

void *gw_grow(void *old, size_t old_bytes, size_t new_bytes);

/* The regions gw_mem hands out, for the save states (gw_state.c). */
typedef struct {
	uint8_t *bonus_base, *bonus_top, *bonus_limit;   /* bump part of the LUT8 bonus pool */
	uint8_t *heap1, *heap2;                          /* the core heap's two regions */
	size_t heap1_size, heap2_size;
} gw_mem_regions_t;
void gw_mem_regions(gw_mem_regions_t *r);

#ifdef __cplusplus
}
#endif

#endif /* NXENGINE_GW_MEM_H */
