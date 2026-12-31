/*
 * Cat To Front: draws the house cat the game is highlighting (the one you point at or picked)
 * on top of the cats it overlaps, and keeps it there until another cat is highlighted.
 *
 * How (Mewgenics 1.1.21239):
 *  - Every frame the game submits each drawn thing into a render-queue layer as an item
 *    {renderable, position, key}. A sorted layer is sorted by key (descending) right before it is
 *    drawn, so the item with the smallest key is painted last, on top.
 *  - The highlight outline is drawn by submitting the same renderable into a flat "mask" layer
 *    (draw mode 3) as well. So the highlighted cat is the renderable we find in a mode-3 layer.
 *  - The layer that holds most house cats sorts by the cat's height (Position y) instead and uses the
 *    key only for ties. There the item is pointed at a private copy of its Position with an extreme y.
 *  - Other cats sit in a second layer that is painted later. When the front cat is not in it, that
 *    one draw uses our copy of the layer's items with the front cat added, so it covers them too.
 *  - Hooking Camera::render and Camera::RenderOneLayer lets us do this just before the sort and undo
 *    it right after the draw. The cat itself never changes.
 *
 * Picking: the game takes the cat whose centre is nearest the mouse, whatever is painted on top. We
 * hook its "which shapes are at this point" query and, when the front cat is among them, leave only
 * that cat in the answer. So the cat you see on top is the one you hover, click and grab.
 *
 * Every game read goes through mem_ok() (VirtualQuery), so a wrong guess about memory logs and
 * does nothing instead of crashing. See README.md for the probe log and settings.
 */

#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "mewjector.h"
#include "offsets.h"
#include "front_logic.h"

#ifdef _MSC_VER
#include <intrin.h>
#define RETURN_ADDRESS() _ReturnAddress()
#else
#define RETURN_ADDRESS() __builtin_return_address(0)
#endif

#define MOD_NAME        "CatToFront"
#define MOD_VERSION     "0.3.0"
#define MAX_CATS        512
#define MAX_HL          16
#define MAX_OWNED       512
#define MAX_LAYERS      128
#define MAX_ITEMS_LAYER 4096
#define CAT_SCAN_BYTES  0x800
#define HASH_SLOTS      8192

static MewjectorAPI g_mj;
static UINT_PTR     g_base;

/* ---- settings (cat_to_front.ini next to the DLL) ---- */
static int g_enabled = 1, g_sticky = 1, g_requireCat = 1, g_hlModes = (1 << 3), g_maxHl = 2, g_probe = 1, g_pickFront = 1;

/* ---- state ---- */
typedef void (*fn_cam_render)(void* cam);
typedef void (*fn_cam_one_layer)(void* cam, int layer);
static fn_cam_render    g_origRender;
static fn_cam_one_layer g_origOneLayer;

typedef struct { uint32_t capacity, count; void** items; } ShapeList;
typedef ShapeList* (*fn_point_query)(void* space, ShapeList* out, const void* point, void* filter);
static fn_point_query   g_origQuery;

static void*  g_houseScene;
static void*  g_cats[MAX_CATS];
static int    g_catCount;
static DWORD  g_lastHouseScan;

typedef struct { const void* r; DWORD seen; } HlEntry;
static HlEntry g_hl[MAX_HL];

static const void* g_owned[MAX_OWNED];
static int    g_ownedCount;
static DWORD  g_lastOwnScan;
static int    g_rndOff = -1, g_posOff = -1, g_ctxUsed;
static int    g_ownNoteDone;

static const void* g_target;
static const void* g_loggedTarget;

/* stand-in Position for the front cat while a height-sorted layer is drawn */
static uint64_t g_frontPos[POSITION_BYTES / 8];
/* stand-in item array for the upper cat layer: its items plus the front cat */
static LayerItem g_highItems[MAX_ITEMS_LAYER + 1];

static DWORD  g_lastProbe;
static int    g_probeDumps;

typedef struct { const void* q; DWORD t; } QueueStamp;
static QueueStamp g_qstamp[8];

/* ================= safe memory ================= */

typedef struct { uintptr_t lo, hi; } Region;
static Region g_rc[16];
static int    g_rcNext;

static int prot_readable(DWORD p)
{
    if (p & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    p &= 0xff;
    return p == PAGE_READONLY || p == PAGE_READWRITE || p == PAGE_WRITECOPY ||
           p == PAGE_EXECUTE_READ || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY;
}

static int mem_ok(const void* p, size_t n)
{
    uintptr_t a = (uintptr_t)p, e;
    int i;
    if (!p || n == 0 || a < 0x10000) return 0;
    e = a + n;
    if (e < a) return 0;
    for (i = 0; i < 16; ++i) if (a >= g_rc[i].lo && e <= g_rc[i].hi) return 1;
    while (a < e) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((LPCVOID)a, &mbi, sizeof(mbi)) != sizeof(mbi)) return 0;
        if (mbi.State != MEM_COMMIT || !prot_readable(mbi.Protect)) return 0;
        g_rc[g_rcNext].lo = (uintptr_t)mbi.BaseAddress;
        g_rc[g_rcNext].hi = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        g_rcNext = (g_rcNext + 1) & 15;
        a = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    }
    return 1;
}

static void* rd_ptr(const void* p, size_t off)
{
    const uint8_t* a = (const uint8_t*)p + off;
    return mem_ok(a, sizeof(void*)) ? *(void* const*)a : NULL;
}

/* largest readable prefix of [p, p+n), whole pages */
static size_t readable_len(const void* p, size_t n)
{
    size_t ok = 0;
    while (ok < n) {
        size_t step = 0x1000 - (((uintptr_t)p + ok) & 0xfff);
        if (step > n - ok) step = n - ok;
        if (!mem_ok((const uint8_t*)p + ok, step)) break;
        ok += step;
    }
    return ok & ~(size_t)7;
}

/* ================= pointer hash set ================= */

static const void* g_hs[HASH_SLOTS];
static int         g_hsIdx[HASH_SLOTS];

static void hs_clear(void) { memset(g_hs, 0, sizeof(g_hs)); }
static unsigned hs_h(const void* p) { uintptr_t v = (uintptr_t)p; v ^= v >> 17; v *= 0x9E3779B1u; return (unsigned)(v >> 7) & (HASH_SLOTS - 1); }
static void hs_put(const void* p, int idx)
{
    unsigned h = hs_h(p), i;
    if (!p) return;
    for (i = 0; i < HASH_SLOTS; ++i, h = (h + 1) & (HASH_SLOTS - 1)) {
        if (g_hs[h] == p) return;
        if (!g_hs[h]) { g_hs[h] = p; g_hsIdx[h] = idx; return; }
    }
}
static int hs_get(const void* p)
{
    unsigned h = hs_h(p), i;
    if (!p) return -1;
    for (i = 0; i < HASH_SLOTS; ++i, h = (h + 1) & (HASH_SLOTS - 1)) {
        if (!g_hs[h]) return -1;
        if (g_hs[h] == p) return g_hsIdx[h];
    }
    return -1;
}

/* ================= game structures ================= */

static int string_equals(const void* s, const char* lit)
{
    uint64_t size, cap;
    const char* data;
    size_t n = strlen(lit);
    if (!mem_ok(s, 32)) return 0;
    size = *(const uint64_t*)((const uint8_t*)s + 16);
    cap  = *(const uint64_t*)((const uint8_t*)s + 24);
    if (size != n) return 0;
    data = cap > 15 ? *(const char* const*)s : (const char*)s;
    return mem_ok(data, n) && memcmp(data, lit, n) == 0;
}

static void refresh_house(void)
{
    void *md, *dir, **b, **e, **c;
    void* scene = NULL;
    g_houseScene = NULL;
    g_catCount = 0;
    memset(g_rc, 0, sizeof(g_rc)); /* heap regions can change; re-query from time to time */

    md = rd_ptr((void*)(g_base + DATAOFF_MEWDIRECTOR_SINGLETON), 0);
    dir = rd_ptr(md, OFF_MEWDIRECTOR_DIRECTOR);
    b = (void**)rd_ptr(dir, 0);
    e = (void**)rd_ptr(dir, 8);
    if (!b || !e || e < b || e - b > 64 || !mem_ok(b, (size_t)(e - b) * sizeof(void*))) return;
    for (c = b; c < e; ++c) {
        if (*c && string_equals((uint8_t*)*c + OFF_SCENE_NAME, "House")) { scene = *c; break; }
    }
    if (!scene || !mem_ok((uint8_t*)scene + OFF_SCENE_DOING_DESTRUCTION, 1)) return;
    if (*((uint8_t*)scene + OFF_SCENE_DOING_DESTRUCTION)) return;

    {
        uint8_t* list = (uint8_t*)rd_ptr(scene, OFF_SCENE_COMPONENT_LISTS);
        uint32_t size, i;
        void** data;
        void* vt = (void*)(g_base + DATAOFF_HOUSE_CAT_VTABLE);
        if (!mem_ok(list, 16)) return;
        size = *(uint32_t*)(list + 4);
        data = *(void***)(list + 8);
        if (size > 100000 || !mem_ok(data, (size_t)size * sizeof(void*))) return;
        for (i = 0; i < size && g_catCount < MAX_CATS; ++i) {
            void* comp = data[i];
            if (comp && rd_ptr(comp, 0) == vt) g_cats[g_catCount++] = comp;
        }
    }
    g_houseScene = scene;
}

typedef struct { uint8_t* base; uint32_t n; } QueueView;

static int queue_view(void* cam, QueueView* out)
{
    uint8_t *q, *lb, *le;
    size_t n;
    q = (uint8_t*)rd_ptr(cam, OFF_CAM_QUEUE);
    lb = (uint8_t*)rd_ptr(q, OFF_RQ_LAYERS);
    le = (uint8_t*)rd_ptr(q, OFF_RQ_LAYERS_END);
    if (!lb || !le || le <= lb) return 0;
    n = (size_t)(le - lb) / LAYER_STRIDE;
    if (n == 0 || n > MAX_LAYERS || !mem_ok(lb, n * LAYER_STRIDE)) return 0;
    out->base = lb;
    out->n = (uint32_t)n;
    return 1;
}

static uint8_t* layer_at(const QueueView* v, uint32_t i) { return v->base + (size_t)i * LAYER_STRIDE; }

static LayerItem* layer_items(uint8_t* layer, uint32_t* count)
{
    uint32_t n = *(uint32_t*)(layer + OFF_LAYER_COUNT);
    LayerItem* it = *(LayerItem**)(layer + OFF_LAYER_ITEMS);
    *count = 0;
    if (n == 0 || n > MAX_ITEMS_LAYER || !mem_ok(it, (size_t)n * LAYER_ITEM_SIZE)) return NULL;
    *count = n;
    return it;
}

/* ================= highlight and ownership ================= */

static void hl_note(const void* r, DWORD now)
{
    int i, oldest = 0;
    for (i = 0; i < MAX_HL; ++i) if (g_hl[i].r == r) { g_hl[i].seen = now; return; }
    for (i = 0; i < MAX_HL; ++i) {
        if (!g_hl[i].r) { oldest = i; break; }
        if (g_hl[i].seen < g_hl[oldest].seen) oldest = i;
    }
    g_hl[oldest].r = r;
    g_hl[oldest].seen = now;
}

static int hl_fresh(const void** out, DWORD now)
{
    int i, n = 0;
    for (i = 0; i < MAX_HL; ++i)
        if (g_hl[i].r && now - g_hl[i].seen <= 150) out[n++] = g_hl[i].r;
    return n;
}

static int owned_check(const void* r, void* ctx)
{
    int i;
    (void)ctx;
    for (i = 0; i < g_ownedCount; ++i) if (g_owned[i] == r) return 1;
    return 0;
}

static int should_capture(const void* q, DWORD now)
{
    int i, slot = 0;
    for (i = 0; i < 8; ++i) {
        if (g_qstamp[i].q == q) {
            if (now - g_qstamp[i].t < 5) return 0;
            g_qstamp[i].t = now;
            return 1;
        }
        if (g_qstamp[i].t < g_qstamp[slot].t) slot = i;
    }
    g_qstamp[slot].q = q;
    g_qstamp[slot].t = now;
    return 1;
}

/* Find which drawn things belong to house cats: look for a pointer to the renderable (or to its
 * position) inside each HouseCat, learn the offset most cats agree on, and fall back to a shared
 * context pointer. */
static void learn_ownership(const QueueView* v, DWORD now)
{
    static const void* rnds[MAX_ITEMS_LAYER];
    static const void* poss[MAX_ITEMS_LAYER];
    /* up to 4 matching offsets per cat; each cat votes once per offset */
    static int catRndOff[MAX_CATS * 4], catPosOff[MAX_CATS * 4];
    int nItems = 0, c, votesR = 0, votesP = 0, need;
    uint32_t li, k;
    int prevR = g_rndOff, prevP = g_posOff, prevCount = g_ownedCount;

    hs_clear();
    for (li = 0; li < v->n; ++li) {
        uint8_t* layer = layer_at(v, li);
        uint32_t n;
        LayerItem* it;
        if (!*(layer + OFF_LAYER_SORTED)) continue;
        it = layer_items(layer, &n);
        for (k = 0; it && k < n && nItems < MAX_ITEMS_LAYER; ++k) {
            if (!it[k].renderable || hs_get(it[k].renderable) >= 0) continue;
            rnds[nItems] = it[k].renderable;
            poss[nItems] = it[k].position;
            hs_put(it[k].renderable, nItems);
            ++nItems;
        }
    }
    /* A camera that draws no sorted layer says nothing about the cats: keep what we know and let the
     * next camera try. */
    if (nItems == 0) return;
    g_lastOwnScan = now;
    for (k = 0; k < (uint32_t)nItems; ++k) if (poss[k] && hs_get(poss[k]) < 0) hs_put(poss[k], 0x40000000 | (int)k);

    for (c = 0; c < g_catCount; ++c) {
        size_t len = readable_len(g_cats[c], CAT_SCAN_BYTES), off;
        int nr = 0, np = 0, j;
        for (j = 0; j < 4; ++j) catRndOff[c * 4 + j] = catPosOff[c * 4 + j] = -1;
        for (off = 8; off < len; off += 8) {
            const void* val = *(const void* const*)((const uint8_t*)g_cats[c] + off);
            int h = hs_get(val);
            if (h < 0) continue;
            if (!(h & 0x40000000)) { if (nr < 4) catRndOff[c * 4 + nr++] = (int)off; }
            else if (np < 4) catPosOff[c * 4 + np++] = (int)off;
        }
    }
    g_rndOff = ctf_majority_offset(catRndOff, g_catCount * 4, &votesR);
    g_posOff = ctf_majority_offset(catPosOff, g_catCount * 4, &votesP);
    /* most cats must agree; one cat alone is not enough evidence when there are several */
    need = g_catCount >= 4 ? g_catCount / 2 : (g_catCount >= 2 ? 2 : 1);
    if (votesR < need) g_rndOff = -1;
    if (votesP < need) g_posOff = -1;

    g_ownedCount = 0;
    g_ctxUsed = 0;
    for (c = 0; c < g_catCount && g_ownedCount < MAX_OWNED; ++c) {
        const void* r = NULL;
        if (g_rndOff >= 0) {
            const void* val = rd_ptr(g_cats[c], (size_t)g_rndOff);
            int h = hs_get(val);
            if (h >= 0 && !(h & 0x40000000)) r = val;
        }
        if (!r && g_posOff >= 0) {
            const void* val = rd_ptr(g_cats[c], (size_t)g_posOff);
            int h = hs_get(val);
            if (h >= 0 && (h & 0x40000000)) r = rnds[h & 0x3fffffff];
        }
        if (r) g_owned[g_ownedCount++] = r;
    }

    /* fallback: renderable and cat share the same context pointer, and only that cat has it */
    if (g_ownedCount == 0 && g_catCount > 0) {
        for (c = 0; c < g_catCount && g_ownedCount < MAX_OWNED; ++c) {
            const void* ctx = rd_ptr(g_cats[c], OFF_COMPONENT_CONTEXT);
            int d, unique = 1, match = -1, matches = 0;
            if (!ctx) continue;
            for (d = 0; d < g_catCount; ++d)
                if (d != c && rd_ptr(g_cats[d], OFF_COMPONENT_CONTEXT) == ctx) { unique = 0; break; }
            if (!unique) continue;
            for (k = 0; k < (uint32_t)nItems; ++k)
                if (rd_ptr(rnds[k], OFF_COMPONENT_CONTEXT) == ctx) { match = (int)k; ++matches; }
            if (matches == 1) { g_owned[g_ownedCount++] = rnds[match]; g_ctxUsed = 1; }
        }
    }

    if (g_mj.Log && (prevR != g_rndOff || prevP != g_posOff || (prevCount == 0) != (g_ownedCount == 0)))
        g_mj.Log(MOD_NAME, "Cat link: %d cats, %d drawn things, renderer offset %s0x%x (%d votes), position offset %s0x%x (%d votes), %d cats linked%s",
                 g_catCount, nItems, g_rndOff < 0 ? "none " : "", g_rndOff < 0 ? 0 : g_rndOff, votesR,
                 g_posOff < 0 ? "none " : "", g_posOff < 0 ? 0 : g_posOff, votesP, g_ownedCount,
                 g_ctxUsed ? " (by shared context)" : "");
    if (g_mj.Log && g_ownedCount == 0 && g_catCount > 0 && nItems > 0 && !g_ownNoteDone) {
        g_mj.Log(MOD_NAME, "Could not link house cats to their drawings yet. With RequireCatMatch=1 nothing moves; RequireCatMatch=0 in cat_to_front.ini brings any highlighted thing forward.");
        g_ownNoteDone = 1;
    }
}

static void probe_dump(const QueueView* v, void* cam, int onlyLayer, DWORD now)
{
    uint32_t li;
    if (!g_probe || !g_mj.Log || g_probeDumps >= 20 || (g_probeDumps > 0 && now - g_lastProbe < 10000)) return;
    g_lastProbe = now;
    ++g_probeDumps;
    g_mj.Log(MOD_NAME, "Probe %d: camera %p via %s, %u layers, %d house cats, %d linked, target %p",
             g_probeDumps, cam, onlyLayer < 0 ? "render" : "RenderOneLayer", v->n, g_catCount, g_ownedCount, g_target);
    for (li = 0; li < v->n; ++li) {
        uint8_t* layer = layer_at(v, li);
        uint32_t n, k;
        int owned = 0, hl = 0;
        LayerItem* it = layer_items(layer, &n);
        const void* fresh[MAX_HL];
        int nf = hl_fresh(fresh, now), f;
        if (!it) continue;
        for (k = 0; k < n; ++k) {
            if (owned_check(it[k].renderable, NULL)) ++owned;
            for (f = 0; f < nf; ++f) if (fresh[f] == it[k].renderable) { ++hl; break; }
        }
        g_mj.Log(MOD_NAME, "  layer 0x%x: items %u, sorted %u, mode %d, custom sort %s, cats %d, highlighted %d, first key %.3f",
                 li, n, (unsigned)*(layer + OFF_LAYER_SORTED), *(int32_t*)(layer + OFF_LAYER_MODE),
                 rd_ptr(layer, OFF_LAYER_COMPARATOR) ? "yes" : "no", owned, hl, n ? it[0].key : 0.0);
    }
}

/* ================= per draw call ================= */

/* What bring_forward() changed, so that put_back() can undo it after the draw. */
typedef struct {
    const void* target;     /* NULL = nothing to undo */
    void*       position;   /* the target's real Position */
    uint8_t*    low;        /* layer whose item points at g_frontPos, or NULL */
    uint8_t*    high;       /* layer that draws from g_highItems, or NULL */
    LayerItem*  highItems;  /* that layer's own array, count and capacity */
    uint32_t    highCount, highCapacity;
} Undo;

/* 1 if this layer uses the house's height comparator, 0 if it sorts by key, -1 if unknown */
static int sorts_by_height(uint8_t* layer)
{
    void* cmp = rd_ptr(layer, OFF_LAYER_COMPARATOR);
    if (!cmp) return 0;
    return rd_ptr(cmp, 0) == (void*)(g_base + DATAOFF_HOUSE_HEIGHT_SORT_VTABLE) ? 1 : -1;
}

/* Make the target the last thing painted in this layer. */
static void bring_forward(uint8_t* layer, Undo* undo)
{
    uint32_t n, k;
    int32_t mode = *(int32_t*)(layer + OFF_LAYER_MODE);
    LayerItem* it;
    int byHeight = sorts_by_height(layer), idx;

    if (!*(layer + OFF_LAYER_SORTED) || byHeight < 0) return;
    it = layer_items(layer, &n);
    if (!it || !ctf_bring_to_front(it, n, mode, g_target) || !byHeight) return;

    idx = ctf_find(it, n, g_target);
    if (undo->low || !mem_ok(it[idx].position, POSITION_BYTES)) return;
    undo->position = it[idx].position;
    memcpy(g_frontPos, undo->position, POSITION_BYTES);
    /* larger y is sorted first; mode 0 paints in that order, mode 1 in reverse */
    *(double*)((uint8_t*)g_frontPos + OFF_POSITION_Y) = mode == 0 ? -1e9 : 1e9;
    *(double*)((uint8_t*)g_frontPos + OFF_POSITION_PREV_Y) = mode == 0 ? -1e9 : 1e9;
    for (k = 0; k < n; ++k) if (it[k].renderable == g_target) it[k].position = g_frontPos;
    undo->low = layer;
}

/* The target is in the lower cat layer: also paint it last in the upper one, if that has cats. */
static void add_to_high_layer(const QueueView* v, Undo* undo)
{
    uint8_t *low = layer_at(v, HOUSE_LAYER_CATS_LOW), *high = layer_at(v, HOUSE_LAYER_CATS_HIGH);
    uint32_t nLow, nHigh;
    LayerItem *lowItems = layer_items(low, &nLow), *highItems = layer_items(high, &nHigh);
    int idx = ctf_find(lowItems, nLow, g_target);

    if (idx < 0 || !highItems || ctf_find(highItems, nHigh, g_target) >= 0) return;
    if (!*(high + OFF_LAYER_SORTED) || sorts_by_height(high) != 0) return;
    undo->high = high;
    undo->highItems = highItems;
    undo->highCount = nHigh;
    undo->highCapacity = *(uint32_t*)(high + OFF_LAYER_CAPACITY);
    memcpy(g_highItems, highItems, (size_t)nHigh * sizeof(*highItems));
    g_highItems[nHigh] = lowItems[idx];
    *(LayerItem**)(high + OFF_LAYER_ITEMS) = g_highItems;
    *(uint32_t*)(high + OFF_LAYER_COUNT) = nHigh + 1;
    *(uint32_t*)(high + OFF_LAYER_CAPACITY) = MAX_ITEMS_LAYER + 1;
}

static void put_back(const Undo* undo)
{
    uint32_t n, k;
    LayerItem* it;
    if (undo->low && (it = layer_items(undo->low, &n)) != NULL)
        for (k = 0; k < n; ++k) if (it[k].position == g_frontPos) it[k].position = undo->position;
    if (undo->high) {
        *(LayerItem**)(undo->high + OFF_LAYER_ITEMS) = undo->highItems;
        *(uint32_t*)(undo->high + OFF_LAYER_COUNT) = undo->highCount;
        *(uint32_t*)(undo->high + OFF_LAYER_CAPACITY) = undo->highCapacity;
    }
}

/* After the draw the items are still in painting order: note whether the front cat really came last. */
static void log_result(uint8_t* layer, uint32_t li)
{
    static const void* logged[2];
    const void** seen = &logged[li == HOUSE_LAYER_CATS_HIGH];
    uint32_t n;
    LayerItem* it;
    int idx;
    if (!g_probe || !g_mj.Log || *seen == g_target) return;
    it = layer_items(layer, &n);
    idx = ctf_find(it, n, g_target);
    if (idx < 0) return;
    *seen = g_target;
    g_mj.Log(MOD_NAME, "Front cat %p was painted %d of %u in layer 0x%x", g_target, idx + 1, n, li);
}

static void process(void* cam, int onlyLayer, Undo* undo)
{
    DWORD now = GetTickCount();
    QueueView v;
    uint32_t li;

    if (now - g_lastHouseScan >= 250 || g_lastHouseScan == 0) {
        g_lastHouseScan = now;
        refresh_house();
        if (!g_houseScene) { g_target = NULL; g_ownedCount = 0; }
    }
    if (!g_houseScene || !queue_view(cam, &v)) return;

    /* 1. what is outlined right now (mask layers) */
    if (should_capture(v.base, now)) {
        for (li = 0; li < v.n; ++li) {
            uint8_t* layer = layer_at(&v, li);
            int32_t mode = *(int32_t*)(layer + OFF_LAYER_MODE);
            uint32_t n, k;
            LayerItem* it;
            if (mode < 0 || mode > 30 || !(g_hlModes & (1 << mode))) continue;
            it = layer_items(layer, &n);
            for (k = 0; it && k < n; ++k) if (it[k].renderable) hl_note(it[k].renderable, now);
        }
    }

    /* 2. which drawn things are cats (twice a second) */
    if (now - g_lastOwnScan >= 500 || g_lastOwnScan == 0) learn_ownership(&v, now);

    /* 3. pick the cat */
    {
        const void* fresh[MAX_HL];
        int nf = hl_fresh(fresh, now);
        g_target = ctf_pick_target(fresh, nf, owned_check, NULL, g_requireCat, g_target, g_sticky, g_maxHl);
        if (g_target && g_requireCat && !owned_check(g_target, NULL)) g_target = NULL; /* cat left the scene */
        if (g_target != g_loggedTarget && g_probe && g_mj.Log) {
            g_mj.Log(MOD_NAME, "Front cat is now %p", g_target);
            g_loggedTarget = g_target;
        }
    }

    probe_dump(&v, cam, onlyLayer, now);
    if (!g_target) return;

    /* 4. paint it last in every sorted layer this call draws */
    undo->target = g_target;
    if (v.n > HOUSE_LAYER_CATS_HIGH && (onlyLayer < 0 || onlyLayer == (int)HOUSE_LAYER_CATS_HIGH))
        add_to_high_layer(&v, undo);
    for (li = 0; li < v.n; ++li)
        if (onlyLayer < 0 || (uint32_t)onlyLayer == li) bring_forward(layer_at(&v, li), undo);
}

static void hook_render(void* cam)
{
    Undo undo = { NULL, NULL, NULL, NULL, NULL, 0, 0 };
    if (g_enabled) process(cam, -1, &undo);
    g_origRender(cam);
    if (undo.target) put_back(&undo);
}

static void hook_one_layer(void* cam, int layer)
{
    Undo undo = { NULL, NULL, NULL, NULL, NULL, 0, 0 };
    QueueView v;
    if (g_enabled) process(cam, layer, &undo);
    g_origOneLayer(cam, layer);
    if (!undo.target) return;
    if ((layer == (int)HOUSE_LAYER_CATS_LOW || layer == (int)HOUSE_LAYER_CATS_HIGH) &&
        queue_view(cam, &v) && (uint32_t)layer < v.n)
        log_result(layer_at(&v, (uint32_t)layer), (uint32_t)layer);
    put_back(&undo);
}

/* ================= picking ================= */

/* 1 if this shape belongs to the cat that is painted in front */
static int is_front_cat_shape(const void* shape)
{
    uint8_t* entity = (uint8_t*)rd_ptr(shape, OFF_COMPONENT_CONTEXT);
    void** comps = (void**)rd_ptr(entity, OFF_ENTITY_COMPONENTS);
    uint32_t n, i;
    if (!entity || !mem_ok(entity + OFF_ENTITY_COMPONENT_COUNT, 4)) return 0;
    n = *(uint32_t*)(entity + OFF_ENTITY_COMPONENT_COUNT);
    if (n == 0 || n > 256 || !mem_ok(comps, n * sizeof(void*))) return 0;
    for (i = 0; i < n; ++i)
        if (comps[i] && rd_ptr(comps[i], 0) == (void*)(g_base + DATAOFF_HOUSE_CAT_VTABLE))
            return rd_ptr(comps[i], (size_t)g_rndOff) == g_target;
    return 0;
}

/* If the front cat is under the mouse, make it the only answer; otherwise leave the list alone. */
static void keep_front_cat(ShapeList* found)
{
    static uint32_t lastCount;
    static int lastKept = -1, lines;
    uint32_t i;
    int kept = 0;
    if (!g_target || g_rndOff < 0 || !mem_ok(found, sizeof(*found))) return;
    if (found->count == 0 || found->count > 4096 || !mem_ok(found->items, found->count * sizeof(void*))) return;
    for (i = 0; i < found->count && !kept; ++i) kept = is_front_cat_shape(found->items[i]);
    if (g_probe && g_mj.Log && lines < 60 && (kept != lastKept || found->count != lastCount)) {
        g_mj.Log(MOD_NAME, "Mouse is over %u shapes; front cat %s", found->count, kept ? "is one of them, picking it" : "is not, game picks");
        lastKept = kept;
        lastCount = found->count;
        ++lines;
    }
    if (!kept) return;
    found->items[0] = found->items[i - 1];
    found->count = 1;
}

static ShapeList* hook_point_query(void* space, ShapeList* out, const void* point, void* filter)
{
    /* read before the call: the game's house mouse handler is the only caller we answer differently */
    int fromHousePick = (UINT_PTR)RETURN_ADDRESS() == g_base + RVA_HOUSE_PICK_RETURN;
    ShapeList* result = g_origQuery(space, out, point, filter);
    if (fromHousePick && g_enabled && g_pickFront) keep_front_cat(result);
    return result;
}

/* ================= setup ================= */

static void load_settings(HMODULE self)
{
    char path[MAX_PATH];
    char* slash;
    DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    slash = strrchr(path, '\\');
    if (!slash || (size_t)(slash - path) + 20 >= MAX_PATH) return;
    strcpy(slash + 1, "cat_to_front.ini");
    g_enabled    = GetPrivateProfileIntA("CatToFront", "Enabled", 1, path) != 0;
    g_sticky     = GetPrivateProfileIntA("CatToFront", "Sticky", 1, path) != 0;
    g_requireCat = GetPrivateProfileIntA("CatToFront", "RequireCatMatch", 1, path) != 0;
    g_hlModes    = (int)GetPrivateProfileIntA("CatToFront", "HighlightModes", 8, path);
    g_maxHl      = (int)GetPrivateProfileIntA("CatToFront", "MaxHighlighted", 2, path);
    g_pickFront  = GetPrivateProfileIntA("CatToFront", "PickFrontCat", 1, path) != 0;
    g_probe      = GetPrivateProfileIntA("CatToFront", "Probe", 1, path) != 0;
}

static int build_matches(void)
{
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)g_base;
    const IMAGE_NT_HEADERS64* nt;
    if (!mem_ok(dos, sizeof(*dos))) return 0;
    nt = (const IMAGE_NT_HEADERS64*)(g_base + (UINT_PTR)dos->e_lfanew);
    if (!mem_ok(nt, sizeof(*nt))) return 0;
    if (nt->FileHeader.TimeDateStamp != GAME_PE_TIMESTAMP || nt->OptionalHeader.SizeOfImage != GAME_SIZE_OF_IMAGE) {
        g_mj.Log(MOD_NAME, "Game build not supported (PE stamp 0x%08lx, size 0x%lx; want 0x%08lx, 0x%lx). Staying idle.",
                 (unsigned long)nt->FileHeader.TimeDateStamp, (unsigned long)nt->OptionalHeader.SizeOfImage,
                 (unsigned long)GAME_PE_TIMESTAMP, (unsigned long)GAME_SIZE_OF_IMAGE);
        return 0;
    }
    return 1;
}

static int bytes_match(UINT_PTR rva, const char* sig, size_t n, const char* what)
{
    const void* p = (const void*)(g_base + rva);
    if (g_mj.QueryHook && g_mj.QueryHook(rva) > 0) return 1; /* another mod hooked it first; Mewjector chains */
    if (mem_ok(p, n) && memcmp(p, sig, n) == 0) return 1;
    g_mj.Log(MOD_NAME, "%s does not start with the expected bytes; not hooking it.", what);
    return 0;
}

static void initialize(HMODULE self)
{
    void* tramp = NULL;
    int hooks = 0, picking = 0;

    if (!MJ_Resolve(&g_mj)) return;
    load_settings(self);
    g_base = g_mj.GetGameBase();
    if (!g_base) return;
    if (!g_enabled) { g_mj.Log(MOD_NAME, MOD_VERSION " loaded but Enabled=0 in cat_to_front.ini."); return; }
    if (!build_matches()) return;

    if (bytes_match(RVA_CAMERA_RENDER_ONE_LAYER, SIG_CAMERA_RENDER_ONE_LAYER, SIG_CAMERA_RENDER_ONE_LAYER_N, "Camera::RenderOneLayer") &&
        g_mj.InstallHook(RVA_CAMERA_RENDER_ONE_LAYER, 0, (void*)hook_one_layer, &tramp, 50, MOD_NAME)) {
        g_origOneLayer = (fn_cam_one_layer)tramp;
        ++hooks;
    }
    tramp = NULL;
    if (bytes_match(RVA_CAMERA_RENDER, SIG_CAMERA_RENDER, SIG_CAMERA_RENDER_N, "Camera::render") &&
        g_mj.InstallHook(RVA_CAMERA_RENDER, 0, (void*)hook_render, &tramp, 50, MOD_NAME)) {
        g_origRender = (fn_cam_render)tramp;
        ++hooks;
    }
    tramp = NULL;
    if (g_pickFront && bytes_match(RVA_POINT_QUERY, SIG_POINT_QUERY, SIG_POINT_QUERY_N, "PointQuery") &&
        g_mj.InstallHook(RVA_POINT_QUERY, 0, (void*)hook_point_query, &tramp, 50, MOD_NAME)) {
        g_origQuery = (fn_point_query)tramp;
        picking = 1;
    }
    g_mj.Log(MOD_NAME, MOD_VERSION " loaded: %d of 2 draw hooks installed, picking hook %s (sticky %d, require cat %d, highlight modes 0x%x, probe %d).",
             hooks, picking ? "installed" : "off", g_sticky, g_requireCat, g_hlModes, g_probe);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        initialize(hModule);
    }
    return TRUE;
}
