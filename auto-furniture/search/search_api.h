/* The search as the mod's C code sees it. Call these from one thread, the game's: none of them
   waits for a search, and none lets an error out. */
#pragma once
/* rules.h also holds functions this file's users may not call, which clang would report. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../rules.h"
#pragma GCC diagnostic pop

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int running,has_layout,failed;   /* failed: out of memory or another error; the best layout is kept */
    int progress;                    /* 0 to 1000 */
    unsigned layouts;                /* counts new best layouts, so the panel can spot one */
    int shortfall,total;
    AFLayout best;                   /* checked with af_rebuild; stats and used filled in */
} AFSearchView;                      /* about 40 KB: keep it off the stack */

/* Abandons any earlier search, copies both arguments and starts searching in the background.
   Returns 0 if it could not start. */
int  af_search_begin(const AFProblem* problem,const AFLayout* current);
void af_search_stop(void);      /* finish now, keep the best layout */
void af_search_abandon(void);   /* finish now, drop everything */
/* All zero if there is no search. */
void af_search_view(AFSearchView* view);

#ifdef __cplusplus
}
#endif
