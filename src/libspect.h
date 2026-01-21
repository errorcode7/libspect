/*
 * libspect.h - Dynamic Library Inspector Public Interface
 *
 * Provides event definitions and callback interfaces for library loading tracking
 */

#ifndef LIBSPECT_H
#define LIBSPECT_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Loading Phase
 */
typedef enum {
    PHASE_INIT = 0,     /* ld.so initialization phase */
    PHASE_START,        /* After _start is called */
    PHASE_MAIN          /* After main is called */
} spect_phase_t;

/*
 * Search Type (corresponds to LA_SER_* flags)
 */
typedef enum {
    SEARCH_UNKNOWN = 0,
    SEARCH_RPATH,           /* DT_RPATH / DT_RUNPATH */
    SEARCH_LD_LIBRARY_PATH, /* LD_LIBRARY_PATH environment variable */
    SEARCH_LDCONFIG,        /* /etc/ld.so.cache */
    SEARCH_DEFAULT,         /* /lib, /usr/lib default paths */
    SEARCH_DLOPEN           /* Explicit dlopen (plugins etc.) */
} spect_search_type_t;

/*
 * Event Type
 */
typedef enum {
    EVENT_START = 0,        /* Tracing started */
    EVENT_LIB_SEARCH,       /* Searching for library */
    EVENT_LIB_LOADED,       /* Library loaded */
    EVENT_LIB_CLOSED,       /* Library unloaded */
    EVENT_PHASE_CHANGE,     /* Phase changed */
    EVENT_END               /* Tracing ended */
} spect_event_type_t;

/*
 * Library Information Structure
 */
typedef struct {
    const char *name;           /* Library name (e.g. libc.so.6) */
    const char *path;           /* Full path */
    void *load_address;         /* Load base address */
    spect_search_type_t search_type;  /* Search method */
    spect_phase_t phase;        /* Loading phase */
    uint64_t timestamp_us;      /* Timestamp (microseconds) */
} spect_lib_info_t;

/*
 * Event Structure
 */
typedef struct {
    spect_event_type_t type;
    uint64_t timestamp_us;
    
    union {
        spect_lib_info_t lib;         /* EVENT_LIB_* */
        struct {
            spect_phase_t old_phase;
            spect_phase_t new_phase;
        } phase;                    /* EVENT_PHASE_CHANGE */
    } data;
} spect_event_t;

/*
 * Event Callback Function Type
 */
typedef void (*spect_event_callback_t)(const spect_event_t *event, void *user_data);

/*
 * Search Type to String
 */
static inline const char *spect_search_type_str(spect_search_type_t type) {
    switch (type) {
    case SEARCH_RPATH:           return "RPATH";
    case SEARCH_LD_LIBRARY_PATH: return "LD_LIB_PATH";
    case SEARCH_LDCONFIG:        return "LDCONFIG";
    case SEARCH_DEFAULT:         return "DEFAULT";
    case SEARCH_DLOPEN:          return "DLOPEN";
    default:                     return "UNKNOWN";
    }
}

/*
 * Phase to String
 */
static inline const char *spect_phase_str(spect_phase_t phase) {
    switch (phase) {
    case PHASE_INIT:  return "INIT";
    case PHASE_START: return "START";
    case PHASE_MAIN:  return "MAIN";
    default:          return "UNKNOWN";
    }
}

#ifdef __cplusplus
}
#endif

#endif /* LIBSPECT_H */
