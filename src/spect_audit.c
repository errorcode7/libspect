/*
 * spect_audit.c - Libspect Audit Library
 *
 * Implements rtld-audit interface for library loading tracing
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <link.h>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <elf.h>
#include <sys/mman.h>
#include <sys/stat.h>

#include "libspect.h"

/* Max concurrent libs (for search cache) */
#define MAX_LIBS 512

/* Current phase */
static spect_phase_t current_phase = PHASE_INIT;
static spect_phase_t last_tree_phase = PHASE_INIT;

/* Start time */
static uint64_t start_time_us = 0;

/* Output file pointer */
static FILE *output_fp = NULL;

/* Output mode */
typedef enum {
    OUTPUT_TEXT,
    OUTPUT_JSON,
    OUTPUT_TREE
} output_mode_t;

static output_mode_t output_mode = OUTPUT_TEXT;

/* Search cache entry */
typedef struct {
    char name[256];
    spect_search_type_t search_type;
} search_cache_entry_t;

static search_cache_entry_t search_cache[MAX_LIBS];
static int search_cache_count = 0;

/* Depth tracking */
static int current_depth = 0;
static int total_libs = 0;

/*
 * Get timestamp in microseconds
 */
static uint64_t get_timestamp_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/*
 * Convert flag to search type
 */
static spect_search_type_t flag_to_search_type(unsigned int flag)
{
    if (flag & LA_SER_RUNPATH) return SEARCH_RPATH;
    if (flag & LA_SER_LIBPATH) return SEARCH_LD_LIBRARY_PATH;
    if (flag & LA_SER_CONFIG)  return SEARCH_LDCONFIG;
    if (flag & LA_SER_DEFAULT) return SEARCH_DEFAULT;
    return SEARCH_UNKNOWN;
}

/*
 * Cache search type
 */
static void cache_search_type(const char *name, spect_search_type_t type)
{
    if (search_cache_count >= MAX_LIBS) return;
    
    const char *basename = strrchr(name, '/');
    basename = basename ? basename + 1 : name;
    
    for (int i = 0; i < search_cache_count; i++) {
        if (strcmp(search_cache[i].name, basename) == 0) {
            if (type != SEARCH_UNKNOWN) {
                search_cache[i].search_type = type;
            }
            return;
        }
    }
    
    strncpy(search_cache[search_cache_count].name, basename, 
            sizeof(search_cache[0].name) - 1);
    search_cache[search_cache_count].search_type = type;
    search_cache_count++;
}

/*
 * Lookup search type
 */
static spect_search_type_t lookup_search_type(const char *name)
{
    const char *basename = strrchr(name, '/');
    basename = basename ? basename + 1 : name;
    
    for (int i = 0; i < search_cache_count; i++) {
        if (strcmp(search_cache[i].name, basename) == 0) {
            return search_cache[i].search_type;
        }
    }
    return SEARCH_UNKNOWN;
}

/*
 * Output tree node (Streaming)
 */
static void output_tree_node(const char *path, spect_search_type_t search_type, 
                             spect_phase_t phase, uint64_t time_us, int depth)
{
    if (!output_fp) output_fp = stderr;

    /* Print header on phase change or first output */
    if (total_libs == 0 || phase != last_tree_phase) {
        if (total_libs == 0) {
            fprintf(output_fp, "\n=== Dynamic Library Loading Tree ===\n");
        }
        if (phase != last_tree_phase || total_libs == 0) {
            fprintf(output_fp, "\n--- %s ---\n", spect_phase_str(phase));
            last_tree_phase = phase;
        }
    }

    fprintf(output_fp, "[%6lu us] [%-12s] ", 
            time_us, spect_search_type_str(search_type));
    
    for (int d = 0; d < depth; d++) {
        fprintf(output_fp, "│   ");
    }
    if (depth > 0) {
        fprintf(output_fp, "├── ");
    }
    
    fprintf(output_fp, "%s\n", path);
    fflush(output_fp); /* Flush immediately to avoid loss on quick exit */
    
    total_libs++;
}

/*
 * Output event (Text mode)
 */
static void output_event_text(const char *path, const char *name,
                              spect_search_type_t search_type, spect_phase_t phase,
                              uint64_t time_us)
{
    (void)name;
    if (!output_fp) output_fp = stderr;
    
    fprintf(output_fp, "[%6lu us] [%-12s] [%-5s] %s\n",
            time_us - start_time_us,
            spect_search_type_str(search_type),
            spect_phase_str(phase),
            path);
    fflush(output_fp);
}

/*
 * Output event (JSON mode)
 */
static void output_event_json(const char *path, const char *name,
                              spect_search_type_t search_type, spect_phase_t phase,
                              uint64_t time_us)
{
    if (!output_fp) output_fp = stderr;
    
    fprintf(output_fp, 
            "{\"type\":\"lib_loaded\",\"time_us\":%lu,\"name\":\"%s\","
            "\"path\":\"%s\",\"search_type\":\"%s\",\"phase\":\"%s\"}\n",
            time_us - start_time_us,
            name, path,
            spect_search_type_str(search_type),
            spect_phase_str(phase));
    fflush(output_fp);
}

/*
 * Output phase change
 */
static void output_phase_change(spect_phase_t old_phase, spect_phase_t new_phase, uint64_t time_us)
{
    if (!output_fp) output_fp = stderr;
    
    /* Only output explicit phase changes in non-TREE modes, 
       as TREE mode handles them inline in output_tree_node */
    if (output_mode == OUTPUT_TEXT) {
        fprintf(output_fp, "[%6lu us] Phase: %s -> %s\n",
                time_us - start_time_us,
                spect_phase_str(old_phase),
                spect_phase_str(new_phase));
        fflush(output_fp);
    } else if (output_mode == OUTPUT_JSON) {
        fprintf(output_fp,
                "{\"type\":\"phase_change\",\"time_us\":%lu,"
                "\"old\":\"%s\",\"new\":\"%s\"}\n",
                time_us - start_time_us,
                spect_phase_str(old_phase),
                spect_phase_str(new_phase));
        fflush(output_fp);
    }
}

/* ========== LD_AUDIT Interface Implementation ========== */

unsigned int la_version(unsigned int version)
{
    (void)version;
    
    start_time_us = get_timestamp_us();
    output_fp = stderr;
    search_cache_count = 0;
    current_depth = 0;
    total_libs = 0;
    
    const char *fmt = getenv("LIBSPECT_FORMAT");
    if (!fmt) fmt = getenv("DEP_TREE_FORMAT");
    
    if (fmt) {
        if (strcmp(fmt, "json") == 0) {
            output_mode = OUTPUT_JSON;
        } else if (strcmp(fmt, "tree") == 0) {
            output_mode = OUTPUT_TREE;
        }
    }
    
    return LAV_CURRENT;
}

char *la_objsearch(const char *name, uintptr_t *cookie, unsigned int flag)
{
    (void)cookie;
    
    if (!(flag & LA_SER_ORIG)) {
        spect_search_type_t type = flag_to_search_type(flag);
        cache_search_type(name, type);
    }
    
    return (char *)name;
}

unsigned int la_objopen(struct link_map *map, Lmid_t lmid, uintptr_t *cookie)
{
    (void)lmid;
    (void)cookie;
    
    if (!map || !map->l_name || map->l_name[0] == '\0') {
        return LA_FLG_BINDTO | LA_FLG_BINDFROM;
    }
    
    uint64_t time_us = get_timestamp_us();
    const char *path = map->l_name;
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    
    spect_search_type_t search_type = lookup_search_type(path);
    
    if (search_type == SEARCH_UNKNOWN) {
        if (strstr(path, "/plugins/") || strstr(path, "/modules/")) {
            search_type = SEARCH_DLOPEN;
        } else if (strstr(path, "/lib/x86_64-linux-gnu/") || 
                   strstr(path, "/lib64/") ||
                   strstr(path, "/usr/lib/")) {
            search_type = SEARCH_LDCONFIG;
        }
    }
    
    if (output_mode == OUTPUT_TREE) {
        output_tree_node(path, search_type, current_phase, 
                         time_us - start_time_us, current_depth);
    } else if (output_mode == OUTPUT_JSON) {
        output_event_json(path, name, search_type, current_phase, time_us);
    } else {
        output_event_text(path, name, search_type, current_phase, time_us);
    }
    
    return LA_FLG_BINDTO | LA_FLG_BINDFROM;
}

void la_activity(uintptr_t *cookie, unsigned int flag)
{
    (void)cookie;
    
    if (flag == LA_ACT_ADD) {
        current_depth++;
    } else if (flag == LA_ACT_DELETE) {
        if (current_depth > 0) current_depth--;
    } else if (flag == LA_ACT_CONSISTENT) {
        current_depth = 0;
        
        if (current_phase == PHASE_INIT) {
            spect_phase_t old = current_phase;
            current_phase = PHASE_START;
            
            output_phase_change(old, current_phase, get_timestamp_us());
        }
    }
}

uintptr_t la_symbind64(Elf64_Sym *sym, unsigned int ndx,
                       uintptr_t *refcook, uintptr_t *defcook,
                       unsigned int *flags, const char *symname)
{
    (void)ndx;
    (void)refcook;
    (void)defcook;
    (void)flags;
    
    if (symname && strcmp(symname, "main") == 0 && current_phase != PHASE_MAIN) {
        spect_phase_t old = current_phase;
        current_phase = PHASE_MAIN;
        
        output_phase_change(old, current_phase, get_timestamp_us());
    }
    
    return sym->st_value;
}

unsigned int la_objclose(uintptr_t *cookie)
{
    (void)cookie;
    return 0;
}

/* Optional footer, might not print if _exit() is called, but that's acceptable */
__attribute__((destructor))
static void audit_cleanup(void)
{
    if (output_mode == OUTPUT_TREE && total_libs > 0) {
        if (!output_fp) output_fp = stderr;
        fprintf(output_fp, "\nTotal: %d libraries\n", total_libs);
        fflush(output_fp);
    }
}
