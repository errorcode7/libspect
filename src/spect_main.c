/*
 * libspect - Dynamic Library Inspector
 *
 * Command line interface for tracing library loading
 * Usage: ./libspect [OPTIONS] PROGRAM [ARGS...]
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
#include <sys/wait.h>
#include <libgen.h>
#include <limits.h>

static void print_usage(const char *prog)
{
    printf("libspect - Dynamic Library Inspector\n\n");
    printf("Usage: %s [OPTIONS] PROGRAM [ARGS...]\n\n", prog);
    printf("Options:\n");
    printf("  --format=FORMAT    Output format:\n");
    printf("                       text - List mode (default)\n");
    printf("                       json - JSON stream\n");
    printf("                       tree - Tree mode (timeline + depth)\n");
    printf("  --tree             Equivalent to --format=tree\n");
    printf("  --before-start     Show only libs loaded before _start (TODO)\n");
    printf("  --after-main       Show only libs loaded after main (TODO)\n");
    printf("  --help             Show help\n");
    printf("\nExamples:\n");
    printf("  %s /bin/ls              # List mode\n", prog);
    printf("  %s --tree /bin/ls       # Tree mode\n", prog);
    printf("  %s --format=json /bin/ls\n", prog);
    printf("\nDirect usage with LD_AUDIT:\n");
    printf("  LD_AUDIT=./libspect_audit.so /bin/ls\n");
    printf("  LIBSPECT_FORMAT=tree LD_AUDIT=./libspect_audit.so /bin/ls\n");
}

static char *get_audit_lib_path(void)
{
    static char path[PATH_MAX];
    
    ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (len <= 0) {
        return "./libspect_audit.so";
    }
    path[len] = '\0';
    
    char *dir = dirname(path);
    
    static char lib_path[PATH_MAX];
    snprintf(lib_path, sizeof(lib_path), "%s/libspect_audit.so", dir);
    
    if (access(lib_path, F_OK) == 0) {
        return lib_path;
    }
    
    return "./libspect_audit.so";
}

int main(int argc, char *argv[])
{
    const char *format = "text";
    int opt_index = 0;
    int c;
    
    static struct option long_options[] = {
        {"format",       required_argument, 0, 'f'},
        {"tree",         no_argument,       0, 't'},
        {"before-start", no_argument,       0, 'b'},
        {"after-main",   no_argument,       0, 'a'},
        {"help",         no_argument,       0, 'h'},
        {0, 0, 0, 0}
    };
    
    while ((c = getopt_long(argc, argv, "+f:tbah", long_options, &opt_index)) != -1) {
        switch (c) {
        case 'f':
            format = optarg;
            break;
        case 't':
            format = "tree";
            break;
        case 'b':
            /* TODO */
            break;
        case 'a':
            /* TODO */
            break;
        case 'h':
            print_usage(argv[0]);
            return 0;
        default:
            print_usage(argv[0]);
            return 1;
        }
    }
    
    if (optind >= argc) {
        fprintf(stderr, "Error: Target program required\n\n");
        print_usage(argv[0]);
        return 1;
    }
    
    char *audit_lib = get_audit_lib_path();
    
    if (access(audit_lib, F_OK) != 0) {
        fprintf(stderr, "Error: Cannot find %s\n", audit_lib);
        fprintf(stderr, "Please run make to compile libspect_audit.so\n");
        return 1;
    }
    
    pid_t pid = fork();
    
    if (pid < 0) {
        perror("fork");
        return 1;
    }
    
    if (pid == 0) {
        /* Child process */
        setenv("LD_AUDIT", audit_lib, 1);
        setenv("LIBSPECT_FORMAT", format, 1);
        
        execvp(argv[optind], &argv[optind]);
        perror("execvp");
        _exit(127);
    }
    
    /* Parent process */
    int status;
    waitpid(pid, &status, 0);
    
    /* If in tree mode, print the captured tree file */
    if (strcmp(format, "tree") == 0) {
        FILE *tree_fp = fopen("/tmp/libspect_tree.txt", "r");
        if (tree_fp) {
            char buffer[1024];
            while (fgets(buffer, sizeof(buffer), tree_fp)) {
                fputs(buffer, stdout);
            }
            fclose(tree_fp);
            unlink("/tmp/libspect_tree.txt");
        }
    }
    
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    
    return 1;
}
