/* Host test of the pure logic: cc -I../src test_logic.c ../src/front_logic.c && ./a.out */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "front_logic.h"

static int A, B, C, D;

/* the game's default sort: descending key (larger = farther = drawn first) */
static int cmp_desc(const void* x, const void* y)
{
    double a = ((const LayerItem*)x)->key, b = ((const LayerItem*)y)->key;
    return (a < b) - (a > b);
}

static const void* drawn_last(LayerItem* it, unsigned n, int mode)
{
    qsort(it, n, sizeof(*it), cmp_desc);
    return mode == 0 ? it[n - 1].renderable : it[0].renderable;
}

static int owned_ab(const void* r, void* ctx) { (void)ctx; return r == &A || r == &B; }

int main(void)
{
    LayerItem it[4] = {
        { &A, 0, 8.0, 0, 0 },   /* far back: normally drawn first, under everything */
        { &B, 0, 5.5, 0, 0 },
        { &C, 0, 3.0, 0, 0 },   /* nearest: normally drawn last, on top */
        { &D, 0, 6.0, 0, 0 },
    };
    LayerItem one[1] = { { &A, 0, 2.0, 0, 0 } };
    int offs[6] = { 0x40, 0x40, -1, 0x58, 0x40, -1 };
    int votes = 0;

    assert(ctf_find(it, 4, &C) == 2);
    assert(ctf_find(it, 4, &votes) == -1);

    /* mode 0: target gets a key below every other one and ends up drawn last */
    assert(ctf_bring_to_front(it, 4, 0, &A) == 1);
    assert(it[0].key == 2.0);
    assert(drawn_last(it, 4, 0) == &A);

    /* idempotent: a second call keeps it in front */
    assert(ctf_bring_to_front(it, 4, 0, &A) == 1);
    assert(drawn_last(it, 4, 0) == &A);

    /* mode 1 (reverse draw): largest key is drawn last */
    assert(ctf_bring_to_front(it, 4, 1, &C) == 1);
    assert(drawn_last(it, 4, 1) == &C);

    /* other modes, a missing target or a lone item are left alone */
    assert(ctf_bring_to_front(it, 4, 3, &A) == 0);
    assert(ctf_bring_to_front(it, 4, 0, &votes) == 0);
    assert(ctf_bring_to_front(one, 1, 0, &A) == 0 && one[0].key == 2.0);

    /* picking */
    {
        const void* hl[3] = { &C, &B, &B };
        const void* none[1] = { 0 };
        /* requireOwned skips C (not a cat) and takes B */
        assert(ctf_pick_target(hl, 3, owned_ab, 0, 1, 0, 1, 2) == &B);
        /* without the requirement the first highlighted wins */
        assert(ctf_pick_target(hl, 3, owned_ab, 0, 0, 0, 1, 2) == &C);
        /* sticky keeps the last cat when nothing is highlighted, non-sticky drops it */
        assert(ctf_pick_target(none, 0, owned_ab, 0, 1, &A, 1, 2) == &A);
        assert(ctf_pick_target(none, 0, owned_ab, 0, 1, &A, 0, 2) == 0);
    }
    {
        /* too many highlighted cats at once (e.g. shadows drawn flat) = ambiguous: keep previous */
        const void* many[2] = { &A, &B };
        assert(ctf_pick_target(many, 2, owned_ab, 0, 1, &C, 1, 1) == &C);
        assert(ctf_pick_target(many, 2, owned_ab, 0, 1, &C, 0, 1) == 0);
    }

    assert(ctf_majority_offset(offs, 6, &votes) == 0x40 && votes == 3);
    {
        int neg[2] = { -1, -1 };
        assert(ctf_majority_offset(neg, 2, &votes) == -1 && votes == 0);
    }

    puts("all logic tests passed");
    return 0;
}
