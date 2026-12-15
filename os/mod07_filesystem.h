#ifndef OS_MOD07_FILESYSTEM_H
#define OS_MOD07_FILESYSTEM_H

#include "os/os_types.h"

/*
 * Module 07: File System & Inode Manager
 * Implements a Unix/xv6-style in-memory filesystem:
 *   - Superblock + Inode Bitmap + Data Block Bitmap
 *   - Inodes with 6 direct block pointers + 1 single-indirect block pointer
 *   - Hierarchical directories (/ and nested subdirs), hard links, unlink
 *   - Open File Descriptor table (open, read, write, seek, close, stat)
 */

#define FS_MAGIC 0x5856364Fu /* "XV6O" */

#define FS_O_RDONLY 0x01u
#define FS_O_WRONLY 0x02u
#define FS_O_RDWR   (FS_O_RDONLY | FS_O_WRONLY)
#define FS_O_CREATE 0x04u
#define FS_O_TRUNC  0x08u

typedef enum {
  FS_TYPE_FREE = 0,
  FS_TYPE_FILE = 1,
  FS_TYPE_DIR  = 2
} FsNodeType;

typedef struct {
  os_u32 magic;
  os_u32 total_inodes;
  os_u32 total_blocks;
  os_u32 block_size;
  os_u32 free_inodes;
  os_u32 free_blocks;
  os_u32 root_ino;
} FsSuperblock;

typedef struct {
  FsNodeType type;
  os_u32     mode;
  os_u32     nlink;
  os_u32     size;
  os_s32     direct[OS_FS_DIRECT_PTRS]; /* -1 = unallocated */
  os_s32     indirect;                  /* -1 = unallocated */
} FsInode;

typedef struct {
  os_u8  used;
  os_u32 ino;
  char   name[OS_NAME_LEN];
} FsDirEntry;

typedef struct {
  os_u8  in_use;
  os_u32 ino;
  os_u32 offset;
  os_u32 flags;
} FsOpenFile;

typedef struct {
  FsNodeType type;
  os_u32     ino;
  os_u32     nlink;
  os_u32     size;
  os_u32     blocks_used;
} FsStat;

typedef struct {
  FsSuperblock sb;
  os_u8        inode_bitmap[OS_FS_MAX_INODES];
  os_u8        block_bitmap[OS_FS_MAX_BLOCKS];
  FsInode      inodes[OS_FS_MAX_INODES];
  FsDirEntry   dirs[OS_FS_MAX_INODES][OS_FS_MAX_DIR_ENTRIES];
  os_u8        blocks[OS_FS_MAX_BLOCKS][OS_FS_BLOCK_SIZE];
  FsOpenFile   fds[OS_FS_MAX_FDS];

  /* Telemetry */
  os_u32 total_opens;
  os_u32 total_reads;
  os_u32 total_writes;
  os_u32 blocks_allocated;
  os_u32 blocks_freed;
  os_u32 inodes_allocated;
  os_u32 inodes_freed;
} OsFileSystem;

void   fs_format(OsFileSystem *fs);
os_s32 fs_mkdir(OsFileSystem *fs, const char *path);
os_s32 fs_open(OsFileSystem *fs, const char *path, os_u32 flags);
os_s32 fs_read(OsFileSystem *fs, os_s32 fd, void *buf, os_u32 len);
os_s32 fs_write(OsFileSystem *fs, os_s32 fd, const void *buf, os_u32 len);
os_s32 fs_seek(OsFileSystem *fs, os_s32 fd, os_u32 offset);
os_s32 fs_close(OsFileSystem *fs, os_s32 fd);
os_s32 fs_link(OsFileSystem *fs, const char *old_path, const char *new_path);
os_s32 fs_unlink(OsFileSystem *fs, const char *path);
os_s32 fs_stat(const OsFileSystem *fs, const char *path, FsStat *out);
os_s32 fs_dir_count(const OsFileSystem *fs, const char *path);

#endif /* OS_MOD07_FILESYSTEM_H */
