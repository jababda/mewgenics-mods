#include "front_logic.h"
#include <stddef.h>

int ctf_find(const LayerItem* items, uint32_t count, const void* target)
{
    uint32_t i;
    if (!items || !target) return -1;
    for (i = 0; i < count; ++i)
        if (items[i].renderable == target) return (int)i;
    return -1;
}

int ctf_bring_to_front(LayerItem* items, uint32_t count, int32_t mode, const void* target)
{
    uint32_t i;
    int idx, haveOther = 0;
    double extreme = 0.0;

    if (mode != 0 && mode != 1) return 0;
    idx = ctf_find(items, count, target);
    if (idx < 0) return 0;

    for (i = 0; i < count; ++i) {
        double k;
        if (items[i].renderable == target) continue;
        k = items[i].key;
        if (k != k) continue; /* NaN */
        if (!haveOther) { extreme = k; haveOther = 1; }
        else if (mode == 0 ? (k < extreme) : (k > extreme)) extreme = k;
    }
    if (!haveOther) return 0;

    /* one whole step past the extreme; every item a target owns (it may appear twice) gets it */
    for (i = 0; i < count; ++i)
        if (items[i].renderable == target)
            items[i].key = (mode == 0) ? extreme - 1.0 : extreme + 1.0;
    return 1;
}

const void* ctf_pick_target(const void* const* highlighted, int nh,
                            ctf_owned_fn owned, void* ctx, int requireOwned,
                            const void* previous, int sticky, int maxHighlighted)
{
    const void* pick = NULL;
    int i, candidates = 0;

    for (i = 0; i < nh; ++i) {
        const void* r = highlighted[i];
        int j, dup = 0;
        if (!r) continue;
        for (j = 0; j < i; ++j) if (highlighted[j] == r) { dup = 1; break; }
        if (dup) continue;
        if (requireOwned && (!owned || !owned(r, ctx))) continue;
        if (!pick) pick = r;
        ++candidates;
    }

    if (candidates > maxHighlighted) return sticky ? previous : NULL;
    if (pick) return pick;
    return sticky ? previous : NULL;
}

int ctf_majority_offset(const int* offsets, int n, int* votes)
{
    int i, j, best = -1, bestVotes = 0;
    for (i = 0; i < n; ++i) {
        int c = 0;
        if (offsets[i] < 0) continue;
        for (j = 0; j < n; ++j) if (offsets[j] == offsets[i]) ++c;
        if (c > bestVotes || (c == bestVotes && offsets[i] < best)) { best = offsets[i]; bestVotes = c; }
    }
    if (votes) *votes = bestVotes;
    return best;
}
