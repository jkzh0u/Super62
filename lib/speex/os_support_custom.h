/* One block of memory: the decoder's state, cleared (core/voicePrompts.c) */
#define OVERRIDE_SPEEX_ALLOC
#define OVERRIDE_SPEEX_ALLOC_SCRATCH
#define OVERRIDE_SPEEX_REALLOC
#define OVERRIDE_SPEEX_FREE
#define OVERRIDE_SPEEX_FREE_SCRATCH
#define OVERRIDE_SPEEX_FATAL
#define OVERRIDE_SPEEX_WARNING
#define OVERRIDE_SPEEX_WARNING_INT
#define OVERRIDE_SPEEX_NOTIFY
void *vp_speexMemory(int size);
#define speex_alloc(size) vp_speexMemory(size)
#define speex_alloc_scratch(size) vp_speexMemory(size)
#define speex_realloc(ptr, size) NULL
#define speex_free(ptr) ((void)(ptr))
#define speex_free_scratch(ptr) ((void)(ptr))
#define speex_fatal(str) ((void)0)
#define speex_warning(str) ((void)0)
#define speex_warning_int(str, val) ((void)0)
#define speex_notify(str) ((void)0)
#define _speex_fatal(str, file, line) ((void)0)
