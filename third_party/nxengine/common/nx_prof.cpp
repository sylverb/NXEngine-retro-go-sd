#include "nx_prof.h"

#ifdef NX_PROF

#include <stdio.h>
#include <string.h>
#include <SDL/SDL.h>

static uint32_t s_counts[NX_PROF_COUNT];
static uint32_t s_frames;
static uint32_t s_last_dump_ms;
static int s_announced;

static unsigned pct(uint32_t num, uint32_t den)
{
	if (!den)
		return 0;
	return (unsigned)((num * 100u + den / 2u) / den);
}

void nx_prof_add(int id, uint32_t n)
{
	if ((unsigned)id < (unsigned)NX_PROF_COUNT)
		s_counts[id] += n;
}

void nx_prof_reset(void)
{
	memset(s_counts, 0, sizeof(s_counts));
	s_frames = 0;
}

void nx_prof_frame(void)
{
	if (!s_announced) {
		s_announced = 1;
		/* Confirms -DNX_PROF reached the binary (UART). */
		puts("nx_prof: enabled");
	}

	s_frames++;
	uint32_t now = SDL_GetTicks();
	if (s_last_dump_ms == 0)
		s_last_dump_ms = now;
	if ((now - s_last_dump_ms) < 1000u)
		return;
	s_last_dump_ms = now;

	uint32_t cells = s_counts[NX_PROF_MAP_CELLS];
	uint32_t t0 = s_counts[NX_PROF_MAP_TILE0_SKIP];
	uint32_t layer = s_counts[NX_PROF_MAP_LAYER_SKIP];
	uint32_t draw = s_counts[NX_PROF_MAP_DRAW_TILE];
	uint32_t remap_px = s_counts[NX_PROF_REMAP_PX_TOTAL];
	uint32_t remap_skip = s_counts[NX_PROF_REMAP_PX_SKIP_KEY];

	/* Integer-only: newlib-nano often drops %f and can mute the whole line. */
	char line[256];
	snprintf(line, sizeof(line),
		 "nx_prof: %ufps map cells=%u tile0=%u%% layer_skip=%u draw=%u",
		 (unsigned)s_frames, (unsigned)cells, pct(t0, cells),
		 (unsigned)layer, (unsigned)draw);
	puts(line);

	snprintf(line, sizeof(line),
		 "  tile draw=%u blit16=%u patch=%u fallback=%u",
		 (unsigned)s_counts[NX_PROF_TILE_DRAW],
		 (unsigned)s_counts[NX_PROF_TILE_BLIT16],
		 (unsigned)s_counts[NX_PROF_TILE_BLIT16_PATCH],
		 (unsigned)s_counts[NX_PROF_TILE_DRAW_FALLBACK]);
	puts(line);

	snprintf(line, sizeof(line),
		 "  remap calls=%u opaq=%u ckey0=%u slow=%u skip_px=%u%%",
		 (unsigned)s_counts[NX_PROF_REMAP_CALLS],
		 (unsigned)s_counts[NX_PROF_REMAP_OPAQUE],
		 (unsigned)s_counts[NX_PROF_REMAP_CKEY_SRC0],
		 (unsigned)s_counts[NX_PROF_REMAP_CKEY_SLOW],
		 pct(remap_skip, remap_px));
	puts(line);

	snprintf(line, sizeof(line),
		 "  DrawSurf 16=%u other=%u off=%u org gen=%u mix=%u silent=%u",
		 (unsigned)s_counts[NX_PROF_DRAW_16x16],
		 (unsigned)s_counts[NX_PROF_DRAW_OTHER],
		 (unsigned)s_counts[NX_PROF_DRAW_OFFSCREEN],
		 (unsigned)s_counts[NX_PROF_ORG_GEN],
		 (unsigned)s_counts[NX_PROF_ORG_CHAN_MIX],
		 (unsigned)s_counts[NX_PROF_ORG_CHAN_SILENT]);
	puts(line);

	snprintf(line, sizeof(line),
		 "  blit fast w8=%u w16=%u w32=%u chunk=%u slow=%u",
		 (unsigned)s_counts[NX_PROF_BLIT_FAST_W8],
		 (unsigned)s_counts[NX_PROF_BLIT_FAST_W16],
		 (unsigned)s_counts[NX_PROF_BLIT_FAST_W32],
		 (unsigned)s_counts[NX_PROF_BLIT_FAST_CHUNK],
		 (unsigned)s_counts[NX_PROF_BLIT_SLOW]);
	puts(line);

#ifndef NXENGINE_GW
	if (s_counts[NX_PROF_TILE_BLIT16] == 0 && s_counts[NX_PROF_REMAP_CALLS] == 0)
		puts("  note: blit16/remap inactive on desktop SDL host");
#endif

	nx_prof_reset();
	s_last_dump_ms = now;
}

#endif /* NX_PROF */
