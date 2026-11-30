#include "gw_mem.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "gw_lcd.h"
#include "gw_malloc.h"
#include "nx_heap.h"
#include "gw_state.h"
#include "gw_firmware_abi.h"
#include "gw_nx_config.h"

/* The core's own heap (save states, phase 1): taken from the top of the LUT8
 * bonus pool, which the bump allocator only reaches once RAM_EMU is full.
 * malloc/free of the core land there (see nx_heap.c); what does not fit
 * still goes to the firmware's AHB heap, as before, and is counted. */
/* 16 KiB: the first console report showed a peak of 12.4 KiB in use, and the
 * 64 KiB tried first left the bump pools without room (all three ran out). */
/* One region, in the bonus pool: its address is the same in every session, which a save
 * state needs. (A second region asked of the firmware heap landed at a different address
 * when the game was started with "Resume", and every state was refused.) */
#define NX_HEAP_SIZE (36u * 1024u)
#define NX_HEAP_AHB_SIZE (12u * 1024u)
static void *s_heap2;

static uint8_t *s_bonus;
static uint8_t *s_bonus_base;
static uint8_t *s_heap1;
static size_t s_heap1_size, s_heap2_size;
static size_t s_bonus_left;
static size_t s_bonus_total;
static unsigned s_bump_fails;           /* gw_alloc() calls that found no room */
static size_t s_bump_fail_bytes;
static size_t s_bump_fail_first;        /* size of the first one */
static unsigned s_bump_fail_report;     /* report number current when it happened */
static unsigned s_reports;

#define HIST_N 40
#define FAIL_N 8
static struct { uint32_t size, lr, report; } s_fail[FAIL_N];
/* Who takes bump memory once the game is running (from the 3rd report on): size, caller, count. */
#define WHO_N 48
static struct { uint32_t size, lr, count; } s_who[WHO_N];
static uint32_t s_who_other_count, s_who_other_bytes;

static void who_note(size_t n, uint32_t lr)
{
	if (s_reports < 3)
		return;
	for (int i = 0; i < WHO_N; i++) {
		if (s_who[i].count && s_who[i].size == n && s_who[i].lr == lr) { s_who[i].count++; return; }
		if (!s_who[i].count) { s_who[i].size = (uint32_t)n; s_who[i].lr = lr; s_who[i].count = 1; return; }
	}
	s_who_other_count++;
	s_who_other_bytes += (uint32_t)n;
}
static struct { int16_t stage; uint16_t dtc; uint32_t ram, bonus, ahb; uint16_t heap; } s_hist[HIST_N];

void gw_mem_init(void)
{
	s_bonus = NULL;
	s_bonus_left = 0;
	s_bonus_total = 0;
	if (lcd_get_mode() == LCD_MODE_LUT8) {
		lcd_get_bonus_pool(&s_bonus, &s_bonus_left);
		s_bonus_total = s_bonus_left;
		s_bonus_base = s_bonus;
	}
	if (s_bonus && s_bonus_left >= NX_HEAP_SIZE + 16u * 1024u) {
		s_bonus_left -= NX_HEAP_SIZE;
		nx_heap_init(s_bonus + s_bonus_left, NX_HEAP_SIZE);
		s_heap1 = s_bonus + s_bonus_left;
		s_heap1_size = NX_HEAP_SIZE;
	} else {
		nx_heap_init(NULL, 0);          /* (no bonus pool: firmware heap only) */
	}
}

/* Test builds (make MEMLOG=1). Memory report: rewritten on every stage load to
 * /data/homebrew/cavestory_mem.txt, with the peaks of the whole session. */
void gw_mem_report(const char *tag, int stage)
{
#ifndef NX_MEMLOG       /* (test builds only: make MEMLOG=1) */
	(void)tag;
	(void)stage;
	return;
#endif
	static uint32_t min_ram = 0xffffffffu, min_bonus = 0xffffffffu, min_ahb = 0xffffffffu;
	nx_heap_stats_t st;
	nx_heap_stats(&st);
	uint32_t ram = (uint32_t)ram_get_free_size(), ahb = (uint32_t)ahb_get_free_size();
	if (ram < min_ram) min_ram = ram;
	if ((uint32_t)s_bonus_left < min_bonus) min_bonus = (uint32_t)s_bonus_left;
	if (ahb < min_ahb) min_ahb = ahb;
	s_reports++;
	unsigned reports = s_reports;
	{
		unsigned i = (reports - 1) % HIST_N;
		s_hist[i].stage = (int16_t)stage;
		s_hist[i].ram = ram; s_hist[i].bonus = (uint32_t)s_bonus_left; s_hist[i].ahb = ahb;
		s_hist[i].dtc = (uint16_t)(dtc_get_free_size() > 65535u ? 65535u : dtc_get_free_size());
		s_hist[i].heap = (uint16_t)st.used;
	}

	FILE *f = fopen(GW_NX_SAVE_DIR "/cavestory_mem.txt", "w");
	if (!f)
		return;
	fprintf(f, "Cave Story memory report (save states, phase 1)\n");
	fprintf(f, "last: %s, stage %d (report %u)\n\n", tag ? tag : "?", stage, reports);
	fprintf(f, "core heap: %u bytes (second region at %08x)\n", (unsigned)st.heap_size, (unsigned)(uintptr_t)s_heap2);
	fprintf(f, "  in use now %u, peak %u, largest free block %u, live blocks %u\n",
	        (unsigned)st.used, (unsigned)st.peak, (unsigned)st.largest_free, (unsigned)st.blocks);
	fprintf(f, "  did not fit (went to firmware heap): %u requests, %u bytes\n",
	        (unsigned)st.fallbacks, (unsigned)st.fallback_bytes);
	fprintf(f, "  bad frees: %u\n", (unsigned)st.bad_frees);
	{
		const char *off = gw_state_off_reason();
		fprintf(f, "  blocks alive in the firmware heap: %d\n", nx_heap_fw_live());
		fprintf(f, "save states: %s%s\n\n", off ? "off: " : "on", off ? off : "");
	}
	fprintf(f, "free now / lowest this session:\n");
	fprintf(f, "  RAM_EMU %u / %u\n", (unsigned)ram, (unsigned)min_ram);
	fprintf(f, "  bonus   %u / %u (of %u, heap taken out)\n",
	        (unsigned)s_bonus_left, (unsigned)min_bonus, (unsigned)s_bonus_total);
	fprintf(f, "  DTCM    %u\n", (unsigned)dtc_get_free_size());
	fprintf(f, "  AHB     %u / %u\n", (unsigned)ahb, (unsigned)min_ahb);
	fprintf(f, "  ITCM    %u\n", (unsigned)itc_get_free_size());
	fprintf(f, "\nbump requests with no room: %u, %u bytes (first: %u bytes, after report %u)\n",
	        s_bump_fails, (unsigned)s_bump_fail_bytes, (unsigned)s_bump_fail_first, s_bump_fail_report);
	for (unsigned i = 0; i < s_bump_fails && i < FAIL_N; i++)
		fprintf(f, "  %u bytes, caller %08x, after report %u\n",
		        (unsigned)s_fail[i].size, (unsigned)s_fail[i].lr, (unsigned)s_fail[i].report);
	fprintf(f, "\nhistory (report: stage, free RAM_EMU / bonus / DTCM / AHB, heap in use):\n");
	{
		unsigned first = reports > HIST_N ? reports - HIST_N : 0;
		for (unsigned r = first; r < reports; r++) {
			unsigned i = r % HIST_N;
			fprintf(f, "  %u: stage %d, %u / %u / %u / %u, %u\n", r + 1, (int)s_hist[i].stage,
			        (unsigned)s_hist[i].ram, (unsigned)s_hist[i].bonus, (unsigned)s_hist[i].dtc,
			        (unsigned)s_hist[i].ahb, (unsigned)s_hist[i].heap);
		}
	}
	fprintf(f, "\nbump memory taken while playing (bytes x times, caller):\n");
	for (int i = 0; i < WHO_N && s_who[i].count; i++)
		fprintf(f, "  %u x %u, %08x\n", (unsigned)s_who[i].size, (unsigned)s_who[i].count, (unsigned)s_who[i].lr);
	if (s_who_other_count)
		fprintf(f, "  others: %u requests, %u bytes\n", (unsigned)s_who_other_count, (unsigned)s_who_other_bytes);
	fclose(f);
}

void gw_mem_regions(gw_mem_regions_t *r)
{
	r->bonus_base = s_bonus_base;
	r->bonus_top = s_bonus;
	r->bonus_limit = s_bonus_base ? s_bonus + s_bonus_left : NULL;
	r->heap1 = s_heap1;
	r->heap1_size = s_heap1_size;
	r->heap2 = (uint8_t *)s_heap2;
	r->heap2_size = s_heap2_size;
}

void gw_mem_log(const char *tag)
{
	printf("NXEngine: mem[%s] ram=%u ahb=%u dtc=%u itc=%u bonus=%u/%u\n",
	       tag ? tag : "?",
	       (unsigned)ram_get_free_size(),
	       (unsigned)ahb_get_free_size(),
	       (unsigned)dtc_get_free_size(),
	       (unsigned)itc_get_free_size(),
	       (unsigned)s_bonus_left,
	       (unsigned)s_bonus_total);
}

/* "Freeable": the firmware's AHB heap, or the core heap (nx_heap). */
int gw_is_ahb(const void *p)
{
	uintptr_t a = (uintptr_t)p;
	return (a >= 0x30000000u && a < 0x30020000u) || nx_heap_owns(p);
}

void gw_free_ahb(void *p)
{
	if (p && gw_is_ahb(p))
		free(p);
}

static void *bonus_malloc(size_t n)
{
	n = (n + 7u) & ~7u;
	if (!s_bonus || n == 0 || n > s_bonus_left)
		return NULL;
	void *p = s_bonus;
	s_bonus += n;
	s_bonus_left -= n;
	return p;
}

static void *gw_alloc_from(size_t n, uint32_t lr);

/* Test builds (make MEMLOG=1): who called operator new, for the memory report. The SDK's
 * operator new (sdk/src/gw_core_cxx_support.cpp, not to be touched: an sdk sync overwrites
 * it) reaches gw_alloc() through heap_alloc_mem(), so the caller seen there would always be
 * the SDK's. The Makefile wraps the two operators at link time instead (--wrap=_Znwj,
 * --wrap=_Znaj) and these note the real caller on the way in. Other builds do not wrap, and
 * new goes straight to the SDK's. */
#ifdef NX_MEMLOG
static uint32_t s_new_lr;
void *__real__Znwj(size_t n);
void *__real__Znaj(size_t n);
void *__wrap__Znwj(size_t n)
{
	s_new_lr = (uint32_t)(uintptr_t)__builtin_return_address(0);
	return __real__Znwj(n);
}
void *__wrap__Znaj(size_t n)
{
	s_new_lr = (uint32_t)(uintptr_t)__builtin_return_address(0);
	return __real__Znaj(n);
}
#endif

void *gw_alloc(size_t n)
{
	uint32_t lr = (uint32_t)(uintptr_t)__builtin_return_address(0);
#ifdef NX_MEMLOG
	if (s_new_lr) {
		lr = s_new_lr;
		s_new_lr = 0;
	}
#endif
	return gw_alloc_from(n, lr);
}

static void *gw_alloc_from(size_t n, uint32_t lr)
{
	/* Bump pools only — keep AHB free for FlushSheets metadata. */
	void *p = ram_malloc(n);
	if (!p)
		p = bonus_malloc(n);
	if (!p)
		p = dtc_malloc(n);
	if (!p) {
		if (!s_bump_fails) {
			s_bump_fail_first = n;
			s_bump_fail_report = s_reports;
		}
		if (s_bump_fails < FAIL_N) {
			s_fail[s_bump_fails].size = (uint32_t)n;
			s_fail[s_bump_fails].lr = lr;
			s_fail[s_bump_fails].report = s_reports;
		}
		s_bump_fails++;
		s_bump_fail_bytes += n;
	} else {
		who_note(n, lr);
	}
	return p;
}

void *gw_calloc(size_t count, size_t size)
{
	size_t n = count * size;
	void *p = gw_alloc_from(n ? n : 1, (uint32_t)(uintptr_t)__builtin_return_address(0));
	if (p)
		memset(p, 0, n);
	return p;
}

void *gw_alloc_ahb(size_t n)
{
	if (n == 0)
		n = 1;
	void *p = nx_heap_alloc_only(n);
	if (p)
		return p;
	/* Did not fit in the core heap: the firmware heap, with the same margin as before. */
	if (ahb_get_free_size() < (n + 256u))
		return NULL;
	void *q = gw_firmware_abi()->malloc(n);
	if (q)
		nx_heap_note_fw_alloc();
	return q;
}

void *gw_calloc_ahb(size_t count, size_t size)
{
	size_t n = count * size;
	void *p = gw_alloc_ahb(n ? n : 1);
	if (p)
		memset(p, 0, n);
	return p;
}

void *gw_grow(void *old, size_t old_bytes, size_t new_bytes)
{
	if (old && gw_is_ahb(old)) {
		void *p = realloc(old, new_bytes);
		if (p)
			return p;
		/* Fresh AHB block — never migrate script buffers onto bump. */
		p = gw_alloc_ahb(new_bytes);
		if (!p)
			return NULL;
		if (old_bytes > 0)
			memcpy(p, old, old_bytes < new_bytes ? old_bytes : new_bytes);
		free(old);
		return p;
	}

	/* Bump-backed grow: old block is stranded (no free on bump). */
	void *p = gw_alloc_from(new_bytes, (uint32_t)(uintptr_t)__builtin_return_address(0));
	if (!p)
		return NULL;
	if (old && old_bytes > 0)
		memcpy(p, old, old_bytes < new_bytes ? old_bytes : new_bytes);
	return p;
}
