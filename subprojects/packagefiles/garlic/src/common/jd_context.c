#include "common/jd_context.h"

#if defined(_MSC_VER)
__declspec(thread) static jd_context_scope *current_scope;
#else
static _Thread_local jd_context_scope *current_scope;
#endif

bool jd_context_init(jd_context *context)
{
    memset(context, 0, sizeof(*context));
    return pthread_mutex_init(&context->lock, NULL) == 0;
}

void jd_context_fini(jd_context *context)
{
    mem_pool_free(context->path_pool);
    mem_pool_free(context->intern_pool);
    mem_pool_free(context->error_pool);
    pthread_mutex_destroy(&context->lock);
}

void jd_context_enter(jd_context_scope *scope, jd_context *context)
{
    scope->context = context;
    scope->pool = NULL;
    scope->previous = current_scope;
    current_scope = scope;
}

void jd_context_leave(jd_context_scope *scope)
{
    mem_pool_free(scope->pool);
    current_scope = scope->previous;
}

jd_context *jd_context_current(void)
{
    return current_scope->context;
}

jd_context_scope *jd_context_current_scope(void)
{
    return current_scope;
}
