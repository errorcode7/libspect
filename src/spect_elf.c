/*
 * spect_elf.c - ELF Parsing Helpers for Libspect
 *
 * Implements static DT_NEEDED parsing to reconstruct dependency graphs
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <elf.h>
#include <sys/mman.h>
#include <sys/stat.h>

#define MAX_NEEDED_LIBS 128

/*
 * Get list of DT_NEEDED dependencies from an ELF file
 */
int spect_get_needed_libs(const char *path, char needed_list[][256], int max_count)
{
    int fd;
    struct stat st;
    void *map;
    Elf64_Ehdr *ehdr;
    Elf64_Phdr *phdr;
    Elf64_Dyn *dyn;
    char *strtab = NULL;
    int count = 0;
    
    fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    
    if (fstat(fd, &st) < 0) {
        close(fd);
        return 0;
    }
    
    map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    
    if (map == MAP_FAILED) return 0;
    
    ehdr = (Elf64_Ehdr *)map;
    
    /* Verify ELF magic */
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) {
        munmap(map, st.st_size);
        return 0;
    }
    
    phdr = (Elf64_Phdr *)((char *)map + ehdr->e_phoff);
    
    /* Find PT_DYNAMIC segment */
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn = (Elf64_Dyn *)((char *)map + phdr[i].p_offset);
            
            /* First pass: find DT_STRTAB */
            for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
                if (d->d_tag == DT_STRTAB) {
                    /* Convert virtual address to file offset */
                    for (int j = 0; j < ehdr->e_phnum; j++) {
                        if (phdr[j].p_type == PT_LOAD &&
                            d->d_un.d_ptr >= phdr[j].p_vaddr &&
                            d->d_un.d_ptr < phdr[j].p_vaddr + phdr[j].p_memsz) {
                            strtab = (char *)map + phdr[j].p_offset + 
                                     (d->d_un.d_ptr - phdr[j].p_vaddr);
                            break;
                        }
                    }
                    break;
                }
            }
            
            if (!strtab) break;
            
            /* Second pass: collect DT_NEEDED */
            for (Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
                if (d->d_tag == DT_NEEDED) {
                    if (count < max_count) {
                        strncpy(needed_list[count], strtab + d->d_un.d_val, 255);
                        needed_list[count][255] = '\0';
                        count++;
                    }
                }
            }
            break;
        }
    }
    
    munmap(map, st.st_size);
    return count;
}
