/* Problem types, placement rules and the old layout search, shared by the mod and the solver.
   No game pointers, ownership changes, or platform calls. */
#ifndef AF_RULES_H
#define AF_RULES_H
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#define AF_ITEMS 2048
#define AF_CELLS 4096
#define AF_STATS 5
#define AF_ALL_STATS ((1u<<AF_STATS)-1)
#ifndef AF_RANDOM_EVERY
#define AF_RANDOM_EVERY 3
#endif
#ifndef AF_BAND_PERCENT
#define AF_BAND_PERCENT 80
#endif
#ifndef AF_EVALUATIONS
#define AF_EVALUATIONS 100000
#endif
typedef struct { unsigned char x,y,value; } AFCell;
typedef struct {
    AFCell cells[576];
    int count,solid,utility;
    double stats[AF_STATS];
} AFShape;
typedef struct { int x,y,sx,sy,used; } AFPlacement;
typedef struct {
    int width,height,count;
    /* targets: Min set; caps: Max set; lower: selected stats where smaller is better. */
    unsigned selected,targets,caps,lower;
    double minimum[AF_STATS],maximum[AF_STATS],base[AF_STATS];
    unsigned char grid[AF_CELLS];
    AFShape shape[AF_ITEMS];
} AFProblem;
typedef struct {
    AFPlacement placement[AF_ITEMS];
    double stats[AF_STATS];
    int used;
} AFLayout;
typedef struct {
    AFLayout best,trial;
    unsigned char grid[AF_CELLS];
    int order[AF_ITEMS];
    double priority[AF_ITEMS];
    double area_divisor[5][AF_ITEMS];
    /* Pieces with identical cells share a geometry id, so one failed fit covers every copy. */
    int geometry[AF_ITEMS];
    unsigned char needs_surface[AF_ITEMS],makes_surface[AF_ITEMS];
    unsigned failed[AF_ITEMS];
    int (*stop)(void*);
    void* stop_context;
    uint32_t random;
    unsigned iterations;
} AFSearch;
static int af_stopped(const AFSearch* s) {return s&&s->stop&&s->stop(s->stop_context);}
/* Preserve every support and occupied-cell overlap beneath fixed objects. */
static void af_fix_dependencies(const AFProblem* p,const AFLayout* layout,unsigned char fixed[AF_ITEMS]) {
    int changed=1;
    while(changed) {
        changed=0;
        for(int i=0;i<p->count;i++)if(fixed[i]&&layout->placement[i].used) {
            AFPlacement a=layout->placement[i];const AFShape* sa=&p->shape[i];
            for(int j=0;j<p->count;j++)if(!fixed[j]&&layout->placement[j].used) {
                AFPlacement b=layout->placement[j];const AFShape* sb=&p->shape[j];int needed=0;
                for(int ca=0;ca<sa->count&&!needed;ca++) {
                    AFCell ac=sa->cells[ca];if(ac.value==4)continue;
                    int x=a.x+ac.x*a.sx,y=a.y+ac.y*a.sy;
                    for(int cb=0;cb<sb->count;cb++) {
                        AFCell bc=sb->cells[cb];
                        if((ac.value==3?bc.value==2:(bc.value<=2||bc.value==5))&&
                           x==b.x+bc.x*b.sx&&y==b.y+bc.y*b.sy){needed=1;break;}
                    }
                }
                if(needed){fixed[j]=1;changed=1;}
            }
        }
    }
}
static void af_sort(double* values,int n) {
    for(int i=1;i<n;i++)for(int j=i;j>0&&values[j]<values[j-1];j--) {
        double t=values[j];values[j]=values[j-1];values[j-1]=t;
    }
}
static int af_parse_bound(const char* text,double* value) {
    *value=0;if(!*text)return 0;
    char* end=NULL;*value=strtod(text,&end);
    return end==text||*end||!isfinite(*value)||fabs(*value)>1000000?-1:1;
}
static double af_correct_max(double minimum,double maximum) {
    return maximum<=minimum?minimum+1:maximum;
}
/* The bound in a stat's direction is a hard limit and the other bound is a best-effort
   target: Max limits a raised stat and Min targets it; Min limits a lowered stat and Max targets it. */
static int af_lowered(const AFProblem* p,int i) {return !!(p->lower&p->selected&(1u<<i));}
static double af_over_limit(const AFProblem* p,int i,double value) {
    if(af_lowered(p,i))return (p->targets&(1u<<i))?fmax(0,p->minimum[i]-value):0;
    return (p->caps&(1u<<i))?fmax(0,value-p->maximum[i]):0;
}
static double af_short_of_target(const AFProblem* p,int i,double value) {
    if(af_lowered(p,i))return (p->caps&(1u<<i))?fmax(0,value-p->maximum[i]):0;
    return (p->targets&(1u<<i))?fmax(0,p->minimum[i]-value):0;
}
static int af_has_limit(const AFProblem* p,int i) {
    return !!((af_lowered(p,i)?p->targets:p->caps)&(1u<<i));
}
static int af_within_caps(const AFProblem* p,const double stats[AF_STATS]) {
    for(int i=0;i<AF_STATS;i++)if(af_over_limit(p,i,stats[i])>1e-8)return 0;
    return 1;
}
/* The exact solver's goal: no limit broken, then least shortfall, then highest total.
   Only selected stats count. Inline, because the mod does not call these yet. */
static inline int af_allowed(const AFProblem* p,const double stats[AF_STATS]) {
    for(int i=0;i<AF_STATS;i++)if((p->selected&(1u<<i))&&af_over_limit(p,i,stats[i])>1e-8)return 0;
    return 1;
}
/* Whole points still missing. A lowered stat aims for 0 unless a Max is set. */
static inline int af_shortfall(const AFProblem* p,const double stats[AF_STATS]) {
    int missing=0;
    for(int i=0;i<AF_STATS;i++)if(p->selected&(1u<<i)) {
        double gap=0;
        if(af_lowered(p,i))gap=stats[i]-((p->caps&(1u<<i))?p->maximum[i]:0);
        else if(p->targets&(1u<<i))gap=p->minimum[i]-stats[i];
        /* Stats are whole, so a fraction of a target still takes a whole point. */
        if(gap>1e-8)missing+=(int)ceil(gap-1e-8);
    }
    return missing;
}
/* Sum of the raised stats. With none raised, lower is better, so minus the lowered sum. */
static inline int af_total(const AFProblem* p,const double stats[AF_STATS]) {
    double raised=0,lowered=0;int any_raised=0;
    for(int i=0;i<AF_STATS;i++)if(p->selected&(1u<<i)) {
        if(af_lowered(p,i))lowered+=stats[i];
        else {raised+=stats[i];any_raised=1;}
    }
    return (int)lround(any_raised?raised:-lowered);
}
/* Caps, minimum targets, selected stats, then unselected stats. */
static int af_compare(const AFProblem* p,const double a[AF_STATS],const double b[AF_STATS]) {
    double av[AF_STATS],bv[AF_STATS];int n=0;
    for(int i=0;i<AF_STATS;i++)if(af_has_limit(p,i)) {
        av[n]=af_over_limit(p,i,a[i]);bv[n++]=af_over_limit(p,i,b[i]);
    }
    af_sort(av,n);af_sort(bv,n);
    for(int i=n-1;i>=0;i--)if(fabs(av[i]-bv[i])>1e-8)return av[i]<bv[i]?1:-1;
    n=0;
    for(int i=0;i<AF_STATS;i++)if(p->selected&(1u<<i)) {
        av[n]=af_short_of_target(p,i,a[i]);bv[n++]=af_short_of_target(p,i,b[i]);
    }
    af_sort(av,n);af_sort(bv,n);
    for(int i=n-1;i>=0;i--)if(fabs(av[i]-bv[i])>1e-8)return av[i]<bv[i]?1:-1;
    n=0;
    /* Balance selected stats by progress in each one's own direction. */
    for(int i=0;i<AF_STATS;i++)if(p->selected&(1u<<i)) {
        double sign=af_lowered(p,i)?-1:1;av[n]=sign*a[i];bv[n++]=sign*b[i];
    }
    af_sort(av,n);af_sort(bv,n);
    for(int i=0;i<n;i++)if(fabs(av[i]-bv[i])>1e-8)return av[i]>bv[i]?1:-1;
    n=0;
    for(int i=0;i<AF_STATS;i++)if(!(p->selected&(1u<<i))){av[n]=a[i];bv[n++]=b[i];}
    af_sort(av,n);af_sort(bv,n);
    for(int i=0;i<n;i++)if(fabs(av[i]-bv[i])>1e-8)return av[i]>bv[i]?1:-1;
    return 0;
}
static int af_valid_problem(const AFProblem* p) {
    if(p->width<1||p->height<1||p->width>64||p->height>64||p->count<0||p->count>AF_ITEMS||
       !p->selected||(p->selected&~AF_ALL_STATS)||(p->targets&~p->selected)||(p->caps&~p->selected)||
       (p->lower&~p->selected))return 0;
    for(int j=0;j<AF_STATS;j++) {
        if(!isfinite(p->base[j])||!isfinite(p->minimum[j])||fabs(p->minimum[j])>1000000||
           !isfinite(p->maximum[j])||fabs(p->maximum[j])>1000000)return 0;
        if((p->targets&p->caps&(1u<<j))&&p->maximum[j]<=p->minimum[j])return 0;
    }
    for(int i=0;i<p->width*p->height;i++)if(p->grid[i]>8)return 0;
    for(int i=0;i<p->count;i++) {
        const AFShape* s=&p->shape[i];
        if(s->count<1||s->count>576)return 0;
        for(int j=0;j<AF_STATS;j++)if(!isfinite(s->stats[j]))return 0;
        unsigned char seen[576]={0};
        for(int j=0;j<s->count;j++) {
            AFCell c=s->cells[j];
            if(c.x>=24||c.y>=24||c.value<1||c.value>5||seen[c.y*24+c.x]++)return 0;
        }
    }
    return 1;
}
static int af_fits(const AFProblem* p,const unsigned char* grid,const AFShape* s,AFPlacement v) {
    /* Geometry checks also read legacy inverted layouts; search only creates upright ones. */
    if((v.sx!=1&&v.sx!=-1)||(v.sy!=1&&v.sy!=-1))return 0;
    for(int i=0;i<s->count;i++) {
        AFCell c=s->cells[i];int x=v.x+c.x*v.sx,y=v.y+c.y*v.sy;
        if(x<0||x>=p->width||y<0||y>=p->height)return 0;
        unsigned char g=grid[y*p->width+x];
        if(g>=6)return 0;
        if(c.value<=2&&(g==1||g==2||g==5))return 0;
        if(c.value==3&&g!=2)return 0;
        if(c.value==5&&(g==2||g==5))return 0;
    }
    return 1;
}
static void af_stamp(const AFProblem* p,unsigned char* grid,const AFShape* s,AFPlacement v) {
    for(int i=0;i<s->count;i++) {
        AFCell c=s->cells[i];
        if(c.value<=2||c.value==5)grid[(v.y+c.y*v.sy)*p->width+v.x+c.x*v.sx]=c.value;
    }
}
/* Dependency order is discovered by repeated placement; unsupported cycles fail. */
static int af_rebuild_checked(const AFProblem* p,AFLayout* layout,unsigned char* grid,int prune,const AFSearch* search) {
    unsigned char done[AF_ITEMS]={0};int remaining=0;
    memcpy(grid,p->grid,(size_t)p->width*p->height);memcpy(layout->stats,p->base,sizeof(p->base));layout->used=0;
    for(int i=0;i<p->count;i++)remaining+=!!layout->placement[i].used;
    while(remaining) {
        int progress=0;
        for(int i=0;i<p->count;i++) {
            if(!(i%64)&&af_stopped(search))return 0;
            if(layout->placement[i].used&&!done[i]&&af_fits(p,grid,&p->shape[i],layout->placement[i])) {
                af_stamp(p,grid,&p->shape[i],layout->placement[i]);done[i]=1;remaining--;progress++;layout->used++;
                for(int j=0;j<AF_STATS;j++)layout->stats[j]+=p->shape[i].stats[j];
            }
        }
        if(!progress) {
            if(!prune)return 0;
            for(int i=0;i<p->count;i++)if(!done[i])layout->placement[i].used=0;
            break;
        }
    }
    return 1;
}
static int af_rebuild(const AFProblem* p,AFLayout* layout,unsigned char* grid,int prune) {
    return af_rebuild_checked(p,layout,grid,prune,NULL);
}
static uint32_t af_random(AFSearch* s) {
    uint32_t x=s->random;x^=x<<13;x^=x>>17;x^=x<<5;return s->random=x;
}
static int af_start(const AFProblem* p,AFSearch* search,const AFLayout* initial) {
    if(!af_valid_problem(p))return 0;
    memset(search,0,sizeof(*search));search->random=0x9145ab13;
    for(int phase=0;phase<5;phase++)for(int i=0;i<p->count;i++)
        search->area_divisor[phase][i]=pow(fmax(1,p->shape[i].solid),0.3+phase*0.2);
    for(int i=0;i<p->count;i++) {
        const AFShape* a=&p->shape[i];search->geometry[i]=i;
        for(int c=0;c<a->count;c++) {
            if(a->cells[c].value==3)search->needs_surface[i]=1;
            if(a->cells[c].value==2)search->makes_surface[i]=1;
        }
        for(int j=0;j<i;j++)if(search->geometry[j]==j&&p->shape[j].count==a->count&&
            !memcmp(p->shape[j].cells,a->cells,(size_t)a->count*sizeof(AFCell))){search->geometry[i]=j;break;}
    }
    if(initial)search->best=*initial;
    if(!af_rebuild(p,&search->best,search->grid,0))return 0;
    /* Old builds could invert furniture. Do not seed new layouts with those pieces. */
    for(int i=0;i<p->count;i++)if(search->best.placement[i].sy==-1)search->best.placement[i].used=0;
    return af_rebuild(p,&search->best,search->grid,1);
}
static void af_keep(const AFProblem* p,AFSearch* s) {
    int cmp=af_compare(p,s->trial.stats,s->best.stats);
    if(cmp>0||(cmp==0&&s->trial.used<s->best.used))s->best=s->trial;
}
/* Gain in the direction each stat should move: up when raised or unselected, down when lowered. */
static double af_gain(const AFProblem* p,int j,double value) {return af_lowered(p,j)?-value:value;}
/* Mode 0 searches, mode 1 adds utility pieces, mode 2 fills leftover gaps with pieces that only help.
   Spots are scored by how many edges of the piece touch walls, floor, blocked cells or other
   furniture, so pieces pack together and free space stays in one usable area. */
static void af_place(const AFProblem* p,AFSearch* s,int mode) {
    unsigned evaluations=0,surfaces=1;
    /* Copies of the same geometry fail together until a new surface appears. */
    memset(s->failed,0,(size_t)p->count*sizeof(*s->failed));
    signed char edge[576*4][2];
    int progress=1;
    while(progress) {
        progress=0;
        for(int at=0;at<p->count;at++) {
            if(!(at%64)&&af_stopped(s))return;
            int i=s->order[at];if(s->trial.placement[i].used)continue;
            int g=s->geometry[i];
            if(s->failed[g]&&(!s->needs_surface[i]||s->failed[g]==surfaces))continue;
            const AFShape* shape=&p->shape[i];AFPlacement choice={0};unsigned options=0;
            if(mode) {
                if(mode==1?!shape->utility:shape->utility)continue;
                int safe=1,helps=0;
                /* Never work against any stat's direction or cross a limit. */
                for(int j=0;j<AF_STATS;j++) {
                    if(af_gain(p,j,shape->stats[j])<0||af_over_limit(p,j,s->trial.stats[j]+shape->stats[j])>1e-8)safe=0;
                    if(af_gain(p,j,shape->stats[j])>0)helps=1;
                }
                if(!safe||(mode==2&&!helps))continue;
            }
            /* Mode 0 keeps one pass in three random, so restarts still explore unusual layouts. */
            int random=!mode&&s->iterations%AF_RANDOM_EVERY==0;
            int edges=0;
            if(!random) {
                unsigned char mask[24][24]={{0}};
                for(int c=0;c<shape->count;c++)mask[shape->cells[c].y][shape->cells[c].x]=1;
                static const int dir[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
                for(int c=0;c<shape->count;c++) {
                    AFCell cell=shape->cells[c];if(cell.value==3||cell.value==4)continue;
                    for(int d=0;d<4;d++) {
                        int nx=cell.x+dir[d][0],ny=cell.y+dir[d][1];
                        if(nx<0||ny<0||nx>=24||ny>=24||!mask[ny][nx]){edge[edges][0]=(signed char)nx;edge[edges++][1]=(signed char)ny;}
                    }
                }
            }
            int flip=(int)(af_random(s)%2),reverse=(int)(af_random(s)%2),best=-1,complete=1;
            for(int orient=0;orient<2&&complete;orient++) {
                int sx=((orient+flip)&1)?-1:1,sy=1;
                int xmin=-23,xmax=p->width+22,ymin=-23,ymax=p->height+22;
                for(int c=0;c<shape->count;c++) {
                    int dx=shape->cells[c].x*sx,dy=shape->cells[c].y*sy;
                    if(-dx>xmin)xmin=-dx;
                    if(p->width-1-dx<xmax)xmax=p->width-1-dx;
                    if(-dy>ymin)ymin=-dy;
                    if(p->height-1-dy<ymax)ymax=p->height-1-dy;
                }
                for(int y=ymin;y<=ymax&&complete;y++)for(int xx=xmin;xx<=xmax;xx++) {
                    /* Keep a single trial bounded even with huge modded inventories. */
                    if(++evaluations>AF_EVALUATIONS){complete=0;break;}
                    if(!(evaluations%256)&&af_stopped(s))return;
                    int x=reverse?xmax-(xx-xmin):xx;AFPlacement v={x,y,sx,sy,1};
                    if(!af_fits(p,s->grid,shape,v))continue;
                    if(mode) {
                        /* Do not overwrite existing type-1 occupancy with a type-5 overlay. */
                        int overlap=0;
                        for(int c=0;c<shape->count;c++)if(shape->cells[c].value==5&&
                            s->grid[(y+shape->cells[c].y)*p->width+x+shape->cells[c].x*sx]==1)overlap=1;
                        if(overlap)continue;
                    }
                    options++;
                    if(random) {
                        if(!choice.used||af_random(s)%options==0)choice=v;
                        continue;
                    }
                    int score=0;
                    for(int e=0;e<edges;e++) {
                        int ex=x+edge[e][0]*sx,ey=y+edge[e][1];
                        if(ex<0||ey<0||ex>=p->width||ey>=p->height)score++;
                        else {unsigned char cell=s->grid[ey*p->width+ex];score+=cell==1||cell==2||cell>=5;}
                    }
                    if(score>best){best=score;choice=v;options=1;}
                    else if(score==best&&af_random(s)%++options==0)choice=v;
                }
            }
            if(!choice.used) {
                if(complete)s->failed[g]=surfaces;
                if(evaluations>AF_EVALUATIONS)return;
                continue;
            }
            s->trial.placement[i]=choice;af_stamp(p,s->grid,shape,choice);s->trial.used++;progress++;
            if(s->makes_surface[i])surfaces++;
            for(int j=0;j<AF_STATS;j++)s->trial.stats[j]+=shape->stats[j];
            if(mode)s->best=s->trial;else af_keep(p,s);
            if(evaluations>AF_EVALUATIONS)return;
        }
    }
}
/* Stable order preserves the old search's tie breaking and random sequence. */
static int af_order(AFSearch* s,int count) {
    int scratch[AF_ITEMS];
    for(int width=1;width<count;width*=2) {
        if(af_stopped(s))return 0;
        for(int lo=0;lo<count;lo+=2*width) {
            int mid=lo+width<count?lo+width:count,hi=lo+2*width<count?lo+2*width:count;
            int left=lo,right=mid;
            for(int out=lo;out<hi;out++) {
                if(left<mid&&(right==hi||s->priority[s->order[left]]>=s->priority[s->order[right]]))
                    scratch[out]=s->order[left++];
                else scratch[out]=s->order[right++];
            }
        }
        memcpy(s->order,scratch,(size_t)count*sizeof(*scratch));
    }
    return !af_stopped(s);
}
/* ponytail: bounded multi-start/local repair finds good layouts, not a proof of optimality.
   Replace with branch-and-bound only if proven optima become a requirement. */
static void af_step(const AFProblem* p,AFSearch* s) {
    if(af_stopped(s))return;
    memset(&s->trial,0,sizeof(s->trial));
    if(s->iterations%4) {
        s->trial=s->best;
        if(af_random(s)%100<AF_BAND_PERCENT) {
            /* Clear a band of columns and repack it, which scattered removals rarely free up. */
            int span=1+p->width*(int)(20+af_random(s)%50)/100,x0=(int)(af_random(s)%(unsigned)p->width)-span/2;
            for(int i=0;i<p->count;i++)if(s->trial.placement[i].used) {
                AFPlacement v=s->trial.placement[i];const AFShape* shape=&p->shape[i];
                for(int c=0;c<shape->count;c++) {
                    int x=v.x+shape->cells[c].x*v.sx;
                    if(x>=x0&&x<x0+span){s->trial.placement[i].used=0;break;}
                }
            }
        } else {
            unsigned remove=15+af_random(s)%70;
            for(int i=0;i<p->count;i++)if(af_random(s)%100<remove)s->trial.placement[i].used=0;
        }
    }
    if(!af_rebuild_checked(p,&s->trial,s->grid,1,s))return;
    af_keep(p,s);
    double weights[AF_STATS];
    for(int j=0;j<AF_STATS;j++)weights[j]=(p->selected&(1u<<j))?
        (af_lowered(p,j)?-1:1)*(0.1+(af_random(s)%1000)/250.0):0;
    for(int i=0;i<p->count;i++) {
        s->order[i]=i;double value=0;
        for(int j=0;j<AF_STATS;j++)value+=p->shape[i].stats[j]*weights[j];
        /* Fresh starts also explore orders that raw stat value would always reject. */
        s->priority[i]=s->iterations%4?value/s->area_divisor[s->iterations%5][i]:0;
        s->priority[i]+=(af_random(s)%1000)*0.003;
    }
    if(!af_order(s,p->count))return;
    af_place(p,s,0);
    s->iterations++;
}
/* Last pass: try every unused non-utility piece that raises some stat and lowers none,
   best value per cell first, in the tightest spot left. Adds only, so Best found never gets worse. */
static void af_fill_gaps(const AFProblem* p,AFSearch* s) {
    if(af_stopped(s))return;
    if(!af_within_caps(p,s->best.stats))return;
    s->trial=s->best;
    if(!af_rebuild_checked(p,&s->trial,s->grid,0,s))return;
    for(int i=0;i<p->count;i++) {
        double value=0;
        for(int j=0;j<AF_STATS;j++)value+=af_gain(p,j,p->shape[i].stats[j])*((p->selected&(1u<<j))?10:1);
        s->order[i]=i;s->priority[i]=value/fmax(1,p->shape[i].solid);
    }
    if(!af_order(s,p->count))return;
    af_place(p,s,2);
}
static void af_fill_utilities(const AFProblem* p,AFSearch* s) {
    if(af_stopped(s))return;
    if(!af_within_caps(p,s->best.stats))return;
    s->trial=s->best;
    if(!af_rebuild_checked(p,&s->trial,s->grid,0,s))return;
    for(int i=0;i<p->count;i++)s->order[i]=i;
    /* Add only: keep every optimized placement and use the same native shape rules. */
    af_place(p,s,1);
}
#endif
