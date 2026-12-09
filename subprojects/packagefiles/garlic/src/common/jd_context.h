#ifndef GARLIC_CONTEXT_H
#define GARLIC_CONTEXT_H

#include "common/jd_progress.h"
#include "libs/memory/mem_pool.h"

struct hashmap;

enum {
    JD_EXPAND_STAT_COUNT = 5,
    JD_SYNC_STAT_COUNT = 9,
    JD_EMPTY_IF_STAT_COUNT = 8,
    JD_EXCEPTION_TIMING_COUNT = 24,
};

typedef struct jd_context {
    pthread_mutex_t lock;
    jd_progress_fn progress;
    mem_pool *path_pool;
    struct hashmap *claimed_paths;
    struct hashmap *resolved_paths;
    mem_pool *intern_pool;
    struct hashmap *interned;
    mem_pool *error_pool;
    long output_failures;
    int output_errno;
    string first_failed_path;
    int shared_suffix_copies;
    int empty_if_promoted;
    int nested_if_merged;
    int branch_target_shared;
    int empty_if_left[JD_EMPTY_IF_STAT_COUNT];
    const char *empty_if_left_name[JD_EMPTY_IF_STAT_COUNT];
    int expand_stat[JD_EXPAND_STAT_COUNT];
    int sync_stat[JD_SYNC_STAT_COUNT];
    struct {
        double ms;
        const char *name;
    } exception_timings[JD_EXCEPTION_TIMING_COUNT];
    int exception_timing_count;
} jd_context;

/* A binding is temporary. Each worker has its own scratch pool and points
 * at the instance that owns the state shared by that job. */
typedef struct jd_context_scope {
    jd_context *context;
    mem_pool *pool;
    struct jd_context_scope *previous;
} jd_context_scope;

bool jd_context_init(jd_context *context);
void jd_context_fini(jd_context *context);
void jd_context_enter(jd_context_scope *scope, jd_context *context);
void jd_context_leave(jd_context_scope *scope);
jd_context *jd_context_current(void);
jd_context_scope *jd_context_current_scope(void);

#endif
