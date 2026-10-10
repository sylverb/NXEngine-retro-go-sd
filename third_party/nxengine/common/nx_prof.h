/*
 * Lightweight frame counters for host (and optional device) optimization probes.
 *
 * Enable: -DNX_PROF=1
 * Host:   make host NX_PROF=1   (default on in Makefile.nxengine_host)
 * Dump:   every ~1s to stdout as "nx_prof: ..."
 */
#ifndef NX_PROF_H
#define NX_PROF_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum nx_prof_id {
	/* map_draw */
	NX_PROF_MAP_CELLS = 0,       /* cells visited (both layers counted separately) */
	NX_PROF_MAP_TILE0_SKIP,      /* t==0 skipped (empty air) */
	NX_PROF_MAP_LAYER_SKIP,      /* wrong BG/FG layer */
	NX_PROF_MAP_DRAW_TILE,       /* proceeded to draw_tile */

	/* tileset::draw_tile */
	NX_PROF_TILE_DRAW,           /* draw_tile entered (non-zero) */
	NX_PROF_TILE_BLIT16,         /* SDL_GW_BlitTile16 (GW path) */
	NX_PROF_TILE_BLIT16_PATCH,   /* via tile_patch */
	NX_PROF_TILE_DRAW_FALLBACK,  /* DrawSurface / desktop SDL path */

	/* sdl_gw blit8_remap_rows */
	NX_PROF_REMAP_CALLS,         /* remap blit invocations */
	NX_PROF_REMAP_OPAQUE,        /* no colorkey */
	NX_PROF_REMAP_CKEY_SRC0,     /* fast path: skip src==0 before remap */
	NX_PROF_REMAP_CKEY_SLOW,     /* generic remap+key compare */
	NX_PROF_REMAP_PX_TOTAL,      /* pixels covered by remap blits */
	NX_PROF_REMAP_PX_SKIP_KEY,   /* transparent pixels skipped (src0 path) */

	/* general DrawSurface (desktop + non-tile GW) */
	NX_PROF_DRAW_16x16,          /* DrawSurface wd=ht=16 */
	NX_PROF_DRAW_OTHER,          /* other sizes */
	NX_PROF_DRAW_OFFSCREEN,      /* culled before blit (GW) */

	/* blit8_remap path taken (after clip) */
	NX_PROF_BLIT_FAST_W8,        /* exact w==8 ckey0/opaque unroll */
	NX_PROF_BLIT_FAST_W16,       /* exact w==16 */
	NX_PROF_BLIT_FAST_W32,       /* exact w==32 */
	NX_PROF_BLIT_FAST_CHUNK,     /* w>16 stripped into 16-wide (+rem) */
	NX_PROF_BLIT_SLOW,           /* RLE / odd width leftover */

	/* ORG */
	NX_PROF_ORG_GEN,             /* generate_music calls */
	NX_PROF_ORG_CHAN_MIX,        /* channel mix passes */
	NX_PROF_ORG_CHAN_SILENT,     /* channels that were all-zero after synth */

	NX_PROF_COUNT
};

#ifdef NX_PROF
void nx_prof_add(int id, uint32_t n);
void nx_prof_frame(void); /* call once per presented frame; dumps ~1 Hz */
void nx_prof_reset(void);
#else
static inline void nx_prof_add(int id, uint32_t n) { (void)id; (void)n; }
static inline void nx_prof_frame(void) {}
static inline void nx_prof_reset(void) {}
#endif

#ifdef __cplusplus
}
#endif

#endif /* NX_PROF_H */
