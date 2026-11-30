/* gw_state — Retro-Go save states as a copy of the game's memory; see gw_state.c. */
#ifndef GW_STATE_H
#define GW_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void gw_state_mark_dtc(void);                         /* right after dtc_init() */
void gw_state_set_pack(const uint8_t *base, uint32_t size);
void gw_state_note_pack(const char *path);              /* test builds: logged */
void gw_state_set_boot(int load_state, int slot);     /* app_main's arguments */
void gw_state_disable(const char *why);               /* this session cannot save or load */
const char *gw_state_off_reason(void);                /* NULL: states are available */
void gw_state_in_loop(int on);                        /* the game loop is running (main.cpp) */
int gw_state_loop(void);

/* Raw bytes: pixels, samples, text. Call it for every buffer of that kind once it has been
 * allocated (a static array, a bump allocation or a heap block; anything else is ignored).
 * When the pack sits at another flash address than when a state was saved, every pointer into
 * it is adjusted on load by looking for values in the pack's old range; raw bytes can look
 * like such a value by chance, so they are skipped. Never mark memory that holds pointers. */
void gw_state_raw(const void *p, size_t n);
void gw_state_raw_init(void);                         /* once, after gw_mem_init() */

bool gw_state_save(const char *path);
bool gw_state_load(const char *path);

/* >= 0 once, when the game loop is up: the slot app_main was asked to resume. */
int gw_state_take_boot_slot(void);
/* true once after a state went in; *ticks: SDL_GetTicks() when it was saved. */
bool gw_state_take_loaded(uint32_t *ticks);

#ifdef __cplusplus
}
#endif

#endif
