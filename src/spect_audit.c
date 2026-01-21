/*
 * spect_audit.c - Libspect Audit Library
 *
 * Implements rtld-audit interface with Hybrid Tree Reconstruction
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
#include <libgen.h>
#include <limits.h>

#include "libspect.h"

#define MAX_LIBS 1024
#define MAX_CHILDREN 64

/* External helper from spect_elf.c */
extern int spect_get_needed_libs(const char *path, char needed_list[][256], int max_count);

/* Output mode */
typedef enum {
    OUTPUT_TEXT,
    OUTPUT_JSON,
    OUTPUT_TREE
} output_mode_t;

static output_mode_t output_mode = OUTPUT_TEXT;
static FILE *output_fp = NULL;
static uint64_t start_time_us = 0;
static spect_phase_t current_phase = PHASE_INIT;

/*
 * Library Node for Tree Reconstruction
 */
typedef struct struct_lib_node {
    char path[512];
    char name[128];     /* Soname or basename */
    spect_search_type_t search_type;
    spect_phase_t phase;
    uint64_t time_us;
    
    /* Graph links */
    struct struct_lib_node *parent;
    struct struct_lib_node *children[MAX_CHILDREN];
    int child_count;
    int is_root;        /* True if executable or explicit dlopen */
    int visited;        /* For printing recursion */
} lib_node_t;

static lib_node_t lib_nodes[MAX_LIBS];
static int lib_count = 0;

/* Cache for search types */
typedef struct {
    char name[256];
    spect_search_type_t search_type;
} search_cache_entry_t;

static search_cache_entry_t search_cache[MAX_LIBS];
static int search_cache_count = 0;

/*
 * Helpers
 */
static uint64_t get_timestamp_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static spect_search_type_t flag_to_search_type(unsigned int flag)
{
    if (flag & LA_SER_RUNPATH) return SEARCH_RPATH;
    if (flag & LA_SER_LIBPATH) return SEARCH_LD_LIBRARY_PATH;
    if (flag & LA_SER_CONFIG)  return SEARCH_LDCONFIG;
    if (flag & LA_SER_DEFAULT) return SEARCH_DEFAULT;
    return SEARCH_UNKNOWN;
}

static void output_event_text(const char *path, spect_search_type_t search_type, spect_phase_t phase, uint64_t time_us)
{
    if (!output_fp) output_fp = stderr;
    fprintf(output_fp, "[%6lu us] [%-12s] [%-5s] %s\n",
            time_us - start_time_us,
            spect_search_type_str(search_type),
            spect_phase_str(phase),
            path);
}

static void output_event_json(const char *path, const char *name, spect_search_type_t search_type, spect_phase_t phase, uint64_t time_us)
{
    if (!output_fp) output_fp = stderr;
    fprintf(output_fp, 
            "{\"type\":\"lib_loaded\",\"time_us\":%lu,\"name\":\"%s\","
            "\"path\":\"%s\",\"search_type\":\"%s\",\"phase\":\"%s\"}\n",
            time_us - start_time_us,
            name, path,
            spect_search_type_str(search_type),
            spect_phase_str(phase));
}

/*
 * Store library for reconstruction
 */
static void store_lib_for_tree(const char *path, const char *name, 
                               spect_search_type_t search_type, spect_phase_t phase,
                               uint64_t time_us)
{
    if (lib_count >= MAX_LIBS) return;
    
    lib_node_t *node = &lib_nodes[lib_count++];
    strncpy(node->path, path, sizeof(node->path) - 1);
    strncpy(node->name, name, sizeof(node->name) - 1);
    node->search_type = search_type;
    node->phase = phase;
    node->time_us = time_us;
    node->child_count = 0;
    node->is_root = 0;
    node->visited = 0;
    
    /* Mark probable roots */
    /* 1. Main executable (usually first, or empty name, but we handle that in la_objopen) */
    /* 2. Explicit DLOPEN */
    if (search_type == SEARCH_DLOPEN || lib_count == 1) {
        node->is_root = 1;
    }
}

/*
 * Tree Reconstruction Logic
 */
static lib_node_t *find_node_by_name(const char *name)
{
    /* Try exact match first */
    for (int i = 0; i < lib_count; i++) {
        if (strcmp(lib_nodes[i].name, name) == 0) {
            return &lib_nodes[i];
        }
    }
    return NULL;
}

static void build_dependency_graph(void)
{
    char needed_list[MAX_CHILDREN][256];
    
    for (int i = 0; i < lib_count; i++) {
        lib_node_t *node = &lib_nodes[i];
        
        /* Skip if it's the main executable (it depends on others, but we treat it as root) */
        /* Actually, main exe also has dependencies. */
        
        int n = spect_get_needed_libs(node->path, needed_list, MAX_CHILDREN);
        
        for (int j = 0; j < n; j++) {
            lib_node_t *child = find_node_by_name(needed_list[j]);
            if (child) {
                /* Link Node -> Child */
                if (node->child_count < MAX_CHILDREN) {
                    node->children[node->child_count++] = child;
                    child->is_root = 0; /* It's a dependency, so not a root */
                }
            }
        }
    }
}

static void print_node_recursive(lib_node_t *node, int depth, int *printed_count)
{
     if (!output_fp) output_fp = stderr;
     
     /* Avoid infinite loops in cyclic deps */
     if (depth > 20) return;
     
     fprintf(output_fp, "[%6lu us] [%-12s] ", 
             node->time_us, spect_search_type_str(node->search_type));
             
     for (int i = 0; i < depth; i++) {
        fprintf(output_fp, "│   ");
     }
     if (depth > 0) {
        fprintf(output_fp, "├── ");
     }
     
     fprintf(output_fp, "%s\n", node->path);
     (*printed_count)++;
     
     /* Print children */
     for (int i = 0; i < node->child_count; i++) {
         print_node_recursive(node->children[i], depth + 1, printed_count);
     }
}

static void print_reconstructed_tree(void)
{
    if (!output_fp) output_fp = stderr;
    
    fprintf(output_fp, "\n=== Dynamic Library Loading Tree (Hybrid) ===\n\n");
    
    build_dependency_graph();
    
    int printed_count = 0;
    
    /* Pass 1: Print Root Nodes (Executable + DLOPENs) */
    for (int i = 0; i < lib_count; i++) {
        if (lib_nodes[i].is_root) {
            print_node_recursive(&lib_nodes[i], 0, &printed_count);
            fprintf(output_fp, "\n");
        }
    }
    
    /* Pass 2: Print any orphans (libs that weren't claimed by anyone) */
    /* This handles cases where DT_NEEDED parsing might fail or indirect deps */
    /* Implement if needed, strictly speaking all loaded libs should be reachable or roots */
}

/* ========== LD_AUDIT Interface ========== */

/*
 * Cleanup function registered via atexit
 */
static void audit_cleanup(void)
{
    if (output_mode == OUTPUT_TREE) {
        /* Write to file to ensure output acts independently of target program I/O */
        FILE *fp = fopen("/tmp/libspect_tree.txt", "w");
        if (fp) {
            output_fp = fp;
            print_reconstructed_tree();
            fclose(fp);
        } else {
            /* Fallback */
            if (!output_fp) output_fp = stderr;
            print_reconstructed_tree();
            fflush(output_fp);
        }
    }
}

unsigned int la_version(unsigned int version)
{
    (void)version;
    
    /* Register cleanup */
    atexit(audit_cleanup);
    
    start_time_us = get_timestamp_us();
    output_fp = stderr;
    setvbuf(output_fp, NULL, _IONBF, 0); 
    search_cache_count = 0;
    
    /* Clear debug log */
    FILE *dbl = fopen("/tmp/spect.debug", "w");
    if (dbl) fclose(dbl);
    
    const char *fmt = getenv("LIBSPECT_FORMAT");
    if (!fmt) fmt = getenv("DEP_TREE_FORMAT");
    
    if (fmt && strcmp(fmt, "json") == 0) output_mode = OUTPUT_JSON;
    else if (fmt && strcmp(fmt, "tree") == 0) output_mode = OUTPUT_TREE;
    
    return LAV_CURRENT;
}

char *la_objsearch(const char *name, uintptr_t *cookie, unsigned int flag)
{
    (void)cookie;
    if (!(flag & LA_SER_ORIG)) {
        spect_search_type_t type = flag_to_search_type(flag);
        if (search_cache_count < MAX_LIBS) {
            const char *base = strrchr(name, '/') ? strrchr(name, '/') + 1 : name;
            strncpy(search_cache[search_cache_count].name, base, 255);
            search_cache[search_cache_count].search_type = type;
            search_cache_count++;
        }
    }
    return (char *)name;
}

unsigned int la_objopen(struct link_map *map, Lmid_t lmid, uintptr_t *cookie)
{
    (void)lmid; (void)cookie;
    
    if (!map) return LA_FLG_BINDTO | LA_FLG_BINDFROM;
    
    const char *path = map->l_name;
    char main_exe_path[PATH_MAX];
    int is_main = 0;
    
    /* Handle main executable (empty name) */
    if (!path || path[0] == '\0') {
        ssize_t len = readlink("/proc/self/exe", main_exe_path, sizeof(main_exe_path)-1);
        if (len > 0) {
            main_exe_path[len] = '\0';
            path = main_exe_path;
            is_main = 1;
        } else {
            return LA_FLG_BINDTO | LA_FLG_BINDFROM;
        }
    }
    
    uint64_t time_us = (get_timestamp_us() - start_time_us);
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    
    /* Determine search type */
    spect_search_type_t search_type = SEARCH_UNKNOWN;
    
    if (is_main) {
        search_type = SEARCH_DEFAULT; /* Main exe */
    } else {
        for (int i = 0; i < search_cache_count; i++) {
            if (strcmp(search_cache[i].name, name) == 0) {
                search_type = search_cache[i].search_type;
                break;
            }
        }
    }
    
    /* Heuristics */
    if (search_type == SEARCH_UNKNOWN) {
        if (strstr(path, "/plugins/") || strstr(path, "/modules/")) search_type = SEARCH_DLOPEN;
        else if (strstr(path, "/lib")) search_type = SEARCH_LDCONFIG;
    }
    
    /* Action based on mode */
    if (output_mode == OUTPUT_TREE) {
        store_lib_for_tree(path, name, search_type, current_phase, time_us);
        /* Mark explicitly as root if it is main */
        if (is_main && lib_count > 0) {
            lib_nodes[lib_count-1].is_root = 1;
        }
    } else if (output_mode == OUTPUT_JSON) {
        output_event_json(path, name, search_type, current_phase, time_us + start_time_us);
    } else {
        output_event_text(path, search_type, current_phase, time_us + start_time_us);
    }
    
    return LA_FLG_BINDTO | LA_FLG_BINDFROM;
}

void la_activity(uintptr_t *cookie, unsigned int flag)
{
    (void)cookie;
    if (flag == LA_ACT_CONSISTENT && current_phase == PHASE_INIT) {
        current_phase = PHASE_START;
    }
}

uintptr_t la_symbind64(Elf64_Sym *sym, unsigned int ndx, uintptr_t *refcook, uintptr_t *defcook, unsigned int *flags, const char *symname)
{
    (void)ndx; (void)refcook; (void)defcook; (void)flags;
    if (symname && strcmp(symname, "main") == 0) current_phase = PHASE_MAIN;
    return sym->st_value;
}

unsigned int la_objclose(uintptr_t *cookie) { (void)cookie; return 0; }

// Old destructor removed

