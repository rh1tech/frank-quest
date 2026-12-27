/*
 * FRANK Quest
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 *
 * Derived from Cabal (https://github.com/project-cabal/cabal).
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Filesystem implementation using FatFS.
 */

#include "frank_quest_fs.h"
#include "ff.h"
#include "frank/platform.h"
#include "fq_platform.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

//============================================================================
// Internal State
//============================================================================

static bool g_initialized = false;

// FatFs is not re-entrant (FF_FS_REENTRANT 0) and the SD card is one SPI
// bus, but both cores read files: core 0 the engines, core 1 the mixer
// (sound streamed from the card: Kyrandia's VOCs, the talkies' voices).
// Every FatFs call holds this lock; the handle pools too.
// (fq_lock.c's lock: interrupts never masked, core 1's video must not wait)
static fq_rlock_t g_fs_mutex = {-1, 0};
#define LOCKED(expr) ({ fq_rlock_enter(&g_fs_mutex); __typeof__(expr) _r = (expr); \
                        fq_rlock_exit(&g_fs_mutex); _r; })

void fq_fs_lock(void) { fq_rlock_enter(&g_fs_mutex); }
void fq_fs_unlock(void) { fq_rlock_exit(&g_fs_mutex); }

// File handle wrapper
struct CabalFile {
    FIL fil;
    bool valid;
};

// Directory handle wrapper
struct CabalDir {
    FFDIR dir;
    bool valid;
};

// Pool of file handles (avoid malloc for small allocations)
#define MAX_OPEN_FILES 16
static struct CabalFile g_files[MAX_OPEN_FILES];

#define MAX_OPEN_DIRS 4
static struct CabalDir g_dirs[MAX_OPEN_DIRS];

//============================================================================
// Initialization
//============================================================================

CabalFsResult cabal_fs_init(void) {
    if (g_initialized) {
        return CABAL_FS_OK;
    }

    // frank_sd_mount() (frank-sdk) mounted the card at "0:". No
    // f_getfree() here: on a big exFAT card it reads the whole FAT.
    memset(g_files, 0, sizeof(g_files));
    memset(g_dirs, 0, sizeof(g_dirs));
    g_initialized = true;
    return CABAL_FS_OK;
}

bool cabal_fs_ready(void) {
    return g_initialized;
}

uint32_t cabal_fs_free_space(void) {
    if (!g_initialized) return 0;

    DWORD free_clusters;
    FATFS *fs;
    FRESULT res = LOCKED(f_getfree("0:", &free_clusters, &fs));
    if (res != FR_OK) return 0;

    // Return bytes
    return free_clusters * fs->csize * 512;
}

void cabal_fs_session_reset(void) {
    if (!g_initialized) return;
    // Close any file handles the previous session forgot to release,
    // then zero the pools. SD card stays mounted (no f_mount() bounce)
    // because the filesystem state is independent of the
    // handle pools.
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (g_files[i].valid) {
            LOCKED(f_close(&g_files[i].fil));
        }
    }
    for (int i = 0; i < MAX_OPEN_DIRS; i++) {
        if (g_dirs[i].valid) {
            LOCKED(f_closedir(&g_dirs[i].dir));
        }
    }
    memset(g_files, 0, sizeof(g_files));
    memset(g_dirs, 0, sizeof(g_dirs));
}

//============================================================================
// File Operations
//============================================================================

// the slot is taken (valid) at once, under the lock: the caller clears it
// if the open fails
static struct CabalFile *alloc_file_handle(void) {
    fq_fs_lock();
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (!g_files[i].valid) {
            memset(&g_files[i], 0, sizeof(struct CabalFile));
            g_files[i].valid = true;
            fq_fs_unlock();
            return &g_files[i];
        }
    }
    fq_fs_unlock();
    return NULL;
}

// Helper to build full path
static void build_fullpath(char *fullpath, size_t size, const char *path) {
    if (path[0] == '/' || path[0] == '0') {
        if (path[0] == '/') {
            snprintf(fullpath, size, "0:%s", path);
        } else {
            strncpy(fullpath, path, size - 1);
            fullpath[size - 1] = '\0';
        }
    } else {
        snprintf(fullpath, size, "0:/%s", path);
    }
}

CabalFile *cabal_file_open(const char *path) {
    if (!g_initialized || !path) return NULL;

    struct CabalFile *file = alloc_file_handle();
    if (!file) {
        printf("Cabal FS: No free file handles\n");
        return NULL;
    }

    char fullpath[512];
    build_fullpath(fullpath, sizeof(fullpath), path);

    FRESULT res = LOCKED(f_open(&file->fil, fullpath, FA_READ));
    if (res != FR_OK) {
        // Don't print error for common "file not found" case
        if (res != FR_NO_FILE && res != FR_NO_PATH) {
            printf("Cabal FS: Failed to open '%s' (error=%d)\n", fullpath, res);
        }
        file->valid = false;
        return NULL;
    }

    file->valid = true;
    return file;
}

CabalFile *cabal_file_open_write(const char *path) {
    if (!g_initialized || !path) return NULL;

    struct CabalFile *file = alloc_file_handle();
    if (!file) {
        printf("Cabal FS: No free file handles\n");
        return NULL;
    }

    char fullpath[512];
    build_fullpath(fullpath, sizeof(fullpath), path);

    // Create or truncate file for writing
    FRESULT res = LOCKED(f_open(&file->fil, fullpath, FA_WRITE | FA_CREATE_ALWAYS));
    if (res != FR_OK) {
        printf("Cabal FS: Failed to create '%s' (error=%d)\n", fullpath, res);
        file->valid = false;
        return NULL;
    }

    file->valid = true;
    return file;
}

void cabal_file_close(CabalFile *file) {
    if (!file || !file->valid) return;

    LOCKED(f_close(&file->fil));
    file->valid = false;
}

int32_t cabal_file_read(CabalFile *file, void *buffer, uint32_t size) {
    if (!file || !file->valid || !buffer) return -1;

    // a game loading for long without asking for input is not a hang
    frank_watchdog_feed();
    // in 8 KB pieces, the lock let go between them: a big load on core 0
    // must not hold off the mixer's reads on core 1 for long
    uint8_t *dst = (uint8_t *)buffer;
    uint32_t total = 0;
    while (size > 0) {
        const uint32_t chunk = size > 8192 ? 8192 : size;
        UINT bytes_read = 0;
        FRESULT res = LOCKED(f_read(&file->fil, dst, chunk, &bytes_read));
        if (res != FR_OK) return total ? (int32_t)total : -1;
        total += bytes_read;
        dst += bytes_read;
        size -= bytes_read;
        if (bytes_read < chunk) break;
    }
    return (int32_t)total;
}

int32_t cabal_file_write(CabalFile *file, const void *buffer, uint32_t size) {
    if (!file || !file->valid || !buffer) return -1;


    UINT bytes_written;
    FRESULT res = LOCKED(f_write(&file->fil, buffer, size, &bytes_written));
    if (res != FR_OK) {
        return -1;
    }

    return (int32_t)bytes_written;
}

CabalFsResult cabal_file_flush(CabalFile *file) {
    if (!file || !file->valid) return CABAL_FS_INVALID_PARAM;

    FRESULT res = LOCKED(f_sync(&file->fil));
    return (res == FR_OK) ? CABAL_FS_OK : CABAL_FS_ERROR;
}

void *cabal_file_read_all(const char *path, uint32_t *size_out) {
    if (size_out) *size_out = 0;

    CabalFile *file = cabal_file_open(path);
    if (!file) return NULL;

    uint32_t size = cabal_file_size(file);
    if (size == 0) {
        cabal_file_close(file);
        return NULL;
    }

    // Allocate from PSRAM
    void *buffer = malloc(size);
    if (!buffer) {
        printf("Cabal FS: Failed to allocate %lu bytes for '%s'\n",
               (unsigned long)size, path);
        cabal_file_close(file);
        return NULL;
    }

    int32_t bytes_read = cabal_file_read(file, buffer, size);
    cabal_file_close(file);

    if (bytes_read < 0 || (uint32_t)bytes_read != size) {
        printf("Cabal FS: Read error for '%s'\n", path);
        // Can't free PSRAM with bump allocator, but mark as error
        return NULL;
    }

    if (size_out) *size_out = size;
    return buffer;
}

uint32_t cabal_file_size(CabalFile *file) {
    if (!file || !file->valid) return 0;
    return f_size(&file->fil);
}

uint32_t cabal_file_tell(CabalFile *file) {
    if (!file || !file->valid) return 0;
    return f_tell(&file->fil);
}

CabalFsResult cabal_file_seek(CabalFile *file, uint32_t offset) {
    if (!file || !file->valid) return CABAL_FS_INVALID_PARAM;

    FRESULT res = LOCKED(f_lseek(&file->fil, offset));
    return (res == FR_OK) ? CABAL_FS_OK : CABAL_FS_ERROR;
}

bool cabal_file_eof(CabalFile *file) {
    if (!file || !file->valid) return true;
    return f_eof(&file->fil) != 0;
}

//============================================================================
// Directory Operations
//============================================================================

static struct CabalDir *alloc_dir_handle(void) {
    fq_fs_lock();
    for (int i = 0; i < MAX_OPEN_DIRS; i++) {
        if (!g_dirs[i].valid) {
            memset(&g_dirs[i], 0, sizeof(struct CabalDir));
            g_dirs[i].valid = true;
            fq_fs_unlock();
            return &g_dirs[i];
        }
    }
    fq_fs_unlock();
    return NULL;
}

CabalDir *cabal_dir_open(const char *path) {
    if (!g_initialized || !path) return NULL;

    struct CabalDir *dir = alloc_dir_handle();
    if (!dir) {
        printf("Cabal FS: No free directory handles\n");
        return NULL;
    }

    // Build full path
    char fullpath[512];
    if (path[0] == '/' || path[0] == '0') {
        if (path[0] == '/') {
            snprintf(fullpath, sizeof(fullpath), "0:%s", path);
        } else {
            strncpy(fullpath, path, sizeof(fullpath) - 1);
        }
    } else {
        snprintf(fullpath, sizeof(fullpath), "0:/%s", path);
    }

    FRESULT res = LOCKED(f_opendir(&dir->dir, fullpath));
    if (res != FR_OK) {
        dir->valid = false;
        return NULL;
    }

    dir->valid = true;
    return dir;
}

void cabal_dir_close(CabalDir *dir) {
    if (!dir || !dir->valid) return;

    LOCKED(f_closedir(&dir->dir));
    dir->valid = false;
}

bool cabal_dir_read(CabalDir *dir, CabalDirEntry *entry) {
    if (!dir || !dir->valid || !entry) return false;

    FILINFO fno;
    do {
        if (LOCKED(f_readdir(&dir->dir, &fno)) != FR_OK || fno.fname[0] == 0) return false;
        /* a Mac's "._NAME" beside every file it copied, and its .DS_Store:
         * an engine that loads every *.PAK there is would take them */
    } while ((fno.fname[0] == '.' && fno.fname[1] == '_') || !strcmp(fno.fname, ".DS_Store"));

    strncpy(entry->name, fno.fname, sizeof(entry->name) - 1);
    entry->name[sizeof(entry->name) - 1] = '\0';
    entry->size = fno.fsize;
    entry->isDirectory = (fno.fattrib & AM_DIR) != 0;

    return true;
}

bool cabal_path_exists(const char *path) {
    if (!g_initialized || !path) return false;

    char fullpath[512];
    build_fullpath(fullpath, sizeof(fullpath), path);

    FILINFO fno;
    return LOCKED(f_stat(fullpath, &fno)) == FR_OK;
}

bool cabal_path_is_dir(const char *path) {
    if (!g_initialized || !path) return false;

    char fullpath[512];
    build_fullpath(fullpath, sizeof(fullpath), path);

    FILINFO fno;
    if (LOCKED(f_stat(fullpath, &fno)) != FR_OK) return false;
    return (fno.fattrib & AM_DIR) != 0;
}

CabalFsResult cabal_mkdir(const char *path) {
    if (!g_initialized || !path) return CABAL_FS_INVALID_PARAM;

    char fullpath[512];
    build_fullpath(fullpath, sizeof(fullpath), path);

    FRESULT res = LOCKED(f_mkdir(fullpath));
    if (res == FR_OK || res == FR_EXIST) {
        return CABAL_FS_OK;
    }
    return CABAL_FS_ERROR;
}

CabalFsResult cabal_remove(const char *path) {
    if (!g_initialized || !path) return CABAL_FS_INVALID_PARAM;

    char fullpath[512];
    build_fullpath(fullpath, sizeof(fullpath), path);

    FRESULT res = LOCKED(f_unlink(fullpath));
    return (res == FR_OK) ? CABAL_FS_OK : CABAL_FS_ERROR;
}

//============================================================================
// Memory Management
//============================================================================

void cabal_fs_free(void *ptr) {
    // Note: PSRAM uses a bump allocator, can't actually free
    // This is just for API completeness
    (void)ptr;
}
