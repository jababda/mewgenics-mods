#include "solver.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
static int stop_calls,stop_after;
static int stop_search(void* unused) {(void)unused;return ++stop_calls>=stop_after;}
static void performance_regressions(AFProblem* p,AFSearch* s) {
    int expected[AF_ITEMS];
    for(int mode=0;mode<3;mode++) {
        for(int i=0;i<AF_ITEMS;i++) {
            expected[i]=s->order[i]=i;s->priority[i]=mode==0?i:mode==1?-i:(i*37)%17;
        }
        for(int i=1;i<AF_ITEMS;i++)for(int j=i;j>0&&s->priority[expected[j]]>s->priority[expected[j-1]];j--) {
            int t=expected[j];expected[j]=expected[j-1];expected[j-1]=t;
        }
        assert(af_order(s,AF_ITEMS)&&!memcmp(expected,s->order,sizeof(expected)));
    }
    assert(af_order(s,0)&&af_order(s,1));
    memset(p,0,sizeof(*p));p->width=p->height=64;p->count=1;p->selected=1;
    memset(p->grid,6,sizeof(p->grid));
    p->shape[0].count=p->shape[0].solid=1;p->shape[0].cells[0]=(AFCell){0,0,1};
    p->shape[0].stats[0]=1;p->shape[0].utility=1;
    assert(af_start(p,s,NULL));
    for(int phase=0;phase<5;phase++)assert(s->area_divisor[phase][0]==pow(1,0.3+phase*0.2));
    AFLayout best=s->best;
    s->stop=stop_search;s->stop_context=NULL;
    stop_calls=0;stop_after=1;af_step(p,s);assert(stop_calls==1&&s->iterations==0);
    stop_calls=0;stop_after=4;af_step(p,s);
    assert(stop_calls==4&&!memcmp(&best,&s->best,sizeof(best)));
    /* Stop inside a utility placement scan, rather than waiting for its 100,000-evaluation cap. */
    stop_calls=0;stop_after=3;af_fill_utilities(p,s);
    assert(stop_calls==3&&!memcmp(&best,&s->best,sizeof(best)));
    /* An interrupted dependency rebuild must not publish its partially accumulated stats. */
    s->trial=best;s->trial.placement[0]=(AFPlacement){0,0,1,1,1};
    stop_calls=0;stop_after=1;assert(!af_rebuild_checked(p,&s->trial,s->grid,1,s));
    assert(!memcmp(&best,&s->best,sizeof(best)));
    s->stop=NULL;p->grid[0]=0;af_fill_utilities(p,s);
    assert(s->best.used==1&&af_rebuild(p,&s->best,s->grid,0));
    memset(p,0,sizeof(*p));p->width=p->height=1;p->count=1;p->selected=1;
    p->shape[0].count=1;p->shape[0].solid=7;p->shape[0].cells[0]=(AFCell){0,0,1};
    assert(af_start(p,s,NULL));
    for(int phase=0;phase<5;phase++)assert(s->area_divisor[phase][0]==pow(7,0.3+phase*0.2));
    memset(p,0,sizeof(*p));memset(s,0,sizeof(*s));
    puts("PASS: stable sort matches old ordering for 2048 items; cancellation preserves valid best; area cache refreshes");
}
/* Lowered stats: smaller is better; Min is the hard limit and Max the best-effort target. */
static void one_cell_room(AFProblem* p,int count,unsigned selected) {
    memset(p,0,sizeof(*p));p->width=count;p->height=1;p->count=count;p->selected=selected;
    for(int i=0;i<count;i++) {
        p->shape[i].count=p->shape[i].solid=1;p->shape[i].cells[0]=(AFCell){0,0,1};
    }
}
static void run(AFProblem* p,AFSearch* s) {assert(af_start(p,s,NULL));for(int i=0;i<200;i++)af_step(p,s);}
static void lower_direction(AFProblem* p,AFSearch* s) {
    /* A fighting room: lower Comfort picks the most negative pieces and leaves positive ones out. */
    one_cell_room(p,4,1);p->lower=1;
    p->shape[0].stats[0]=-3;p->shape[1].stats[0]=-2;p->shape[2].stats[0]=4;p->shape[3].stats[0]=0;
    p->shape[3].stats[1]=7; /* Unselected stats still break ties upward. */
    run(p,s);
    assert(s->best.stats[0]==-5&&s->best.stats[1]==7);
    assert(s->best.placement[0].used&&s->best.placement[1].used&&!s->best.placement[2].used);
    /* Raising the same room ignores the negative pieces. */
    p->lower=0;run(p,s);assert(s->best.stats[0]==4);
    /* Min is a hard floor for a lowered stat. */
    p->lower=1;p->targets=1;p->minimum[0]=-4;run(p,s);
    assert(s->best.stats[0]==-3&&af_within_caps(p,s->best.stats));
    double below[AF_STATS]={-5},at[AF_STATS]={-4},above[AF_STATS]={2};
    assert(!af_within_caps(p,below)&&af_within_caps(p,at)&&af_within_caps(p,above));
    assert(af_compare(p,at,below)>0&&af_compare(p,at,above)>0);
    /* Max is a best-effort target: missing it is worse than meeting it, but not a limit. */
    p->targets=0;p->caps=1;p->maximum[0]=-10;
    assert(af_within_caps(p,above));
    double near[AF_STATS]={-5},far[AF_STATS]={-1};assert(af_compare(p,near,far)>0);
    run(p,s);assert(s->best.stats[0]==-5);
    /* Base stats from fixed furniture count toward the floor. */
    p->caps=0;p->targets=1;p->minimum[0]=1;p->base[0]=3;run(p,s);
    assert(s->best.stats[0]==1&&af_within_caps(p,s->best.stats));
    /* Like a Max when raising, an unreachable floor is repaired first, even by adding positive pieces. */
    p->minimum[0]=6;run(p,s);assert(s->best.stats[0]==7&&af_within_caps(p,s->best.stats));
    p->base[0]=0;p->targets=0;
    /* A Min set when raising is never a limit, so negative bounds are valid inputs. */
    p->lower=0;p->targets=1;p->minimum[0]=-2;run(p,s);assert(s->best.stats[0]==4);
    p->targets=p->caps=1;p->minimum[0]=-6;p->maximum[0]=-1;assert(af_start(p,s,NULL));
    p->maximum[0]=-6;assert(!af_start(p,s,NULL));
    p->maximum[0]=-1000001;assert(!af_start(p,s,NULL));
    /* lower must be a subset of selected. */
    p->targets=p->caps=0;p->lower=2;assert(!af_start(p,s,NULL));
    /* Mixed: raise Health, lower Comfort. Each moves in its own direction. */
    one_cell_room(p,4,5);p->lower=1;
    p->shape[0].stats[0]=-2;p->shape[0].stats[2]=1;
    p->shape[1].stats[0]=3;p->shape[1].stats[2]=5;
    p->shape[2].stats[0]=-1;
    p->shape[3].stats[2]=-4;
    run(p,s);
    assert(s->best.placement[0].used&&s->best.placement[2].used&&!s->best.placement[3].used);
    assert(s->best.stats[0]<=0);
    /* Utility fill never adds a piece that raises a lowered stat. */
    one_cell_room(p,3,1);p->lower=1;p->shape[0].stats[0]=-1;
    run(p,s);AFLayout best=s->best;assert(best.used==1);
    p->shape[1].utility=p->shape[2].utility=1;p->shape[1].stats[0]=1;p->shape[2].stats[1]=-1;
    af_fill_utilities(p,s);assert(s->best.used==1&&!memcmp(&s->best,&best,sizeof(best)));
    p->shape[1].stats[0]=-1;p->shape[2].stats[1]=0;
    af_fill_utilities(p,s);assert(s->best.used==3&&s->best.stats[0]==-2);
    memset(p,0,sizeof(*p));memset(s,0,sizeof(*s));
    puts("PASS: lowered stats, hard Min floor, best-effort Max target, negative bounds, mixed directions, utility fill direction");
}
/* Packing: tight spots, shared failures for copies, supports appearing later, and the gap fill. */
static void packing(AFProblem* p,AFSearch* s) {
    /* Five 2-wide floor pieces fill a 10-wide floor only if none leaves a 1-cell gap. */
    memset(p,0,sizeof(*p));p->width=10;p->height=3;p->count=5;p->selected=1;
    for(int x=0;x<10;x++)p->grid[2*10+x]=2;
    for(int i=0;i<5;i++) {
        AFShape* a=&p->shape[i];a->stats[0]=1;
        for(int x=0;x<2;x++){a->cells[a->count++]=(AFCell){(unsigned char)x,0,1};a->cells[a->count++]=(AFCell){(unsigned char)x,1,3};}
        a->solid=2;
    }
    run(p,s);assert(s->best.used==5&&s->best.stats[0]==5&&af_rebuild(p,&s->best,s->grid,0));
    /* Contact scoring puts a lone piece against a wall, never in open floor. */
    for(int seed=1;seed<40;seed++) {
        p->count=1;assert(af_start(p,s,NULL));s->random=(uint32_t)seed*2654435761u|1;
        memset(&s->trial,0,sizeof(s->trial));assert(af_rebuild_checked(p,&s->trial,s->grid,1,NULL));
        s->iterations=1;s->order[0]=0;af_place(p,s,0);
        assert(s->trial.used==1);
        int left=s->trial.placement[0].x+(s->trial.placement[0].sx<0?-1:0);
        assert(left==0||left==8);
    }
    /* A piece that needs a surface is retried once a table makes one, even after a failed copy. */
    memset(p,0,sizeof(*p));p->width=3;p->height=4;p->count=3;p->selected=1;
    for(int i=0;i<2;i++) {
        AFShape* cup=&p->shape[i];cup->stats[0]=5;cup->solid=1;cup->count=2;
        cup->cells[0]=(AFCell){0,0,1};cup->cells[1]=(AFCell){0,1,3};
    }
    AFShape* table=&p->shape[2];table->stats[0]=1;table->solid=6;
    for(int x=0;x<3;x++) {
        table->cells[table->count++]=(AFCell){(unsigned char)x,0,2};
        table->cells[table->count++]=(AFCell){(unsigned char)x,1,1};
    }
    assert(af_start(p,s,NULL)&&s->geometry[1]==0&&s->geometry[2]==2&&s->needs_surface[0]&&s->makes_surface[2]);
    memset(&s->trial,0,sizeof(s->trial));assert(af_rebuild_checked(p,&s->trial,s->grid,1,NULL));
    s->order[0]=0;s->order[1]=1;s->order[2]=2;s->iterations=1;af_place(p,s,0);
    assert(s->trial.used==3&&s->trial.stats[0]==11);
    /* Gap fill adds pieces that only help, skips pieces that hurt or add nothing, and keeps limits. */
    memset(p,0,sizeof(*p));p->width=4;p->height=1;p->count=4;p->selected=1;
    for(int i=0;i<4;i++){p->shape[i].count=p->shape[i].solid=1;p->shape[i].cells[0]=(AFCell){0,0,1};}
    p->shape[0].stats[0]=3;p->shape[1].stats[1]=2;p->shape[2].stats[0]=4;p->shape[2].stats[2]=-1;
    assert(af_start(p,s,NULL));af_fill_gaps(p,s);
    assert(s->best.used==2&&s->best.placement[0].used&&s->best.placement[1].used&&
           !s->best.placement[2].used&&!s->best.placement[3].used&&af_rebuild(p,&s->best,s->grid,0));
    AFLayout filled=s->best;af_fill_gaps(p,s);assert(!memcmp(&filled,&s->best,sizeof(filled)));
    p->caps=1;p->maximum[0]=2;assert(af_start(p,s,NULL));af_fill_gaps(p,s);
    assert(s->best.used==1&&s->best.placement[1].used);
    p->caps=0;p->lower=1;assert(af_start(p,s,NULL));af_fill_gaps(p,s);
    assert(s->best.used==1&&s->best.placement[1].used);
    /* Utility pieces stay with the utility fill. */
    p->lower=0;p->shape[0].utility=1;assert(af_start(p,s,NULL));af_fill_gaps(p,s);
    assert(!s->best.placement[0].used&&s->best.placement[1].used);
    /* A crowded inventory of copies that cannot fit is skipped after one try per geometry. */
    memset(p,0,sizeof(*p));p->width=p->height=64;p->count=AF_ITEMS;p->selected=1;
    for(int i=0;i<AF_ITEMS;i++) {
        AFShape* a=&p->shape[i];a->stats[0]=1;a->solid=a->count=1;a->cells[0]=(AFCell){0,0,3};
    }
    p->shape[AF_ITEMS-1].cells[0].value=1;
    assert(af_start(p,s,NULL));af_step(p,s);assert(s->best.used==1&&s->best.placement[AF_ITEMS-1].used);
    memset(p,0,sizeof(*p));memset(s,0,sizeof(*s));
    puts("PASS: tight packing, wall contact, shared geometry failures, late supports, gap fill direction, limits and utilities, crowded inventories");
}
int main(void) {
    AFProblem* p=calloc(1,sizeof(*p));AFSearch* s=calloc(1,sizeof(*s));assert(p&&s);
    performance_regressions(p,s);
    p->selected=7;
    double a[AF_STATS]={90,45,30,0},b[AF_STATS]={60,45,30,999},c[AF_STATS]={60,50,40,0};
    assert(af_compare(p,a,b)>0&&af_compare(p,c,a)>0);
    p->targets=1;p->minimum[0]=80;
    assert(af_compare(p,a,c)>0);
    p->minimum[0]=0;assert(af_compare(p,c,a)>0);
    p->width=4;p->height=3;p->count=3;p->selected=3;p->targets=0;
    for(int x=0;x<4;x++)p->grid[x]=2;
    for(int i=0;i<3;i++) {
        p->shape[i].count=2;p->shape[i].solid=1;
        p->shape[i].cells[0]=(AFCell){0,0,3};p->shape[i].cells[1]=(AFCell){0,1,1};
    }
    p->shape[0].stats[0]=10;p->shape[1].stats[1]=5;p->shape[2].stats[1]=4;
    assert(af_start(p,s,NULL));
    for(int i=0;i<30;i++)af_step(p,s);
    assert(s->best.used==3&&s->best.stats[0]==10&&s->best.stats[1]==9);
    assert(af_rebuild(p,&s->best,s->grid,0));
    assert(!af_fits(p,p->grid,&p->shape[0],(AFPlacement){0,1,1,1,1}));
    assert(!af_fits(p,p->grid,&p->shape[0],(AFPlacement){0,0,1,-1,1}));
    p->grid[4]=6;assert(!af_fits(p,p->grid,&p->shape[0],(AFPlacement){0,0,1,1,1}));
    p->grid[4]=1;p->shape[0].cells[1].value=5;
    assert(af_fits(p,p->grid,&p->shape[0],(AFPlacement){0,0,1,1,1}));
    p->grid[4]=2;assert(!af_fits(p,p->grid,&p->shape[0],(AFPlacement){0,0,1,1,1}));
    AFLayout pinned={0};unsigned char fixed[AF_ITEMS]={0};
    p->shape[0].count=p->shape[1].count=p->shape[2].count=1;
    p->shape[0].cells[0]=(AFCell){0,0,3};p->shape[1].cells[0]=(AFCell){0,0,2};
    p->shape[2].cells[0]=(AFCell){0,0,1};
    pinned.placement[0]=pinned.placement[1]=(AFPlacement){1,1,1,1,1};
    pinned.placement[2]=(AFPlacement){2,1,1,1,1};fixed[0]=1;
    af_fix_dependencies(p,&pinned,fixed);assert(fixed[1]&&!fixed[2]);
    p->minimum[0]=NAN;assert(!af_start(p,s,NULL));
    memset(p,0,sizeof(*p));p->width=2;p->height=2;p->count=3;p->selected=3;p->targets=1;p->minimum[0]=16;
    p->grid[0]=p->grid[1]=2;
    for(int i=0;i<3;i++) {
        p->shape[i].count=2;p->shape[i].solid=1;
        p->shape[i].cells[0]=(AFCell){0,0,3};p->shape[i].cells[1]=(AFCell){0,1,1};
        p->shape[i].stats[0]=i?8:20;p->shape[i].stats[1]=i?8:0;
    }
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[0]==16&&s->best.stats[1]==16);
    p->targets=3;p->minimum[0]=p->minimum[1]=100;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[0]==16&&s->best.stats[1]==16);
    memset(p,0,sizeof(*p));p->width=4;p->height=2;p->count=4;p->selected=3;
    for(int x=0;x<4;x++)p->grid[x]=2;
    for(int i=0;i<4;i++) {
        p->shape[i].count=2;p->shape[i].solid=1;
        p->shape[i].cells[0]=(AFCell){0,0,3};p->shape[i].cells[1]=(AFCell){0,1,1};
        p->shape[i].stats[i]=5;
    }
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.used==4);
    for(int i=0;i<4;i++)assert(s->best.stats[i]==5);
    double filled[AF_STATS]={5,5,5,5},sacrifice[AF_STATS]={4,5,100,100},empty[AF_STATS]={5,5,0,0};
    assert(af_compare(p,filled,empty)>0&&af_compare(p,filled,sacrifice)>0);
    assert(af_rebuild(p,&s->best,s->grid,0));
    double value;
    assert(af_parse_bound("",&value)==0&&af_parse_bound("0",&value)==1&&value==0);
    assert(af_parse_bound("12.5",&value)==1&&value==12.5);
    assert(af_parse_bound(".",&value)==-1&&af_parse_bound("-",&value)==-1);
    assert(af_parse_bound("-1",&value)==1&&value==-1&&af_parse_bound("-1000001",&value)==-1);
    assert(af_parse_bound("nan",&value)==-1&&af_parse_bound("inf",&value)==-1);
    assert(af_parse_bound("1000001",&value)==-1&&af_parse_bound("5junk",&value)==-1);
    assert(af_correct_max(10,5)==11&&af_correct_max(10,10)==11&&af_correct_max(0,0)==1);
    assert(af_correct_max(10,12)==12&&af_correct_max(999999,0)==1000000);
    p->caps=1;p->maximum[0]=0;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[0]==0&&s->best.stats[1]==5&&af_within_caps(p,s->best.stats));
    p->caps=0;assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[0]==5);
    p->caps=1;p->maximum[0]=4;p->targets=1;p->minimum[0]=3;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[0]==0&&af_within_caps(p,s->best.stats));
    p->base[0]=6;assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(!af_within_caps(p,s->best.stats));
    p->maximum[0]=3;assert(!af_start(p,s,NULL));
    p->maximum[0]=NAN;assert(!af_start(p,s,NULL));
    p->maximum[0]=4;p->caps=4;assert(!af_start(p,s,NULL));
    memset(p,0,sizeof(*p));p->width=1;p->height=1;p->count=2;p->selected=16;
    for(int i=0;i<2;i++) {
        p->shape[i].count=p->shape[i].solid=1;p->shape[i].cells[0]=(AFCell){0,0,1};
    }
    p->shape[0].stats[4]=8;p->shape[1].stats[0]=100;p->shape[1].stats[4]=3;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[4]==8&&s->best.stats[0]==0);
    p->targets=p->caps=16;p->minimum[4]=2;p->maximum[4]=4;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[4]==3&&af_within_caps(p,s->best.stats));
    p->base[4]=5;assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(!af_within_caps(p,s->best.stats));
    p->base[4]=NAN;assert(!af_start(p,s,NULL));p->base[4]=0;
    p->shape[0].stats[4]=NAN;assert(!af_start(p,s,NULL));p->shape[0].stats[4]=8;
    p->selected=32;assert(!af_start(p,s,NULL));
    p->selected=AF_ALL_STATS;p->targets=p->caps=0;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.stats[4]==3&&s->best.stats[0]==100);
    /* Only an upside-down L fits this room; it must remain in inventory. */
    memset(p,0,sizeof(*p));p->width=p->height=2;p->count=1;p->selected=1;
    p->grid[0]=6;p->shape[0].count=p->shape[0].solid=3;p->shape[0].stats[0]=10;
    p->shape[0].cells[0]=(AFCell){0,0,1};p->shape[0].cells[1]=(AFCell){1,0,1};
    p->shape[0].cells[2]=(AFCell){0,1,1};
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.used==0);
    AFLayout legacy={0};legacy.placement[0]=(AFPlacement){1,1,-1,-1,1};
    assert(af_start(p,s,&legacy)&&s->best.used==0);
    for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.used==0&&legacy.placement[0].used&&legacy.placement[0].sy==-1);
    /* The upright horizontal mirror is still available. */
    p->grid[0]=0;p->grid[2]=6;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.used==1&&s->best.placement[0].sx==-1&&s->best.placement[0].sy==1);
    /* Removing a legacy inverted support also removes its dependent seed. */
    memset(p,0,sizeof(*p));p->width=1;p->height=2;p->count=2;p->selected=1;
    p->shape[0].count=p->shape[0].solid=1;p->shape[0].cells[0]=(AFCell){0,0,2};
    p->shape[1].count=2;p->shape[1].solid=1;p->shape[1].stats[0]=5;
    p->shape[1].cells[0]=(AFCell){0,0,3};p->shape[1].cells[1]=(AFCell){0,1,1};
    memset(&legacy,0,sizeof(legacy));legacy.placement[0]=(AFPlacement){0,0,1,-1,1};
    legacy.placement[1]=(AFPlacement){0,0,1,1,1};
    assert(af_start(p,s,&legacy)&&s->best.used==0);
    for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.used==2&&s->best.placement[0].sy==1&&s->best.placement[1].sy==1);
    /* Appeal search drops zero-stat boxes; the final pass fills gaps without moving its result. */
    memset(p,0,sizeof(*p));p->width=3;p->height=1;p->count=4;p->selected=16;
    p->targets=p->caps=16;p->minimum[4]=4;p->maximum[4]=6;
    for(int i=0;i<4;i++) {
        p->shape[i].count=p->shape[i].solid=1;p->shape[i].cells[0]=(AFCell){0,0,1};
    }
    p->shape[0].stats[4]=5;
    assert(af_start(p,s,NULL));for(int i=0;i<100;i++)af_step(p,s);
    assert(s->best.used==1&&s->best.stats[4]==5);
    AFLayout optimized=s->best;
    af_fill_utilities(p,s);assert(s->best.used==1); /* Disabled/non-utility pieces stay unused. */
    p->shape[1].utility=p->shape[2].utility=1;
    af_fill_utilities(p,s);
    assert(s->best.used==3&&s->best.placement[1].used&&s->best.placement[2].used&&!s->best.placement[3].used);
    assert(!memcmp(s->best.stats,optimized.stats,sizeof(optimized.stats)));
    assert(!memcmp(&s->best.placement[0],&optimized.placement[0],sizeof(AFPlacement)));
    assert(af_within_caps(p,s->best.stats)&&af_rebuild(p,&s->best,s->grid,0));
    af_fill_utilities(p,s);assert(s->best.used==3); /* No duplicates. */
    /* Utility fill cannot lower an unselected stat, exceed Max, or displace the optimized item. */
    s->best=optimized;p->shape[1].stats[0]=-1;p->shape[2].stats[4]=2;
    af_fill_utilities(p,s);assert(s->best.used==1);
    p->shape[1].stats[0]=0;p->shape[2].stats[4]=0;p->width=1;
    optimized.placement[0].x=0;s->best=optimized;
    af_fill_utilities(p,s);assert(s->best.used==1&&s->best.placement[0].used);
    /* A utility support can enable another utility on the next pass; reserved cells stay blocked. */
    memset(p,0,sizeof(*p));p->width=2;p->height=2;p->count=2;p->selected=16;
    p->grid[1]=p->grid[3]=6;
    p->shape[0].utility=p->shape[1].utility=1;
    p->shape[0].count=2;p->shape[0].solid=1;
    p->shape[0].cells[0]=(AFCell){0,0,3};p->shape[0].cells[1]=(AFCell){0,1,1};
    p->shape[1].count=p->shape[1].solid=1;p->shape[1].cells[0]=(AFCell){0,0,2};
    assert(af_start(p,s,NULL));af_fill_utilities(p,s);
    assert(s->best.used==2&&af_rebuild(p,&s->best,s->grid,0));
    for(int i=0;i<2;i++)assert(s->best.placement[i].sy==1&&s->best.placement[i].x==0);
    /* A newly filled overlay must not change the occupancy precedence of existing pieces. */
    memset(p,0,sizeof(*p));p->width=p->height=1;p->count=2;p->selected=16;
    p->shape[0].count=p->shape[1].count=p->shape[0].solid=p->shape[1].solid=1;
    p->shape[0].utility=1;p->shape[0].cells[0]=(AFCell){0,0,5};
    p->shape[1].stats[4]=5;p->shape[1].cells[0]=(AFCell){0,0,1};
    memset(&optimized,0,sizeof(optimized));optimized.placement[1]=(AFPlacement){0,0,1,1,1};
    assert(af_start(p,s,&optimized));af_fill_utilities(p,s);
    assert(s->best.used==1&&af_rebuild(p,&s->best,s->grid,0));
    p->width=2;af_fill_utilities(p,s);
    assert(s->best.used==2&&s->best.placement[0].x==1&&af_rebuild(p,&s->best,s->grid,0));
    lower_direction(p,s);
    packing(p,s);
    free(s);free(p);puts("PASS: five-stat scoring, Appeal targets/caps, empty/zero, range correction, scarcity, secondary fill, utility gap fill, support, bounds, reserved cells, overlap, input validation, horizontal-only flips, legacy inverted layouts");
}
