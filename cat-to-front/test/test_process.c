/*
 * Runs the real hook code (src/main.c) against a fake game laid out with the same offsets:
 *   cc -std=c99 -Itest/fake_windows -Isrc test/test_process.c src/front_logic.c -o /tmp/tp && /tmp/tp
 * It checks: the House scene and its cats are found, cats are linked to their drawings,
 * the outlined cat is drawn last after the game's sort, furniture is ignored, sticky works,
 * and nothing changes outside the House. test_house_layers() repeats this with the layers the real
 * house uses: grounded cats sorted by height in one layer, the other cats in a layer above it.
 */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/main.c"

/* ---- fake OS ---- */
typedef struct { uint8_t* p; size_t n; } Block;
static Block g_blocks[64];
static int g_nblocks;
static DWORD g_now = 1000;

static void* fake_alloc(size_t n)
{
    size_t rounded = (n + 4095) & ~(size_t)4095;
    uint8_t* p = aligned_alloc(4096, rounded);
    memset(p, 0, rounded);
    g_blocks[g_nblocks].p = p;
    g_blocks[g_nblocks].n = rounded;
    ++g_nblocks;
    return p;
}

SIZE_T VirtualQuery(LPCVOID a, MEMORY_BASIC_INFORMATION* m, SIZE_T n)
{
    int i;
    (void)n;
    if ((const uint8_t*)a >= (uint8_t*)g_highItems && (const uint8_t*)a < (uint8_t*)g_highItems + sizeof(g_highItems)) {
        memset(m, 0, sizeof(*m)); /* the mod's own static buffer is readable too */
        m->BaseAddress = g_highItems; m->RegionSize = sizeof(g_highItems);
        m->State = MEM_COMMIT; m->Protect = PAGE_READWRITE;
        return sizeof(*m);
    }
    for (i = 0; i < g_nblocks; ++i)
        if ((const uint8_t*)a >= g_blocks[i].p && (const uint8_t*)a < g_blocks[i].p + g_blocks[i].n) {
            memset(m, 0, sizeof(*m));
            m->BaseAddress = g_blocks[i].p;
            m->RegionSize = g_blocks[i].n;
            m->State = MEM_COMMIT;
            m->Protect = PAGE_READWRITE;
            return sizeof(*m);
        }
    return 0;
}
DWORD GetTickCount(void) { return g_now; }
DWORD GetModuleFileNameA(HMODULE h, char* b, DWORD n) { (void)h; (void)b; (void)n; return 0; }
unsigned GetPrivateProfileIntA(const char* s, const char* k, int d, const char* f) { (void)s; (void)k; (void)f; return (unsigned)d; }
HMODULE GetModuleHandleA(const char* n) { (void)n; return 0; }
FARPROC GetProcAddress(HMODULE h, const char* n) { (void)h; (void)n; return 0; }
BOOL DisableThreadLibraryCalls(HMODULE h) { (void)h; return 1; }

static int g_logLines;
static void fake_log(const char* owner, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("[%s] ", owner);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    ++g_logLines;
}

/* ---- fake game ---- */
#define AT(p, off, T) (*(T*)((uint8_t*)(p) + (off)))
static uint8_t *base, *house, *rA, *rB, *rC, *rF, *cam, *layers, *catA, *catB, *catC;
static LayerItem* main_items;
static LayerItem* mask_items;

static void submit_frame(const void* outlined)
{
    /* the game rebuilds layer items every frame */
    LayerItem fresh[4] = { { rF, 0, 9.0, 0, 0 }, { rA, 0, 8.0, 0, 0 }, { rB, 0, 5.0, 0, 0 }, { rC, 0, 3.0, 0, 0 } };
    memcpy(main_items, fresh, sizeof(fresh));
    AT(layers + 0 * LAYER_STRIDE, OFF_LAYER_COUNT, uint32_t) = 4;
    mask_items[0].renderable = (void*)outlined;
    mask_items[0].key = 1.0;
    AT(layers + 3 * LAYER_STRIDE, OFF_LAYER_COUNT, uint32_t) = outlined ? 1 : 0;
}

static int cmp_desc(const void* x, const void* y)
{
    double a = ((const LayerItem*)x)->key, b = ((const LayerItem*)y)->key;
    return (a < b) - (a > b);
}

static const void* drawn_on_top(void)
{
    qsort(main_items, 4, sizeof(LayerItem), cmp_desc); /* what Layer_Draw does for mode 0 */
    return main_items[3].renderable;
}

static void frame(const void* outlined, int viaOneLayer)
{
    g_now += 16;
    submit_frame(outlined);
    if (viaOneLayer) { hook_one_layer(cam, 3); hook_one_layer(cam, 0); }
    else hook_render(cam);
}

static void draw_nothing(void* c) { (void)c; }
static void draw_nothing_layer(void* c, int layer) { (void)c; (void)layer; }

/* ---- the real house layout ---- */
#define HOUSE_LAYERS 0x30
#define LAYER(l) (hlayers + (size_t)(l) * LAYER_STRIDE)
static uint8_t *hcam, *hlayers, *emptyCam;
static LayerItem* litems[HOUSE_LAYERS];
static const void* drawn[16];
static int ndrawn;

/* what the comparator at 0x338f40 does once interpolation is finished: height, then key */
static int cmp_height(const void* x, const void* y)
{
    const LayerItem *a = x, *b = y;
    double ha = a->position ? AT(a->position, 0x88, double) : 0, hb = b->position ? AT(b->position, 0x88, double) : 0;
    if (ha != hb) return (ha < hb) - (ha > hb);
    return cmp_desc(x, y);
}

/* stands in for the game's Camera::RenderOneLayer: sort, then paint in order */
static void paint_layer(void* c, int l)
{
    uint8_t* layer = LAYER(l);
    uint32_t n = AT(layer, OFF_LAYER_COUNT, uint32_t), i;
    LayerItem* it = AT(layer, OFF_LAYER_ITEMS, LayerItem*);
    if (c != hcam) return;
    qsort(it, n, sizeof(LayerItem), AT(layer, OFF_LAYER_COMPARATOR, void*) ? cmp_height : cmp_desc);
    for (i = 0; i < n; ++i) drawn[ndrawn++] = it[i].renderable;
}

static void submit_to(int l, void* r, void* pos, double key)
{
    uint32_t* n = &AT(LAYER(l), OFF_LAYER_COUNT, uint32_t);
    LayerItem it = { r, pos, key, 0, 0 };
    litems[l][(*n)++] = it;
}

static void* pA; static void* pB; static void* pC;

static const void* house_frame(void* outlined)
{
    g_now += 16;
    AT(LAYER(2), OFF_LAYER_COUNT, uint32_t) = 0;
    AT(LAYER(0x10), OFF_LAYER_COUNT, uint32_t) = 0;
    AT(LAYER(0x11), OFF_LAYER_COUNT, uint32_t) = 0;
    if (outlined) submit_to(2, outlined, NULL, 0);
    submit_to(0x10, rA, pA, 0); submit_to(0x10, rB, pB, 0); /* grounded: A higher up (behind) B */
    submit_to(0x11, rC, pC, 0);                             /* C is in the layer above */
    ndrawn = 0;
    hook_one_layer(emptyCam, 0); /* a small camera without cats draws first, as in the real log */
    hook_one_layer(hcam, 2);
    hook_one_layer(hcam, 0x10);
    hook_one_layer(hcam, 0x11);
    hook_one_layer(emptyCam, 0);
    return drawn[ndrawn - 1];
}

/* the frame's items must be back as the game submitted them */
static void check_restored(void)
{
    uint32_t i;
    assert(AT(LAYER(0x10), OFF_LAYER_COUNT, uint32_t) == 2 && AT(LAYER(0x11), OFF_LAYER_COUNT, uint32_t) == 1);
    for (i = 0; i < 2; ++i) assert(litems[0x10][i].position == (litems[0x10][i].renderable == rA ? pA : pB));
    assert(AT(LAYER(0x11), OFF_LAYER_ITEMS, void*) == litems[0x11]);
    assert(litems[0x11][0].renderable == rC && litems[0x11][0].position == pC);
}

static void test_house_layers(void)
{
    uint8_t *q = fake_alloc(0x100), *q2 = fake_alloc(0x100), *l2 = fake_alloc(LAYER_STRIDE), *fn = fake_alloc(0x40);
    int l, i;

    hcam = fake_alloc(0x200); emptyCam = fake_alloc(0x200); hlayers = fake_alloc(HOUSE_LAYERS * LAYER_STRIDE);
    AT(hcam, OFF_CAM_QUEUE, void*) = q;
    AT(q, OFF_RQ_LAYERS, void*) = hlayers; AT(q, OFF_RQ_LAYERS_END, void*) = hlayers + HOUSE_LAYERS * LAYER_STRIDE;
    AT(emptyCam, OFF_CAM_QUEUE, void*) = q2;
    AT(q2, OFF_RQ_LAYERS, void*) = l2; AT(q2, OFF_RQ_LAYERS_END, void*) = l2 + LAYER_STRIDE;
    for (i = 0; i < 3; ++i) {
        static const int used[3] = { 2, 0x10, 0x11 };
        l = used[i];
        litems[l] = fake_alloc(4 * sizeof(LayerItem));
        AT(LAYER(l), OFF_LAYER_ITEMS, void*) = litems[l];
        AT(LAYER(l), OFF_LAYER_CAPACITY, uint32_t) = 4;
        AT(LAYER(l), OFF_LAYER_SORTED, uint8_t) = l != 2;
    }
    AT(LAYER(2), OFF_LAYER_MODE, int32_t) = 3;
    AT(fn, 0, void*) = base + DATAOFF_HOUSE_HEIGHT_SORT_VTABLE;
    AT(LAYER(0x10), OFF_LAYER_COMPARATOR, void*) = fn;
    pA = fake_alloc(0x100); pB = fake_alloc(0x100); pC = fake_alloc(0x100);
    AT(pA, 0x40, double) = AT(pA, 0x88, double) = 50.0;
    AT(pB, 0x40, double) = AT(pB, 0x88, double) = -80.0;
    AT(catA, 0x60, void*) = rA; AT(catB, 0x60, void*) = rB; AT(catC, 0x60, void*) = rC;

    g_origOneLayer = paint_layer;
    g_requireCat = 1; g_target = NULL; g_rndOff = g_posOff = -1; g_ownedCount = 0;
    g_now += 1000;

    /* nothing outlined: C's layer is on top, and B is over A */
    assert(house_frame(NULL) == rC && drawn[0] == rA && drawn[1] == rB);
    check_restored();

    /* A outlined: over B in its own layer, and over C from the layer above */
    assert(house_frame(rA) == rA);
    assert(drawn[1] == rB && drawn[2] == rA); /* drawn[0] is the outline mask */
    check_restored();

    /* it stays there for seconds: the camera without cats must not break the cat links */
    for (i = 0; i < 200; ++i) { assert(house_frame(NULL) == rA); check_restored(); assert(g_ownedCount == 3); }

    /* C is already in the upper layer: drawn once, on top */
    assert(house_frame(rC) == rC && ndrawn == 4); /* outline mask + 3 cats */
    check_restored();

    /* the upper layer's array is full: A still covers C, and the array is not overrun */
    AT(LAYER(0x11), OFF_LAYER_CAPACITY, uint32_t) = 1;
    g_now += 300;
    litems[0x11][1].renderable = rF; /* what lies past the end must survive */
    assert(house_frame(rA) == rA && drawn[2] == rA);
    check_restored();
    assert(litems[0x11][1].renderable == rF && AT(LAYER(0x11), OFF_LAYER_CAPACITY, uint32_t) == 1);
    AT(LAYER(0x11), OFF_LAYER_CAPACITY, uint32_t) = 4;

    /* a comparator we do not know: that layer is left alone */
    AT(fn, 0, void*) = base + 0x1234;
    house_frame(rA);
    assert(drawn[1] == rA && drawn[2] == rB);
    check_restored();
}

/* ---- the mouse query ---- */
static void** qshapes;
static uint32_t qcount;
static ShapeList* fake_query(void* space, ShapeList* out, const void* point, void* filter)
{
    (void)space; (void)point; (void)filter;
    out->capacity = 4; out->count = qcount; out->items = qshapes;
    return out;
}

static void test_hover(void)
{
    uint8_t *cats[3] = { catA, catB, catC }, *shapes[3], *wall;
    ShapeList* out = fake_alloc(sizeof(*out));
    int i;
    qshapes = fake_alloc(4 * sizeof(void*));
    for (i = 0; i < 3; ++i) { /* shape -> entity -> components, the HouseCat not being the first */
        uint8_t *entity = fake_alloc(0x100), *comps = fake_alloc(0x40), *other = fake_alloc(0x100);
        shapes[i] = fake_alloc(0x100);
        AT(shapes[i], OFF_COMPONENT_CONTEXT, void*) = entity;
        AT(comps, 0, void*) = other; AT(comps, 8, void*) = NULL; AT(comps, 16, void*) = cats[i];
        AT(entity, OFF_ENTITY_COMPONENT_COUNT, uint32_t) = 3;
        AT(entity, OFF_ENTITY_COMPONENTS, void*) = comps;
    }
    wall = fake_alloc(0x100); /* a shape without an entity */
    g_origQuery = fake_query;
    g_rndOff = 0x60;
    g_target = rB;

    /* front cat B is one of the cats under the mouse: only B is left to pick */
    qshapes[0] = shapes[0]; qshapes[1] = wall; qshapes[2] = shapes[1]; qshapes[3] = shapes[2]; qcount = 4;
    fake_query(NULL, out, NULL, NULL);
    keep_front_cat(out);
    assert(out->count == 1 && out->items[0] == shapes[1]);

    /* B is not under the mouse: the game chooses as usual */
    qshapes[0] = shapes[0]; qshapes[1] = shapes[2]; qcount = 2;
    fake_query(NULL, out, NULL, NULL);
    keep_front_cat(out);
    assert(out->count == 2 && out->items[0] == shapes[0] && out->items[1] == shapes[2]);

    /* no front cat, unknown cat layout, or an empty list: nothing changes */
    qshapes[0] = shapes[1]; qshapes[1] = shapes[0];
    g_target = NULL; keep_front_cat(out); assert(out->count == 2);
    g_target = rB; g_rndOff = -1; keep_front_cat(out); assert(out->count == 2);
    g_rndOff = 0x60; out->count = 0; keep_front_cat(out); assert(out->count == 0);

    /* the same query made by other game code is not touched */
    assert(hook_point_query(NULL, out, NULL, NULL) == out && out->count == 2);
}

int main(void)
{
    uint8_t *md, *dir, *scenes, *other, *list, *data, *queue;
    IMAGE_NT_HEADERS64* nt;

    base = fake_alloc(0x1574000);
    AT(base, offsetof(IMAGE_DOS_HEADER, e_lfanew), int32_t) = 0x100;
    nt = (IMAGE_NT_HEADERS64*)(base + 0x100);
    nt->FileHeader.TimeDateStamp = GAME_PE_TIMESTAMP;
    nt->OptionalHeader.SizeOfImage = GAME_SIZE_OF_IMAGE;

    md = fake_alloc(0x100); dir = fake_alloc(0x100); scenes = fake_alloc(0x100);
    other = fake_alloc(0x1000); house = fake_alloc(0x1000);
    AT(base, DATAOFF_MEWDIRECTOR_SINGLETON, void*) = md;
    AT(md, OFF_MEWDIRECTOR_DIRECTOR, void*) = dir;
    AT(scenes, 0, void*) = other; AT(scenes, 8, void*) = house;
    AT(dir, 0, void*) = scenes; AT(dir, 8, void*) = scenes + 16;
    memcpy(other + OFF_SCENE_NAME, "Map", 3); AT(other, OFF_SCENE_NAME + 16, uint64_t) = 3; AT(other, OFF_SCENE_NAME + 24, uint64_t) = 15;
    memcpy(house + OFF_SCENE_NAME, "House", 5); AT(house, OFF_SCENE_NAME + 16, uint64_t) = 5; AT(house, OFF_SCENE_NAME + 24, uint64_t) = 15;

    rA = fake_alloc(0x100); rB = fake_alloc(0x100); rC = fake_alloc(0x100); rF = fake_alloc(0x100);
    catA = fake_alloc(0x400); catB = fake_alloc(0x400); catC = fake_alloc(0x400);
    {
        uint8_t* furniture = fake_alloc(0x400);
        uint8_t* cats[3] = { catA, catB, catC };
        uint8_t* rnds[3] = { rA, rB, rC };
        int i;
        for (i = 0; i < 3; ++i) {
            AT(cats[i], 0, void*) = base + DATAOFF_HOUSE_CAT_VTABLE;
            AT(cats[i], 0x60, void*) = rnds[i];        /* each cat holds its renderer at the same offset */
            AT(cats[i], 0x30, void*) = rF;             /* noise: every cat also points at the furniture once */
        }
        AT(catB, 0x30, void*) = 0; AT(catC, 0x30, void*) = 0; /* only one cat has the noise pointer */
        AT(furniture, 0, void*) = base + 0x1234;
        AT(furniture, 0x60, void*) = rF;
        list = fake_alloc(0x100); data = fake_alloc(0x100);
        AT(data, 0, void*) = furniture; AT(data, 8, void*) = catA; AT(data, 16, void*) = catB; AT(data, 24, void*) = catC;
        AT(list, 0, uint32_t) = 8; AT(list, 4, uint32_t) = 4; AT(list, 8, void*) = data;
        AT(house, OFF_SCENE_COMPONENT_LISTS, void*) = list;
    }

    cam = fake_alloc(0x200); queue = fake_alloc(0x100); layers = fake_alloc(4 * LAYER_STRIDE);
    AT(cam, OFF_CAM_QUEUE, void*) = queue;
    AT(queue, OFF_RQ_LAYERS, void*) = layers;
    AT(queue, OFF_RQ_LAYERS_END, void*) = layers + 4 * LAYER_STRIDE;
    main_items = fake_alloc(4 * sizeof(LayerItem));
    mask_items = fake_alloc(sizeof(LayerItem));
    AT(layers + 0 * LAYER_STRIDE, OFF_LAYER_ITEMS, void*) = main_items;
    AT(layers + 0 * LAYER_STRIDE, OFF_LAYER_SORTED, uint8_t) = 1;
    AT(layers + 0 * LAYER_STRIDE, OFF_LAYER_MODE, int32_t) = 0;
    AT(layers + 3 * LAYER_STRIDE, OFF_LAYER_ITEMS, void*) = mask_items;
    AT(layers + 3 * LAYER_STRIDE, OFF_LAYER_MODE, int32_t) = 3;

    g_mj.Log = (MJ_fn_Log)fake_log;
    g_base = (UINT_PTR)base;
    assert(build_matches());
    g_origRender = draw_nothing;
    g_origOneLayer = draw_nothing_layer;

    /* nothing outlined: normal order, nearest cat C on top */
    frame(NULL, 0);
    assert(drawn_on_top() == rC);
    assert(g_catCount == 3 && g_ownedCount == 3 && g_rndOff == 0x60);

    /* outline cat A (farthest back): it is drawn on top */
    frame(rA, 0);
    assert(drawn_on_top() == rA);

    /* mouse moves away: A stays on top (sticky) */
    frame(NULL, 0); frame(NULL, 0);
    g_now += 300;
    frame(NULL, 0);
    assert(drawn_on_top() == rA);

    /* furniture outlined (being placed): ignored, A stays */
    frame(rF, 0);
    assert(drawn_on_top() == rA);

    /* outline B through the RenderOneLayer path */
    g_now += 300;
    frame(rB, 1);
    assert(drawn_on_top() == rB);

    /* a custom comparator on the layer: hands off */
    AT(layers, OFF_LAYER_COMPARATOR, void*) = rF;
    frame(rA, 0);
    assert(drawn_on_top() == rC);
    AT(layers, OFF_LAYER_COMPARATOR, void*) = NULL;

    /* leaving the House (scene gone): nothing moves, target cleared */
    memcpy(house + OFF_SCENE_NAME, "Fight", 5);
    g_now += 300;
    frame(rA, 0);
    assert(drawn_on_top() == rC && g_target == NULL);

    /* back in the House with no cat links: RequireCatMatch keeps everything as is */
    memcpy(house + OFF_SCENE_NAME, "House", 5);
    AT(catA, 0x60, void*) = 0; AT(catB, 0x60, void*) = 0; AT(catC, 0x60, void*) = 0;
    g_now += 600;
    frame(rA, 0);
    assert(drawn_on_top() == rC && g_ownedCount == 0);

    /* ...and RequireCatMatch=0 brings the outlined thing forward anyway */
    g_requireCat = 0;
    frame(rA, 0);
    assert(drawn_on_top() == rA);

    test_house_layers();
    test_hover();

    printf("all process tests passed (%d log lines)\n", g_logLines);
    return 0;
}
