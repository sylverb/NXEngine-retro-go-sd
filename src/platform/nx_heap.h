/* nx_heap — the core's own malloc/free; see nx_heap.c. */
#ifndef NX_HEAP_H
#define NX_HEAP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t heap_size;       /* bytes the core heap has */
    uint32_t used;            /* bytes in use now (headers included) */
    uint32_t peak;            /* most ever in use */
    uint32_t blocks;          /* live blocks */
    uint32_t largest_free;    /* biggest block it could hand out now */
    uint32_t fallbacks;       /* requests it could not serve (went to the firmware heap) */
    uint32_t fallback_bytes;
    uint32_t bad_frees;       /* frees of a block that was not in use */
} nx_heap_stats_t;

void nx_heap_init(void *base, size_t size);
void nx_heap_add(void *base, size_t size);
void *nx_malloc(size_t n);
/* Core heap only: NULL (and a counted miss) when it cannot serve n. */
void *nx_heap_alloc_only(size_t n);
void nx_free(void *p);
void *nx_calloc(size_t count, size_t size);
void *nx_realloc(void *p, size_t n);
int nx_heap_owns(const void *p);
void nx_heap_set_raw(void *p);
int nx_heap_walk(void (*fn)(uint8_t *payload, uint32_t len, int kind, void *ctx), void *ctx);
int nx_heap_fw_live(void);
void nx_heap_note_fw_alloc(void);
void nx_heap_stats(nx_heap_stats_t *out);
void nx_heap_region(void **base, size_t *size);

#ifdef __cplusplus
}
#endif

#endif
