#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#ifdef NDEBUG
#error UI checks require assertions
#endif

static unsigned reads,hits;
static BOOL counted_read(HANDLE process,LPCVOID source,LPVOID target,SIZE_T size,SIZE_T* got) {
    reads++;
    return ReadProcessMemory(process,source,target,size,got);
}
#define ReadProcessMemory counted_read
static void* test_function(unsigned rva);
#define FN(type,rva) ((type)test_function(rva))
#include "native.c"

static unsigned text_writes,child_lookups;
static int missing_child;
typedef struct {char name[32];wchar_t text[AF_TEXT_BYTES];} TestField;
static TestField fields[64];static unsigned field_count;
/* The progress bar's sprites: the frame, then the segments. Bit 0x20 of byte 8 shows one. */
static byte bar_sprites[1+AF_BAR][16];
static unsigned bar_lookups;
static void* test_child(void* clip,GameString* name) {
    (void)clip;child_lookups++;
    if(!strncmp(name->data,"bar",3)) {
        bar_lookups++;
        int at=!strcmp(name->data,"barframe")?0:1+atoi(name->data+3);
        assert(at<=AF_BAR);return bar_sprites[at];
    }
    /* The panel's hover shapes are not text fields, and these checks do not need them. */
    if(missing_child||!strncmp(name->data,"fx",2))return NULL;
    for(unsigned i=0;i<field_count;i++)if(!strcmp(fields[i].name,name->data))return &fields[i];
    assert(field_count<64);TestField* field=&fields[field_count++];
    strcpy(field->name,name->data);return field;
}
static void* test_wide(GameString* string,const wchar_t* value,size_t n) {
    string->size=n;string->capacity=n>7?n:7;
    if(n<=7)memcpy(string->data,value,(n+1)*sizeof(wchar_t));else memcpy(string->data,&value,sizeof(value));
    return string;
}
static void test_set_text(TestField* field,GameString* value,byte a,byte b) {
    (void)a;(void)b;const wchar_t* text=(const wchar_t*)value->data;
    if(value->capacity>7)memcpy(&text,value->data,sizeof(text));
    assert(value->size<AF_TEXT_BYTES);memcpy(field->text,text,value->size*sizeof(wchar_t));
    field->text[value->size]=0;text_writes++;
}
/* Just enough of the game for ui_update and ui_input to run over a fake scene. No new
   renderer can be made here, so only the controls a test attaches are ever drawn. */
static double fake_mouse[2];
static void* test_nothing(void* ignored) {(void)ignored;return NULL;}
static void test_world(void* transform,double* world,double* local) {(void)transform;world[0]=local[0];world[1]=local[1];}
static void* test_matrix(void* clip,float* matrix) {(void)clip;memset(matrix,0,6*sizeof(*matrix));return matrix;}
static double* test_camera(void* camera,double* world) {(void)camera;return world;}
static void test_mouse(void* renderer,double* local,double* world,void* clip,double scale) {
    (void)renderer;(void)world;(void)clip;(void)scale;memcpy(local,fake_mouse,sizeof(fake_mouse));
}
static void test_localize(void* table,void* value,void* key) {(void)table;(void)value;(void)key;}
static void test_free(void* value) {(void)value;}
static void* test_function(unsigned rva) {
    if(rva==0x96b3e0||rva==0x4a300)return (void*)test_nothing;
    if(rva==0x9b4f60)return (void*)test_world;
    if(rva==0x9b1880)return (void*)test_matrix;
    if(rva==0x9796d0)return (void*)test_camera;
    if(rva==0x97b130)return (void*)test_mouse;
    if(rva==0x962430)return (void*)test_localize;
    if(rva==0x52290)return (void*)test_free;
    if(rva==0x99a0e0)return (void*)test_child;
    if(rva==0x5b150)return (void*)test_wide;
    if(rva==0x98e8a0)return (void*)test_set_text;
    assert(!"Unexpected native rendering call");return NULL;
}
static AFSearchView fake_view;
static int fake_stops,fake_abandons,fake_refused;
int af_search_begin(const AFProblem* wanted,const AFLayout* start) {
    (void)wanted;(void)start;memset(&fake_view,0,sizeof(fake_view));
    if(fake_refused)return 0;
    fake_view.running=1;return 1;
}
void af_search_stop(void) {fake_stops++;}
void af_search_abandon(void) {fake_abandons++;memset(&fake_view,0,sizeof(fake_view));}
void af_search_view(AFSearchView* view) {*view=fake_view;}
static void attach_control(Control* c,byte* memory,byte* transform) {
    memset(c,0,sizeof(*c));memset(memory,0,0x100);
    uint64_t gen=7;memcpy(memory,&gen,8);c->renderer=memory+8;c->generation=gen;
    memcpy(c->renderer+0x40,&transform,8);memcpy(c->renderer+0x80,&transform,8);
}
static void content_cache(void) {
    byte memory[0x100],row_memory[0x100],transform[0xb0]={0};
    memset(&ui_state,0,sizeof(ui_state));ui_state.focus=-1;ui_state.selected=AF_ALL_STATS;
    strcpy(ui_state.room,"Attic");strcpy(ui_status,"Ready.");plan_searched=0;memset(&plan_view,0,sizeof(plan_view));
    attach_control(&ui_state.panel,memory,transform);
    missing_child=1;ui_panel_content();assert(!ui_state.panel.content_ready);
    missing_child=0;ui_panel_content();assert(ui_state.panel.content_ready&&text_writes==52);
    unsigned writes=text_writes;reads=child_lookups=0;
    for(int i=0;i<600;i++)ui_panel_content();
    assert(reads==0&&child_lookups==0&&text_writes==writes);
    puts("600 unchanged panel content updates: 0 native reads, lookups or text writes");
    strcpy(ui_state.minimum[0],"12");ui_state.focus=0;ui_panel_content();
    assert(!strcmp(ui_state.panel.text[2],"12|")&&text_writes>writes);
    ui_state.focus=-1;ui_state.selected=0;include_utilities=1;ui_panel_content();
    assert(!strcmp(ui_state.panel.text[2],"12")&&!strcmp(ui_state.panel.text[1],"")&&!strcmp(ui_state.panel.text[26],"X"));
    plan_searched=1;plan_view.has_layout=1;plan_original_stats[0]=2;plan_view.best.stats[0]=5;ui_panel_content();
    assert(!strcmp(ui_state.panel.text[4],"2")&&!strcmp(ui_state.panel.text[5],"5")&&!strcmp(ui_state.panel.text[29],"+3"));
    assert(!strcmp(ui_state.panel.text[30],"0"));
    plan_searched=0;ui_panel_content();assert(!strcmp(ui_state.panel.text[5],"-"));
    af_copy(af_strings[AF_CALCULATE],AF_TEXT_BYTES,"Calculate translated");af_text_revision++;
    ui_panel_content();
    unsigned at=0;while(at<field_count&&strcmp(fields[at].name,"calculate"))at++;
    assert(at<field_count&&!wcscmp(fields[at].text,L"Calculate translated"));
    memset(af_strings,0,sizeof(af_strings));af_text_revision++;
    writes=text_writes;attach_control(&ui_state.panel,memory,transform);ui_panel_content();assert(text_writes==writes+52);
    ui_state.panel.visible=1;control_hide(&ui_state.panel);assert(!ui_state.panel.content_ready);
    ui_panel_content();assert(ui_state.panel.content_ready);
    writes=child_lookups;text_writes=0;
    control_show(&ui_state.panel,"AFShade",1,2,0.5,41);
    control_show(&ui_state.panel,"AFHint",3,4,0.5,30);
    assert(child_lookups==writes&&*(double*)(transform+0x80)==3&&*(double*)(transform+0x88)==4);
    field_count=0;attach_control(&ui_state.pins,memory,transform);attach_control(&ui_state.pin_rows[0],row_memory,transform);
    ui_state.pin_total=1;ui_state.pin_list[0]=123;strcpy(ui_state.pin_labels[0],"Chair");
    pinned_count=0;ui_pins_content();assert(ui_state.pins.content_ready&&!strcmp(ui_state.pin_rows[0].text[1],""));
    writes=text_writes;reads=child_lookups=0;
    for(int i=0;i<600;i++)ui_pins_content();
    assert(!reads&&!child_lookups&&text_writes==writes);
    puts("600 unchanged Pins content updates: 0 native reads, lookups or text writes");
    pinned_ids[0]=123;pinned_count=1;ui_state.pin_revision++;ui_pins_content();
    assert(!strcmp(ui_state.pin_rows[0].text[1],"X"));
    ui_state.pin_total=0;ui_state.pin_revision++;ui_pins_content();assert(ui_state.pins.text[19][0]);
    ui_state.pin_total=10;ui_state.pin_page=1;ui_state.pin_list[9]=456;strcpy(ui_state.pin_labels[9],"Table");
    ui_pins_content();assert(!strcmp(ui_state.pin_rows[0].text[0],"Table")&&!strcmp(ui_state.pin_rows[0].text[1],""));
    attach_control(&ui_state.pin_rows[0],row_memory,transform);missing_child=1;ui_pins_content();
    assert(!ui_state.pins.content_ready);missing_child=0;ui_pins_content();assert(ui_state.pins.content_ready);
    memset(&ui_state,0,sizeof(ui_state));ui_state.focus=-1;ui_state.selected=AF_ALL_STATS;
    pinned_count=0;include_utilities=0;plan_drop();
}

static unsigned passed_on,search_logs;
static unsigned char native_input(void* input,void* event) {(void)input;(void)event;passed_on++;return 99;}
static void test_log(const char* mod,const char* format,...) {
    (void)mod;
    va_list arguments;va_start(arguments,format);
    char line[400];vsnprintf(line,sizeof(line),format,arguments);va_end(arguments);
    if(strstr(line,"Search ended"))search_logs++;
}

/* One room, one camera for the panel's layer, and a panel that is already drawn. */
static struct {
    byte owner[2][0x100],scene[0x500],entity[16],root[0x3ed8],rooms[24],cameras[24];
    byte room[0x200],camera[0x200],mask[16],transform[0xb0],panel[0x100],panel_transform[0xb0];
    byte* room_list[1];byte* camera_list[1];
} house;
static void put(byte* at,const void* value) {memcpy(at,&value,sizeof(value));}
static void* owner(int which) {return house.owner[which]+8;}
static void native_update(void* ui) {(void)ui;}
/* One frame of the real hook. */
static void update_house(int which) {update(owner(which));}
static void open_panel(void) {
    plan_drop();memset(&house,0,sizeof(house));memset(&ui_state,0,sizeof(ui_state));
    int one=1,layer=42;unsigned bits=1u<<(42%32);double unit=1;
    for(int i=0;i<2;i++) {
        uint64_t gen=7+(unsigned)i;memcpy(house.owner[i],&gen,8);
        put(house.owner[i]+8+0x18,house.entity);house.owner[i][8+0x78]=1;
    }
    put(house.entity+8,house.scene);put(house.scene+0x20,house.root);
    put(house.root+0x3ed0,house.rooms);put(house.root+0x70,house.cameras);
    house.room_list[0]=house.room;house.camera_list[0]=house.camera;
    memcpy(house.rooms+12,&one,4);put(house.rooms+16,house.room_list);
    memcpy(house.cameras+12,&one,4);put(house.cameras+16,house.camera_list);
    put(house.camera+0xc8,house.mask);memcpy(house.mask+4,&bits,4);
    put(house.camera+0x38,house.transform);memcpy(house.transform+0x98,&unit,8);
    ui_state.owner=owner(0);ui_state.scene=house.scene;ui_state.generation=7;ui_state.allowed=1;
    ui_state.focus=-1;ui_state.selected=AF_ALL_STATS;ui_state.modal=1;
    strcpy(ui_state.room,"Attic");strcpy(ui_status,"Ready.");
    attach_control(&ui_state.panel,house.panel,house.panel_transform);
    memcpy(ui_state.panel.renderer+0x54,&layer,4);
    initialized=2;ui_enabled=1;original_input=native_input;original_update=native_update;field_count=0;
    update_house(0);
    assert(ui_state.modal==1&&ui_state.panel.renderer[0x51]);
}
/* What preview does once the room is captured. */
static void start_search(void) {
    static AFLayout start;
    /* One movable piece, not yet in the room, and every stat raised. */
    memset(&problem,0,sizeof(problem));memset(&plan_current,0,sizeof(plan_current));
    problem.count=1;problem.selected=AF_ALL_STATS;
    assert(plan_begin(&start));
    report("Searching...");
}
/* What the search reports once it is over. */
static void end_search(int has_layout,int shortfall) {
    fake_view.running=0;fake_view.has_layout=has_layout;fake_view.shortfall=shortfall;
    fake_view.best.placement[0]=(AFPlacement){1,2,1,1,1};
}
static unsigned char key_down(int key) {
    byte event[0x40]={0};int type=768;
    memcpy(event,&type,4);memcpy(event+0x18,&key,4);
    return ui_input(NULL,event);
}
static unsigned char click(int target) {
    byte event[0x40]={0};int type=1025;
    memcpy(event,&type,4);event[0x18]=1;
    fake_mouse[0]=panel_boxes[target].x+panel_boxes[target].w/2;
    fake_mouse[1]=panel_boxes[target].y+panel_boxes[target].h/2;
    unsigned char result=ui_input(NULL,event);
    type=1026;memcpy(event,&type,4);ui_input(NULL,event);
    return result;
}
static const wchar_t* shown(const char* name) {
    for(unsigned i=0;i<field_count;i++)if(!strcmp(fields[i].name,name))return fields[i].text;
    return L"";
}

static void search_locks_the_panel(void) {
    open_panel();strcpy(ui_state.minimum[0],"12");start_search();
    for(int at=0;at<24;at++)assert(ui_available(1,at)==(at==0||at==18));
    ui_state.focus=0;
    const int keys[]={30,42,76,43,40}; /* 1, Backspace, Delete, Tab, Enter */
    for(unsigned i=0;i<sizeof(keys)/sizeof(*keys);i++)assert(key_down(keys[i])==0);
    assert(!strcmp(ui_state.minimum[0],"12")&&!ui_state.maximum[0][0]&&ui_state.focus==0);
    /* A stray click changes nothing, and in particular does not lose the search. */
    ui_state.focus=-1;int abandoned=fake_abandons;
    for(int at=1;at<24;at++)if(at!=18)assert(click(at)==0);
    assert(ui_state.selected==AF_ALL_STATS&&!ui_state.lower&&ui_state.focus==-1&&
           !ui_state.action&&!include_utilities&&ui_state.modal==1);
    assert(fake_abandons==abandoned&&!fake_stops&&plan_running());
}
static void cover_keeps_the_search(size_t flag) {
    open_panel();start_search();
    int abandoned=fake_abandons;unsigned before_input=passed_on;
    house.scene[flag]=1;
    for(int i=0;i<100;i++)update_house(0);
    assert(plan_running()&&fake_abandons==abandoned&&!fake_stops&&ui_state.modal==1);
    assert(!ui_state.panel.renderer[0x51]);
    /* The screen on top gets the input. */
    assert(key_down(41)==99&&click(0)==99&&passed_on>before_input&&ui_state.modal==1&&plan_running());
    house.scene[flag]=0;update_house(0);
    assert(ui_state.modal==1&&ui_state.panel.renderer[0x51]&&plan_running());
}
static void result_survives_cover(void) {
    open_panel();start_search();
    house.scene[0x4b0]=1;update_house(0);
    end_search(1,0);fake_view.best.stats[4]=82;
    unsigned logs=search_logs;
    update_house(0);update_house(0);
    assert(!plan_running()&&plan_ready()&&search_logs==logs+1);
    assert(!strcmp(ui_status,"Best layout found: %1."));
    house.scene[0x4b0]=0;update_house(0);
    assert(ui_available(1,19)&&plan_view.best.stats[4]==82);
    assert(!wcscmp(shown("new4"),L"82"));
}
static void leaving_abandons(void) {
    open_panel();start_search();
    int abandoned=fake_abandons;
    ((byte*)owner(0))[0x78]=0;update_house(0);
    assert(fake_abandons==abandoned+1&&!plan_searched&&!plan_running()&&!ui_state.modal);
    assert(!ui_state.panel.renderer[0x51]);
    /* A new furniture screen, and the same one over a new scene. */
    open_panel();start_search();abandoned=fake_abandons;
    update_house(1);
    assert(fake_abandons==abandoned+1&&!plan_searched&&!plan_running()&&!ui_state.modal);
    open_panel();start_search();abandoned=fake_abandons;
    ui_state.scene=house.entity;update_house(0);
    assert(fake_abandons==abandoned+1&&!plan_searched&&!ui_state.modal);
    /* Escape and the close button, then straight back to a new calculation. */
    for(int way=0;way<2;way++) {
        open_panel();start_search();fake_view.has_layout=1;update_house(0);abandoned=fake_abandons;
        if(way)click(0);else key_down(41);
        assert(fake_abandons==abandoned+1&&!plan_searched&&!ui_state.modal&&!plan_view.has_layout);
        ui_state.modal=1;start_search();update_house(0);
        assert(plan_running()&&!plan_view.has_layout);
    }
    /* A Calculate still waiting for the next update does not start once the panel is closed. */
    open_panel();ui_state.action=1;key_down(41);assert(!ui_state.action);
}
static void stop_keeps_the_result(void) {
    open_panel();start_search();
    int abandoned=fake_abandons,stopped=fake_stops;
    click(18);
    assert(fake_stops==stopped+1&&fake_abandons==abandoned&&!ui_state.action&&plan_running());
    end_search(1,0);update_house(0);
    assert(plan_ready()&&ui_available(1,19)&&ui_available(1,18)&&fake_abandons==abandoned);
}
static void search_endings(void) {
    open_panel();start_search();end_search(1,3);update_house(0);
    assert(plan_ready()&&!strcmp(ui_status,"Calculation complete. Some targets are still unmet."));
    open_panel();start_search();
    unsigned logs=search_logs;
    update_house(0);assert(plan_running()&&!plan_ready()&&!strcmp(ui_status,"Searching..."));
    end_search(0,0);update_house(0);
    assert(!plan_ready()&&!ui_available(1,19)&&search_logs==logs+1);
    assert(!strcmp(ui_status,"No layout found within your limits. Change a limit or unpin furniture."));
    open_panel();fake_refused=1;
    static AFLayout start;assert(!plan_begin(&start)&&!plan_searched&&!plan_running());
    fake_refused=0;
}
static int shows(const char* name,const wchar_t* text) {
    if(!wcscmp(shown(name),text))return 1;
    printf("%s shows \"%ls\", not \"%ls\"\n",name,shown(name),text);return 0;
}
/* A frame with these totals in the search's view. */
static void found_so_far(double appeal,int total,int shortfall) {
    fake_view.has_layout=1;fake_view.best.stats[4]=appeal;fake_view.total=total;fake_view.shortfall=shortfall;
    update_house(0);
}
static void status_texts(void) {
    open_panel();assert(shows("calculate",L"Calculate"));
    start_search();problem.selected=1u<<4;update_house(0);
    assert(shows("status",L"Searching...")&&shows("calculate",L"Stop"));
    assert(shows("old4",L"-")&&shows("new4",L"-")&&shows("delta4",L"")&&shows("change",L""));
    found_so_far(82,82,0);
    assert(shows("status",L"Searching... Best so far: Appeal 82."));
    assert(shows("old4",L"0")&&shows("new4",L"82")&&shows("delta4",L"+82")&&shows("change",L"Change:"));
    assert(!ui_available(1,19));
    /* The bar moving is not a text change. */
    unsigned writes=text_writes;
    for(int i=0;i<600;i++){fake_view.progress=i;update_house(0);}
    assert(text_writes==writes);
    found_so_far(83,83,0);
    assert(shows("status",L"Searching... Best so far: Appeal 83.")&&text_writes==writes+3); /* status, new, delta */
    found_so_far(83,83,2);
    assert(shows("status",L"Searching..."));
    end_search(1,0);update_house(0);
    assert(shows("status",L"Best layout found: Appeal 83.")&&shows("calculate",L"Calculate")&&ui_available(1,19));
    writes=text_writes;
    for(int i=0;i<600;i++)update_house(0);
    assert(text_writes==writes);
    /* The name follows a change of language. */
    af_copy(af_strings[AF_APPEAL],AF_TEXT_BYTES,"Reiz");af_text_revision++;update_house(0);
    assert(shows("status",L"Best layout found: Reiz 83."));
    memset(af_strings,0,sizeof(af_strings));af_text_revision++;
    /* A result dropped without a new message leaves no placeholder behind. */
    plan_drop();update_house(0);assert(shows("status",L"Ready.")&&shows("new4",L"-"));

    /* Which stats the value names: the raised ones, else the lowered ones, as they are. */
    static const struct {unsigned selected,lower;int total;const wchar_t* text;} goals[]={
        {1u<<3,0,7,L"Best layout found: Mutation 7."},
        {AF_ALL_STATS,0,82,L"Best layout found: Total 82."},
        {1u<<4|1u<<0,1u<<0,82,L"Best layout found: Appeal 82."},
        {1u<<0,1u<<0,3,L"Best layout found: Comfort -3."},
        {1u<<0|1u<<1,1u<<0|1u<<1,-4,L"Best layout found: Total 4."}};
    for(unsigned i=0;i<sizeof(goals)/sizeof(*goals);i++) {
        open_panel();start_search();problem.selected=goals[i].selected;problem.lower=goals[i].lower;
        fake_view.total=goals[i].total;end_search(1,0);update_house(0);
        assert(shows("status",goals[i].text));
    }

    /* The other ways a search ends, in order of precedence. */
    static const struct {int has_layout,failed,same,shortfall;const wchar_t* text;} ends[]={
        {0,1,0,0,L"Search could not start."},
        {0,0,0,0,L"No layout found within your limits. Change a limit or unpin furniture."},
        {1,1,1,3,L"The search ran into a problem. The best layout so far is kept."},
        {1,0,1,3,L"No better layout found. Your current layout stays."},
        {1,0,0,3,L"Calculation complete. Some targets are still unmet."}};
    for(unsigned i=0;i<sizeof(ends)/sizeof(*ends);i++) {
        open_panel();start_search();end_search(ends[i].has_layout,ends[i].shortfall);
        fake_view.failed=ends[i].failed;
        if(ends[i].same)plan_current.placement[0]=fake_view.best.placement[0];
        update_house(0);
        assert(shows("status",ends[i].text)&&shows("calculate",L"Calculate"));
    }
    /* A piece moved, turned, added or taken away makes a new layout. */
    const AFPlacement same={1,2,1,1,1},others[]={{2,2,1,1,1},{1,3,1,1,1},{1,2,-1,1,1},{1,2,1,-1,1},{1,2,1,1,0}};
    for(unsigned i=0;i<=sizeof(others)/sizeof(*others);i++) {
        open_panel();start_search();end_search(1,0);
        plan_current.placement[0]=i<sizeof(others)/sizeof(*others)?others[i]:same;
        update_house(0);
        assert(!strcmp(ui_status,i<sizeof(others)/sizeof(*others)?
            "Best layout found: %1.":"No better layout found. Your current layout stays."));
    }
    /* Where an unused piece is remembered to be does not matter. */
    open_panel();start_search();end_search(1,0);
    plan_current.placement[0]=(AFPlacement){5,5,1,1,0};fake_view.best.placement[0]=(AFPlacement){0};
    update_house(0);assert(!strcmp(ui_status,"No better layout found. Your current layout stays."));
}
static int bar_shown(int at) {return !!(bar_sprites[at][8]&0x20);}
static void progress_bar(void) {
    /* The child objects start out visible. */
    memset(bar_sprites,0xff,sizeof(bar_sprites));bar_lookups=0;
    open_panel();
    for(int i=0;i<=AF_BAR;i++)assert(!bar_shown(i));
    start_search();
    static const struct {int progress,segments;} at[]={{0,0},{1,1},{500,12},{1000,24}};
    for(unsigned i=0;i<sizeof(at)/sizeof(*at);i++) {
        fake_view.progress=at[i].progress;update_house(0);
        assert(bar_shown(0));
        for(int s=0;s<AF_BAR;s++)assert(bar_shown(1+s)==(s<at[i].segments));
    }
    end_search(1,0);update_house(0);
    for(int i=0;i<=AF_BAR;i++)assert(!bar_shown(i));
    for(int i=0;i<600;i++)update_house(0);
    assert(bar_lookups==1+AF_BAR);
}
static void search_tests(void) {
    log_message=test_log;
    search_locks_the_panel();
    cover_keeps_the_search(0x4da);
    cover_keeps_the_search(0x4b0);
    result_survives_cover();
    leaving_abandons();
    stop_keeps_the_result();
    search_endings();
    status_texts();
    progress_bar();
    plan_drop();log_message=NULL;fake_stops=fake_abandons=0;
    memset(&ui_state,0,sizeof(ui_state));ui_state.focus=-1;ui_state.selected=AF_ALL_STATS;
    ui_enabled=0;initialized=0;original_input=NULL;original_update=NULL;
    field_count=0;text_writes=child_lookups=0;memset(af_strings,0,sizeof(af_strings));
    puts("Search UI checks passed: locked panel, cover, finish while covered, leaving, Stop, endings, texts, bar.");
}

static unsigned char native_hit(void* button) {(void)button;hits++;return 42;}

static void piece_entry_snapshot(void) {
    byte pieces_memory[3][0x2e0]={{0}},items[2]={0};
    byte* live[]={pieces_memory[0],pieces_memory[1],pieces_memory[2]};
    byte* entries[3];byte* first=&items[0];byte* second=&items[1];
    memcpy(live[0]+0x2d8,&first,sizeof(first));
    memcpy(live[1]+0x2d8,&second,sizeof(second));
    memcpy(live[2]+0x2d8,&first,sizeof(first));
    reads=0;piece_entries(live,3,entries);
    assert(reads==3&&entries[0]==first&&entries[1]==second&&entries[2]==first);
    for(int item=0;item<400;item++) {
        unsigned matches=0;
        for(unsigned j=0;j<3;j++)matches+=entries[j]==first;
        assert(matches==2); /* Duplicate matches remain visible to the transaction guard. */
    }
    assert(reads==3);
    memcpy(live[0]+0x2d8,&second,sizeof(second));
    memset(live[2]+0x2d8,0,sizeof(first));
    piece_entries(live,3,entries);
    assert(reads==6&&entries[0]==second&&entries[1]==second&&!entries[2]);
    piece_entries(NULL,0,NULL);assert(reads==6);
    byte* unreadable=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_NOACCESS);
    assert(unreadable);live[0]=unreadable;
    piece_entries(live,1,entries);assert(reads==7&&!entries[0]);
    assert(VirtualFree(unreadable,0,MEM_RELEASE));
}

static void translation_catalog(const char* path) {
    FILE* file=fopen(path,"rb");assert(file);
    char english[AF_TEXT_BYTES],translated[AF_TEXT_BYTES],formatted[AF_TEXT_BYTES],actual[AF_TEXT_BYTES];
    unsigned checked=0;
    while(fgets(english,sizeof(english),file)) {
        assert(fgets(translated,sizeof(translated),file)&&fgets(formatted,sizeof(formatted),file));
        english[strcspn(english,"\r\n")]=0;translated[strcspn(translated,"\r\n")]=0;
        formatted[strcspn(formatted,"\r\n")]=0;
        int id=0;while(id<AF_TEXT_COUNT&&strcmp(af_catalog[id].english,english))id++;
        assert(id<AF_TEXT_COUNT);
        wchar_t wide[AF_TEXT_BYTES];
        int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,translated,-1,wide,AF_TEXT_BYTES);
        assert(n>1);
        GameString value={{0},(uint64_t)n-1,7};
        if(value.size<=7)memcpy(value.data,wide,(size_t)n*2);
        else {void* storage=wide;value.capacity=value.size;memcpy(value.data,&storage,8);}
        af_copy(actual,sizeof(actual),english);
        localized_value(&value,af_catalog[id].key,actual,sizeof(actual));
        assert(!strcmp(actual,translated));
        assert(af_placeholders(actual)==af_placeholders(english));
        af_copy(af_strings[id],AF_TEXT_BYTES,actual);
        report(english);af_status(actual);
        assert(!strcmp(actual,translated)&&!strcmp(ui_status,english));
        af_format(actual,sizeof(actual),af_text(id),"2048","4096");
        assert(!strcmp(actual,formatted));
        if(id==AF_RETURNED) {
            ui_return_count=2048;af_status(actual);assert(!strcmp(actual,formatted));
            report("APPLY PASS: verified.");af_status(actual);assert(!strcmp(actual,formatted));
            ui_return_count=0;
        }
        if(id==AF_UNDO_DONE) {
            report("UNDO PASS: verified.");report("UNDO SETTLED: verified.");
            af_status(actual);assert(!strcmp(actual,translated));
        }
        checked++;
    }
    assert(!ferror(file)&&checked==AF_TEXT_COUNT*10);fclose(file);
    memset(af_strings,0,sizeof(af_strings));
    printf("Native translation round trips: %u passed.\n",checked);
}

static void startup_diagnostics(void) {
    assert(startup_error(1,IQ_ASSETS_READY)==NULL);
    const char* executable=startup_error(0,IQ_ASSETS_READY);
    assert(executable&&strstr(executable,"executable")&&strstr(executable,"25143593"));
    const int failures[]={IQ_ASSETS_INVALID_PATH,IQ_ASSETS_DISABLED,IQ_ASSETS_MISMATCHED,
                          IQ_ASSETS_AMBIGUOUS,IQ_ASSETS_MISSING,99};
    for(unsigned i=0;i<sizeof(failures)/sizeof(*failures);i++) {
        const char* error=startup_error(1,failures[i]);
        assert(error&&strstr(error,"Inactive:"));
        assert(!strcmp(startup_error(0,failures[i]),executable));
        if(i<5)for(unsigned j=0;j<i;j++)assert(strcmp(error,startup_error(1,failures[j])));
    }
    assert(strstr(startup_error(1,IQ_ASSETS_DISABLED),"-modpaths"));
    assert(strstr(startup_error(1,IQ_ASSETS_MISSING),"swfs"));
    puts("Startup diagnostics: distinct failure reasons; all failed checks stay inactive.");
}
int main(int argc,char** argv) {
    startup_diagnostics();
    search_tests();
    content_cache();
    piece_entry_snapshot();
    if(argc==2)translation_catalog(argv[1]);
    else assert(argc==1);
    char label[128]="Calculate";
    GameString localized={{0},2,7};
    memcpy(localized.data,L"\x8ba1\x7b97",4);
    localized_value(&localized,"AUTO_FURNITURE_CALCULATE",label,sizeof(label));
    assert(!strcmp(label,"\xe8\xae\xa1\xe7\xae\x97"));
    wchar_t english[]=L"Calculate";void* storage=english;
    localized.size=localized.capacity=9;memcpy(localized.data,&storage,8);
    localized_value(&localized,"AUTO_FURNITURE_CALCULATE",label,sizeof(label));
    assert(!strcmp(label,"Calculate"));
    wchar_t missing[]=L"AUTO_FURNITURE_CALCULATE";storage=missing;
    localized.size=localized.capacity=wcslen(missing);memcpy(localized.data,&storage,8);
    localized_value(&localized,"AUTO_FURNITURE_CALCULATE",label,sizeof(label));
    assert(!strcmp(label,"Calculate"));
    localized.size=0;localized_value(&localized,"key",label,sizeof(label));
    assert(!strcmp(label,"Calculate"));
    localized.size=128;localized_value(&localized,"key",label,sizeof(label));
    assert(!strcmp(label,"Calculate"));
    localized.size=4;localized.capacity=1;localized_value(&localized,"key",label,sizeof(label));
    assert(!strcmp(label,"Calculate"));
    localized=(GameString){{0},1,7};
    memcpy(localized.data,L"\xd800",2);localized_value(&localized,"key",label,sizeof(label));
    assert(!strcmp(label,"Calculate"));

    char text[AF_TEXT_BYTES];wchar_t wide[AF_TEXT_BYTES];
    for(int i=0;i<200;i++)wide[i]=0x8ba1;
    wide[100]=0;storage=wide;
    localized=(GameString){{0},100,200};memcpy(localized.data,&storage,8);
    localized_value(&localized,"key",text,sizeof(text));
    assert(strlen(text)==300);
    strcpy(label,"fallback");localized_value(&localized,"key",label,sizeof(label));
    assert(!strcmp(label,"fallback"));
    wide[100]=0x8ba1;wide[200]=0;localized.size=200;
    strcpy(text,"fallback");localized_value(&localized,"key",text,sizeof(text));
    assert(!strcmp(text,"fallback"));

    const char* chinese="\xe8\xae\xa1\xe7\xae\x97";
    for(size_t cap=1;cap<12;cap++) {
        af_copy(text,cap,chinese);
        assert(strlen(text)<cap&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,wide,AF_TEXT_BYTES));
        af_format(text,cap,"%2 / %1",chinese,chinese);
        assert(strlen(text)<cap&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,wide,AF_TEXT_BYTES));
        af_format(text,cap,chinese,NULL,NULL);
        assert(strlen(text)<cap&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,wide,AF_TEXT_BYTES));
    }
    af_format(text,sizeof(text),"%2 / %1 / %1","one","two");
    assert(!strcmp(text,"two / one / one"));
    assert(af_placeholders("%2 / %1 / %1")==0x12);
    assert(af_placeholders("%n")==-1&&af_placeholders("%3")==-1&&af_placeholders("bad %")==-1);
    af_room_label("Floor1_Large",text);assert(!strcmp(text,"Floor 1 Left"));
    af_room_label("Floor1_Small",text);assert(!strcmp(text,"Floor 1 Right"));
    af_room_label("Floor2_Small",text);assert(!strcmp(text,"Floor 2 Left"));
    af_room_label("Floor2_Large",text);assert(!strcmp(text,"Floor 2 Right"));
    af_room_label("Basement0",text);assert(!strcmp(text,"Basement 1"));
    af_room_label("Basement4",text);assert(!strcmp(text,"Basement 5"));
    af_room_label("LargeAttic",text);assert(!strcmp(text,"Attic"));
    af_room_label("Custom_Room",text);assert(!strcmp(text,"Custom Room"));
    af_copy(af_strings[AF_READY],AF_TEXT_BYTES,chinese);
    report("Ready.");af_status(text);assert(!strcmp(text,chinese));
    assert(!strcmp(ui_status,"Ready."));
    ui_return_count=23;af_status(text);assert(!strcmp(text,"Items returned: 23."));
    report("APPLY PASS: verified.");assert(ui_return_count==23);
    report("Searching...");af_status(text);assert(!ui_return_count&&!strcmp(text,"Searching..."));
    report("Diagnostic text");af_status(text);assert(!strcmp(text,"Diagnostic text"));
    memset(af_strings,0,sizeof(af_strings));

    byte owner_memory[0x100]={0},scene[0x500]={0},entity[16]={0};
    byte renderer_memory[0x100]={0},transform[0xb0]={0};
    byte* owner=owner_memory+8;byte* renderer=renderer_memory+8;
    uint64_t gen=7;
    memcpy(owner_memory,&gen,8);memcpy(renderer_memory,&gen,8);
    memcpy(owner+0x18,&(void*){entity},8);memcpy(entity+8,&(void*){scene},8);
    memcpy(renderer+0x40,&(void*){transform},8);
    initialized=2;ui_enabled=1;original_hit=native_hit;
    ui_state.owner=owner;ui_state.scene=scene;ui_state.generation=gen;ui_state.allowed=1;
    owner[0x78]=1;

    reads=hits=0;
    for(int i=0;i<400;i++)assert(ui_hit(NULL)==42);
    printf("Closed panel, 400 hits: %u reads, %u native calls\n",reads,hits);
    assert(reads==0&&hits==400);
    ui_state.modal=1;reads=hits=0;
    assert(ui_hit(NULL)==0&&reads==4&&hits==0);
    scene[0x4b0]=1;
    assert(ui_hit(NULL)==42&&hits==1);
    scene[0x4b0]=0;ui_state.generation++;
    assert(ui_hit(NULL)==42&&hits==2);
    ui_state.generation=gen;ui_state.modal=0;

    Control* c=&ui_state.panel;c->renderer=renderer;c->generation=gen;
    control_show(c,"",1,2,0.5,42);
    assert(renderer[0x51]==1);
    reads=0;control_hide(c);
    assert(renderer[0x51]==0&&reads==2);
    reads=0;control_hide(c);assert(reads==0);
    control_show(c,"",3,4,0.5,42);
    assert(renderer[0x51]==1);
    /* A recycled renderer must not be written through a retained reference. */
    gen++;memcpy(renderer_memory,&gen,8);reads=0;control_hide(c);
    assert(renderer[0x51]==1&&reads==1);
    control_hide(c);assert(reads==1);
    c->generation=gen;control_show(c,"",3,4,0.5,42);
    renderer[15]=1;control_hide(c);assert(renderer[0x51]==1);
    renderer[15]=0;control_show(c,"",3,4,0.5,42);

    static AFLayout start;
    owner[0x78]=0;ui_state.modal=1;assert(plan_begin(&start));
    reads=0;ui_update(owner);
    assert(!renderer[0x51]&&!ui_state.modal&&fake_abandons==1&&reads==7);
    reads=0;
    for(int i=0;i<400;i++)ui_update(owner);
    printf("Inactive UI, 400 updates: %u reads\n",reads);
    assert(reads==2000);
    /* Closing again after a re-open still hides the panel and cancels work. */
    control_show(c,"",1,2,0.5,42);ui_state.modal=1;assert(plan_begin(&start));
    ui_close();assert(!renderer[0x51]&&!ui_state.modal&&fake_abandons==2);
    puts("Auto Furniture UI checks passed.");
    return 0;
}
