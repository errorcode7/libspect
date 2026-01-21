/*
 * spect_collector.c - Event Collector
 *
 * Collects library loading events for batch processing and tree display
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libspect.h"

#define MAX_LIBS 512

/*
 * Library Entry
 */
typedef struct {
    int id;
    char name[128];
    char path[512];
    spect_search_type_t search_type;
    spect_phase_t phase;
    uint64_t time_us;
} lib_entry_t;

/*
 * Collector Structure
 */
typedef struct {
    lib_entry_t libs[MAX_LIBS];
    int count;
    uint64_t start_time;
    uint64_t end_time;
} spect_collector_t;

/*
 * Initialize Collector
 */
void collector_init(spect_collector_t *c)
{
    memset(c, 0, sizeof(*c));
}

/*
 * Collector Callback
 */
void spect_callback_collect(const spect_event_t *event, void *user_data)
{
    spect_collector_t *c = (spect_collector_t *)user_data;
    if (!c) return;
    
    switch (event->type) {
    case EVENT_START:
        c->start_time = event->timestamp_us;
        break;
        
    case EVENT_LIB_LOADED:
        if (c->count >= MAX_LIBS) break;
        
        lib_entry_t *lib = &c->libs[c->count];
        lib->id = c->count;
        
        if (event->data.lib.name) {
            strncpy(lib->name, event->data.lib.name, sizeof(lib->name) - 1);
        }
        if (event->data.lib.path) {
            strncpy(lib->path, event->data.lib.path, sizeof(lib->path) - 1);
        }
        
        lib->search_type = event->data.lib.search_type;
        lib->phase = event->data.lib.phase;
        lib->time_us = event->timestamp_us;
        
        c->count++;
        break;
        
    case EVENT_END:
        c->end_time = event->timestamp_us;
        break;
        
    default:
        break;
    }
}

/*
 * Print Tree (Text)
 */
void collector_print_tree(const spect_collector_t *c, FILE *fp)
{
    if (!c || !fp) return;
    
    fprintf(fp, "Library Loading Tree (%d libs)\n", c->count);
    fprintf(fp, "=====================================\n\n");
    
    spect_phase_t phases[] = {PHASE_INIT, PHASE_START, PHASE_MAIN};
    const char *phase_names[] = {"Before _start (INIT)", "During startup (START)", "After main (MAIN)"};
    
    for (int p = 0; p < 3; p++) {
        int found = 0;
        
        for (int i = 0; i < c->count; i++) {
            if (c->libs[i].phase == phases[p]) {
                if (!found) {
                    fprintf(fp, "=== %s ===\n", phase_names[p]);
                    found = 1;
                }
                
                fprintf(fp, "├── [%-12s] %s\n",
                        spect_search_type_str(c->libs[i].search_type),
                        c->libs[i].path);
            }
        }
        
        if (found) fprintf(fp, "\n");
    }
}

/*
 * Print JSON
 */
void collector_print_json(const spect_collector_t *c, FILE *fp)
{
    if (!c || !fp) return;
    
    fprintf(fp, "{\n");
    fprintf(fp, "  \"total\": %d,\n", c->count);
    fprintf(fp, "  \"libraries\": [\n");
    
    for (int i = 0; i < c->count; i++) {
        const lib_entry_t *lib = &c->libs[i];
        
        fprintf(fp, "    {\n");
        fprintf(fp, "      \"id\": %d,\n", lib->id);
        fprintf(fp, "      \"name\": \"%s\",\n", lib->name);
        fprintf(fp, "      \"path\": \"%s\",\n", lib->path);
        fprintf(fp, "      \"search_type\": \"%s\",\n", spect_search_type_str(lib->search_type));
        fprintf(fp, "      \"phase\": \"%s\",\n", spect_phase_str(lib->phase));
        fprintf(fp, "      \"time_us\": %lu\n", lib->time_us);
        fprintf(fp, "    }%s\n", (i < c->count - 1) ? "," : "");
    }
    
    fprintf(fp, "  ]\n");
    fprintf(fp, "}\n");
}
