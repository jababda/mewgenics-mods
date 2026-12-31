/* Only compiled, never run: search_api.h must work from the mod's C code. */
#include "search_api.h"

int api_from_c(const AFProblem* problem,const AFLayout* current,AFSearchView* view) {
    int started=af_search_begin(problem,current);
    af_search_view(view);
    af_search_stop();
    af_search_abandon();
    return started;
}
