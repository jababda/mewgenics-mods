#ifndef CAT_TO_FRONT_LOGIC_H
#define CAT_TO_FRONT_LOGIC_H

/* Pure logic, no Windows and no game memory: compiled into the mod and into test/test_logic.c. */

#include <stdint.h>

typedef struct LayerItem {
    void*    renderable;
    void*    position;
    double   key;
    uint32_t flags;
    uint32_t pad;
} LayerItem;

/* Give `target` the key that makes the layer's sort draw it last (on top).
 * The default sort is descending by key. mode 0 draws in that order, so the smallest key is drawn last;
 * mode 1 draws in reverse, so the largest is drawn last. Other modes are left alone.
 * Returns 1 if a key was changed, 0 if the target is absent, alone, or the mode is not 0/1. */
int ctf_bring_to_front(LayerItem* items, uint32_t count, int32_t mode, const void* target);

/* Index of `target` in items, or -1. */
int ctf_find(const LayerItem* items, uint32_t count, const void* target);

/* Choose this frame's target.
 *  highlighted/nh : renderables seen in outline-mask layers recently
 *  owned(r)       : 1 if r is known to belong to a house cat (NULL = no check)
 *  requireOwned   : ignore highlighted things that are not known cats
 *  previous       : last frame's target (sticky), or NULL
 *  sticky         : keep `previous` when nothing is highlighted
 * Ambiguous (more than maxHighlighted owned candidates) returns `previous` if sticky, else NULL. */
typedef int (*ctf_owned_fn)(const void* renderable, void* ctx);
const void* ctf_pick_target(const void* const* highlighted, int nh,
                            ctf_owned_fn owned, void* ctx, int requireOwned,
                            const void* previous, int sticky, int maxHighlighted);

/* Most frequent value among offsets[0..n), ignoring negatives; *votes gets its count. -1 if none. */
int ctf_majority_offset(const int* offsets, int n, int* votes);

#endif
