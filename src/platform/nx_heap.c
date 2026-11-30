/*
 * nx_heap — the core's own malloc/free (save states, phase 1).
 *
 * Until now every C malloc/realloc/free of the core (sound buffers, script
 * buffers, spritesheet wrappers, vararrays...) went through the SDK bridge to
 * the FIRMWARE's newlib heap in AHB SRAM, shared with the firmware's own
 * allocations. A save state cannot snapshot or restore that heap. This file
 * gives the core a heap of its own, inside memory the core owns (the top of
 * the LUT8 bonus pool), so that phase 2 can save and restore it whole.
 *
 * How calls get here: the SDK renames malloc/free/realloc/calloc in every core
 * object to core_malloc/... (gw_core_bridge_redefine_syms.txt); the Makefile's
 * CORE_EXTRA_REDEFINE_SYMS (nx_heap_redefine_syms.txt) then renames those to
 * nx_malloc/... Objects outside the core (the SDK bridge, newlib inside libc)
 * still use the firmware heap, untouched.
 *
 * Safety: nothing here changes the firmware. When the core heap cannot serve a
 * request (full, or not set up), the firmware heap is used exactly as before
 * and the miss is counted; free()/realloc() of a pointer that is not ours goes
 * back to the firmware. So the game behaves as it did, and the counters (see
 * nx_heap_report) say whether the core heap is big enough for phase 2.
 *
 * Allocator: first-fit over one region, blocks 8-byte aligned with an 8-byte
 * header, free list kept in address order and coalesced on free.
 */
#include "nx_heap.h"

#include <stdint.h>
#include <string.h>
#include <stdio.h>

#include "gw_firmware_abi.h"

#define NX_ALIGN      8u
#define NX_HDR        8u
#define NX_MAGIC_USED 0x4E58A55Au
#define NX_MAGIC_FREE 0x4E585AA5u
#define NX_MAGIC_RAW  0x4E58A5A5u      /* in use, and holds raw bytes: no pointers (nx_heap_set_raw) */
#define NX_MIN_SPLIT  (NX_HDR + 16u)

typedef struct nx_block {
    uint32_t size;               /* whole block, header included */
    uint32_t magic;
    struct nx_block *next;       /* free list only (lives in the payload) */
} nx_block_t;

static uint8_t *s_base;
static uint32_t s_size;
static nx_block_t *s_free;
static nx_heap_stats_t s_st;

/* A second region (nx_heap_add): the free list is kept in address order and only
 * merges blocks that touch, so two regions that are apart work as one heap. */
static int s_fw_live;              /* blocks got from the firmware heap, not yet freed */
static uint8_t *s_base2;
static uint32_t s_size2;

void nx_heap_set_raw(void *p);

static inline int ours(const void *p)
{
    const uint8_t *q = (const uint8_t *)p;
    return (s_base && q >= s_base && q < s_base + s_size)
        || (s_base2 && q >= s_base2 && q < s_base2 + s_size2);
}

void nx_heap_init(void *base, size_t size)
{
    uintptr_t a = ((uintptr_t)base + NX_ALIGN - 1u) & ~(uintptr_t)(NX_ALIGN - 1u);
    size -= (size_t)(a - (uintptr_t)base);
    size &= ~(size_t)(NX_ALIGN - 1u);
    memset(&s_st, 0, sizeof(s_st));
    s_base2 = NULL;
    s_size2 = 0;
    if (size < 1024u) {
        s_base = NULL;
        s_size = 0;
        s_free = NULL;
        return;
    }
    s_base = (uint8_t *)a;
    s_size = (uint32_t)size;
    s_free = (nx_block_t *)s_base;
    s_free->size = s_size;
    s_free->magic = NX_MAGIC_FREE;
    s_free->next = NULL;
    s_st.heap_size = s_size;
}

static void heap_free(void *p);

/* A second region for the same heap. It must not touch the first one. Once only. */
void nx_heap_add(void *base, size_t size)
{
    uintptr_t a = ((uintptr_t)base + NX_ALIGN - 1u) & ~(uintptr_t)(NX_ALIGN - 1u);
    if (!s_base || s_base2 || !base || size < 1024u)
        return;
    size -= (size_t)(a - (uintptr_t)base);
    size &= ~(size_t)(NX_ALIGN - 1u);
    if ((uint8_t *)a + size == s_base || s_base + s_size == (uint8_t *)a)
        return;                                 /* (touching the first region: not supported) */
    s_base2 = (uint8_t *)a;
    s_size2 = (uint32_t)size;
    nx_block_t *b = (nx_block_t *)s_base2;      /* enters the free list as a block being freed */
    b->size = s_size2;
    b->magic = NX_MAGIC_USED;
    s_st.used += b->size;
    s_st.blocks++;
    heap_free((uint8_t *)b + NX_HDR);
    s_st.heap_size += s_size2;
}

static void *heap_alloc(size_t n)
{
    if (!s_base)
        return NULL;
    uint32_t need = (uint32_t)((n + NX_HDR + NX_ALIGN - 1u) & ~(size_t)(NX_ALIGN - 1u));
    if (need < NX_MIN_SPLIT)
        need = NX_MIN_SPLIT;
    nx_block_t **pp = &s_free;
    for (nx_block_t *b = s_free; b; pp = &b->next, b = b->next) {
        if (b->size < need)
            continue;
        if (b->size - need >= NX_MIN_SPLIT) {
            nx_block_t *rest = (nx_block_t *)((uint8_t *)b + need);
            rest->size = b->size - need;
            rest->magic = NX_MAGIC_FREE;
            rest->next = b->next;
            *pp = rest;
            b->size = need;
        } else {
            *pp = b->next;
        }
        b->magic = NX_MAGIC_USED;
        s_st.used += b->size;
        if (s_st.used > s_st.peak)
            s_st.peak = s_st.used;
        s_st.blocks++;
        return (uint8_t *)b + NX_HDR;
    }
    return NULL;
}

static void heap_free(void *p)
{
    nx_block_t *b = (nx_block_t *)((uint8_t *)p - NX_HDR);
    if (b->magic != NX_MAGIC_USED && b->magic != NX_MAGIC_RAW) {   /* double free / corruption: leave it */
        s_st.bad_frees++;
        return;
    }
    s_st.used -= b->size;
    s_st.blocks--;
    b->magic = NX_MAGIC_FREE;
    /* insert in address order, then merge with the neighbours */
    nx_block_t *prev = NULL, *cur = s_free;
    while (cur && cur < b) {
        prev = cur;
        cur = cur->next;
    }
    b->next = cur;
    if (prev)
        prev->next = b;
    else
        s_free = b;
    if (cur && (uint8_t *)b + b->size == (uint8_t *)cur) {
        b->size += cur->size;
        b->next = cur->next;
    }
    if (prev && (uint8_t *)prev + prev->size == (uint8_t *)b) {
        prev->size += b->size;
        prev->next = b->next;
    }
}

static size_t usable(const void *p)
{
    const nx_block_t *b = (const nx_block_t *)((const uint8_t *)p - NX_HDR);
    return b->size - NX_HDR;
}

void *nx_heap_alloc_only(size_t n)
{
    void *p = heap_alloc(n ? n : 1);
    if (!p) {
        s_st.fallbacks++;
        s_st.fallback_bytes += n;
    }
    return p;
}

void *nx_malloc(size_t n)
{
    void *p = heap_alloc(n ? n : 1);
    if (p)
        return p;
    /* Not ours to serve: the firmware heap, exactly as before (counted). */
    s_st.fallbacks++;
    s_st.fallback_bytes += n;
    void *q = gw_firmware_abi()->malloc(n);
    if (q)
        s_fw_live++;
    return q;
}

void nx_free(void *p)
{
    if (!p)
        return;
    if (ours(p))
        heap_free(p);
    else {
        if (s_fw_live > 0)
            s_fw_live--;
        gw_firmware_abi()->free(p);
    }
}

void *nx_calloc(size_t count, size_t size)
{
    size_t n = count * size;
    if (size && n / size != count)
        return NULL;
    void *p = nx_malloc(n);
    if (p)
        memset(p, 0, n);
    return p;
}

void *nx_realloc(void *p, size_t n)
{
    if (!p)
        return nx_malloc(n);
    if (n == 0) {
        nx_free(p);
        return NULL;
    }
    if (!ours(p))
        return gw_firmware_abi()->realloc(p, n);   /* a firmware block stays there */
    size_t have = usable(p);
    if (n <= have)
        return p;
    void *q = nx_malloc(n);
    if (!q)
        return NULL;
    memcpy(q, p, have);
    if (((const nx_block_t *)((const uint8_t *)p - NX_HDR))->magic == NX_MAGIC_RAW)
        nx_heap_set_raw(q);
    heap_free(p);
    return q;
}

/* Blocks the game holds in the firmware heap (a save state cannot cover them). */
int nx_heap_fw_live(void) { return s_fw_live; }
void nx_heap_note_fw_alloc(void) { s_fw_live++; }

/* This block holds raw bytes (pixels, samples, text), never pointers. Save states use it when
 * they have to adjust pointers (gw_state.c); the mark goes away with the block. */
void nx_heap_set_raw(void *p)
{
    if (!p || !ours(p))
        return;
    nx_block_t *b = (nx_block_t *)((uint8_t *)p - NX_HDR);
    if (b->magic == NX_MAGIC_USED)
        b->magic = NX_MAGIC_RAW;
}

/* Every block of the first region, in address order. kind: 0 free, 1 in use, 2 in use and raw.
 * Returns 0 if the chain of blocks does not add up (a damaged heap). */
int nx_heap_walk(void (*fn)(uint8_t *payload, uint32_t len, int kind, void *ctx), void *ctx)
{
    uint32_t off = 0;
    while (s_base && off < s_size) {
        nx_block_t *b = (nx_block_t *)(s_base + off);
        int kind;
        if (b->magic == NX_MAGIC_FREE) kind = 0;
        else if (b->magic == NX_MAGIC_USED) kind = 1;
        else if (b->magic == NX_MAGIC_RAW) kind = 2;
        else return 0;
        if (b->size < NX_HDR || (b->size & (NX_ALIGN - 1u)) || b->size > s_size - off)
            return 0;
        fn((uint8_t *)b + NX_HDR, b->size - NX_HDR, kind, ctx);
        off += b->size;
    }
    return 1;
}

int nx_heap_owns(const void *p)
{
    return ours(p);
}

void nx_heap_stats(nx_heap_stats_t *out)
{
    *out = s_st;
    out->largest_free = 0;
    for (nx_block_t *b = s_free; b; b = b->next)
        if (b->size - NX_HDR > out->largest_free)
            out->largest_free = b->size - NX_HDR;
}

void nx_heap_region(void **base, size_t *size)
{
    *base = s_base;
    *size = s_size;
}
