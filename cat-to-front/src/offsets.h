#ifndef CAT_TO_FRONT_OFFSETS_H
#define CAT_TO_FRONT_OFFSETS_H

/*
 * Every number here is for Mewgenics 1.1.21239 (Steam build 25143593) and nothing else.
 * The mod checks the exe's PE header and the first bytes of each hooked function before it
 * hooks anything, so a game update makes it log a message and stay idle instead of crashing.
 *
 * Sources (facts about the game, no game code copied):
 *  - Render queue, layers, items, sort, cameras: MeyerZon/mewgenics-mods docs/engine-map.md and
 *    bindings/25143593.json (MIT).
 *  - MewDirector, scenes, HouseCat vtable: Pseudonym-Tim/mewgenics-quick-cleanup src/offsets.h (MIT).
 */

/* ---- build gate ---- */
#define GAME_PE_TIMESTAMP              0x6a9c51e5UL
#define GAME_SIZE_OF_IMAGE             0x1574000UL

/* ---- hooked functions ---- */
/* void Camera::render(Camera*): RTT cameras, draws all of the camera's enabled layers */
#define RVA_CAMERA_RENDER              0x009787c0ULL
/* void Camera::RenderOneLayer(Camera*, int layer): how world and UI cameras draw, one layer at a time */
#define RVA_CAMERA_RENDER_ONE_LAYER    0x00979210ULL

/* ---- render queue (Camera+0x40) ---- */
#define OFF_CAM_QUEUE                  0x40U   /* RenderQueue* */
#define OFF_RQ_LAYERS                  0x38U   /* Layer* begin */
#define OFF_RQ_LAYERS_END              0x40U   /* Layer* end */
#define LAYER_STRIDE                   0xe8U   /* bytes per Layer */
#define OFF_LAYER_CAPACITY             0x08U   /* u32 allocated items */
#define OFF_LAYER_COUNT                0x0cU   /* u32 item count */
#define OFF_LAYER_ITEMS                0x10U   /* LayerItem* */
#define OFF_LAYER_SORTED               0x20U   /* u8: Layer_Draw sorts the items before drawing */
#define OFF_LAYER_MODE                 0x24U   /* i32: 0 draw forward, 1 reverse, 2 flat black, 3 flat white (outline mask) */
#define OFF_LAYER_COMPARATOR           0xa0U   /* non-NULL = custom comparator; NULL = default descending key */

/* LayerItem (0x20 bytes), filled by Scene_SubmitDraw each frame; key: larger = farther = drawn first */
#define OFF_ITEM_RENDERABLE            0x00U
#define OFF_ITEM_POSITION              0x08U
#define OFF_ITEM_KEY                   0x10U
#define LAYER_ITEM_SIZE                0x20U

/* ---- house cat layers (read from the exe, build 25143593) ----
 * HouseCat's update (0x1fba36) puts a cat in one of two layers. LOW is drawn first, so every cat in
 * HIGH covers every cat in LOW. HouseTest::init (0x332fcf) gives LOW a custom comparator (0x338f40):
 * larger Position y first, interpolated between +0x40 and +0x88; the item key only breaks ties. */
#define HOUSE_LAYER_CATS_LOW           0x10U
#define HOUSE_LAYER_CATS_HIGH          0x11U
#define DATAOFF_HOUSE_HEIGHT_SORT_VTABLE 0x00F106C0ULL /* vtable of that comparator's std::function */
#define OFF_POSITION_PREV_Y            0x40U   /* double: y at the previous step */
#define OFF_POSITION_Y                 0x88U   /* double: y now */
#define POSITION_BYTES                 0x100U  /* covers every field the draw code reads */

/* ---- scenes and cats (Quick Cleanup's offsets, same build) ---- */
#define DATAOFF_MEWDIRECTOR_SINGLETON  0x013DAC30ULL
#define OFF_MEWDIRECTOR_DIRECTOR       0x28U   /* -> std::vector<Scene*> */
#define OFF_SCENE_COMPONENT_LISTS      0x18U   /* PodVector<Component*>* */
#define OFF_SCENE_DOING_DESTRUCTION    0x4B0U
#define OFF_SCENE_NAME                 0x4B8U  /* std::string */
#define DATAOFF_HOUSE_CAT_VTABLE       0x00EFD038ULL
#define OFF_COMPONENT_CONTEXT          0x18U   /* base component's context/entity reference */

/* ---- picking the cat under the mouse (read from the exe, build 25143593) ----
 * ShapeList* PointQuery(space, ShapeList* out, const double point[2], filter): every shape at a point.
 * The house's mouse handler (0x1fe940) calls it, picks the shape whose centre is nearest the mouse and
 * takes the HouseCat of that shape's entity (0xf0570). */
#define RVA_POINT_QUERY                0x00A02FE0ULL
#define RVA_HOUSE_PICK_RETURN          0x001FEA1EULL /* where that call returns to */
#define OFF_ENTITY_COMPONENT_COUNT     0x24U   /* u32 */
#define OFF_ENTITY_COMPONENTS          0x28U   /* Component** */

/* first bytes of each hooked function on this build (all position independent) */
#define SIG_CAMERA_RENDER_ONE_LAYER    "\x48\x8B\xC4\x48\x89\x58\x08\x57\x48\x81\xEC\xA0\x00\x00\x00\x83"
#define SIG_CAMERA_RENDER_ONE_LAYER_N  16
#define SIG_CAMERA_RENDER              "\x40\x55\x57\x48\x8D\x6C\x24\xF8\x48\x81\xEC\x08"
#define SIG_CAMERA_RENDER_N            12
#define SIG_POINT_QUERY                "\x48\x89\x5C\x24\x10\x4C\x89\x4C\x24\x20\x55\x56\x57\x41\x56\x41\x57\x48\x81\xEC"
#define SIG_POINT_QUERY_N              20

#endif
