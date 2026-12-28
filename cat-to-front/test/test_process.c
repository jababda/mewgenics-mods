/*
 * Runs the real hook code (src/main.c) against a fake game laid out with the same offsets:
 *   cc -std=c99 -Itest/fake_windows -Isrc test/test_process.c src/front_logic.c -o /tmp/tp && /tmp/tp
 * It checks: the House scene and its cats are found, cats are linked to their drawings,
 * the outlined cat is drawn last after the game's sort, furniture is ignored, sticky works,
 * and nothing changes outside the House.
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
    if (viaOneLayer) { process(cam, 3); process(cam, 0); }
    else process(cam, -1);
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

    printf("all process tests passed (%d log lines)\n", g_logLines);
    return 0;
}
