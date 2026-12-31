/* Problem types, placement rules and scoring, shared by the mod and its search.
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
/* Preserve every support and occupied-cell overlap beneath fixed objects. */
static inline void af_fix_dependencies(const AFProblem* p,const AFLayout* layout,unsigned char fixed[AF_ITEMS]) {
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
static inline int af_parse_bound(const char* text,double* value) {
    *value=0;if(!*text)return 0;
    char* end=NULL;*value=strtod(text,&end);
    return end==text||*end||!isfinite(*value)||fabs(*value)>1000000?-1:1;
}
static inline double af_correct_max(double minimum,double maximum) {
    return maximum<=minimum?minimum+1:maximum;
}
/* The bound in a stat's direction is a hard limit and the other bound is a best-effort
   target: Max limits a raised stat and Min targets it; Min limits a lowered stat and Max targets it. */
static inline int af_lowered(const AFProblem* p,int i) {return !!(p->lower&p->selected&(1u<<i));}
static inline double af_over_limit(const AFProblem* p,int i,double value) {
    if(af_lowered(p,i))return (p->targets&(1u<<i))?fmax(0,p->minimum[i]-value):0;
    return (p->caps&(1u<<i))?fmax(0,value-p->maximum[i]):0;
}
static inline int af_has_limit(const AFProblem* p,int i) {
    return !!((af_lowered(p,i)?p->targets:p->caps)&(1u<<i));
}
/* The goal: no limit broken, then least shortfall, then highest total. Only selected stats count. */
static inline int af_allowed(const AFProblem* p,const double stats[AF_STATS]) {
    for(int i=0;i<AF_STATS;i++)if((p->selected&(1u<<i))&&af_over_limit(p,i,stats[i])>0)return 0;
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
        if(gap>0)missing+=(int)ceil(gap);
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
static inline int af_valid_problem(const AFProblem* p) {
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
static inline int af_fits(const AFProblem* p,const unsigned char* grid,const AFShape* s,AFPlacement v) {
    /* Geometry checks also read legacy inverted layouts; the search only creates upright ones. */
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
static inline void af_stamp(const AFProblem* p,unsigned char* grid,const AFShape* s,AFPlacement v) {
    for(int i=0;i<s->count;i++) {
        AFCell c=s->cells[i];
        if(c.value<=2||c.value==5)grid[(v.y+c.y*v.sy)*p->width+v.x+c.x*v.sx]=c.value;
    }
}
/* Dependency order is discovered by repeated placement; unsupported cycles fail, or are left
   out if prune is set. */
static inline int af_rebuild(const AFProblem* p,AFLayout* layout,unsigned char* grid,int prune) {
    unsigned char done[AF_ITEMS]={0};int remaining=0;
    memcpy(grid,p->grid,(size_t)p->width*p->height);memcpy(layout->stats,p->base,sizeof(p->base));layout->used=0;
    for(int i=0;i<p->count;i++)remaining+=!!layout->placement[i].used;
    while(remaining) {
        int progress=0;
        for(int i=0;i<p->count;i++)
            if(layout->placement[i].used&&!done[i]&&af_fits(p,grid,&p->shape[i],layout->placement[i])) {
                af_stamp(p,grid,&p->shape[i],layout->placement[i]);done[i]=1;remaining--;progress++;layout->used++;
                for(int j=0;j<AF_STATS;j++)layout->stats[j]+=p->shape[i].stats[j];
            }
        if(!progress) {
            if(!prune)return 0;
            for(int i=0;i<p->count;i++)if(!done[i])layout->placement[i].used=0;
            break;
        }
    }
    return 1;
}
/* Old builds could turn furniture upside down. A search must not start from those pieces,
   nor from whatever they were holding up. */
static inline void af_drop_inverted(const AFProblem* p,AFLayout* layout,unsigned char* grid) {
    for(int i=0;i<p->count;i++)if(layout->placement[i].sy==-1)layout->placement[i].used=0;
    af_rebuild(p,layout,grid,1);
}
#endif
