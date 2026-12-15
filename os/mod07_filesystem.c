#include "os/mod07_filesystem.h"

static os_s32
alloc_block(OsFileSystem *fs)
{
  for (os_u32 i = 0; i < OS_FS_MAX_BLOCKS; i++) {
    if (!fs->block_bitmap[i]) {
      fs->block_bitmap[i] = 1;
      fs->sb.free_blocks--;
      fs->blocks_allocated++;
      os_zero(fs->blocks[i], OS_FS_BLOCK_SIZE);
      return (os_s32)i;
    }
  }
  return OS_ERR_FULL;
}

static void
free_block(OsFileSystem *fs, os_s32 blk)
{
  if (blk < 0 || (os_u32)blk >= OS_FS_MAX_BLOCKS) {
    return;
  }
  if (fs->block_bitmap[blk]) {
    fs->block_bitmap[blk] = 0;
    fs->sb.free_blocks++;
    fs->blocks_freed++;
  }
}

static os_s32
alloc_inode(OsFileSystem *fs, FsNodeType type)
{
  for (os_u32 i = 0; i < OS_FS_MAX_INODES; i++) {
    if (!fs->inode_bitmap[i]) {
      fs->inode_bitmap[i] = 1;
      fs->sb.free_inodes--;
      fs->inodes_allocated++;
      FsInode *in = &fs->inodes[i];
      os_zero(in, sizeof(*in));
      in->type     = type;
      in->mode     = 0644;
      in->nlink    = 1;
      in->size     = 0;
      in->indirect = -1;
      for (os_u32 d = 0; d < OS_FS_DIRECT_PTRS; d++) {
        in->direct[d] = -1;
      }
      if (type == FS_TYPE_DIR) {
        os_zero(fs->dirs[i], sizeof(fs->dirs[i]));
      }
      return (os_s32)i;
    }
  }
  return OS_ERR_FULL;
}

static os_s32
read_indirect_ptr(const OsFileSystem *fs, os_s32 iblk, os_u32 idx)
{
  os_s32 val = -1;
  os_copy(&val, &fs->blocks[iblk][idx * 4u], 4u);
  return val;
}

static void
write_indirect_ptr(OsFileSystem *fs, os_s32 iblk, os_u32 idx, os_s32 val)
{
  os_copy(&fs->blocks[iblk][idx * 4u], &val, 4u);
}

static void
truncate_inode_blocks(OsFileSystem *fs, FsInode *in)
{
  for (os_u32 d = 0; d < OS_FS_DIRECT_PTRS; d++) {
    if (in->direct[d] >= 0) {
      free_block(fs, in->direct[d]);
      in->direct[d] = -1;
    }
  }
  if (in->indirect >= 0) {
    for (os_u32 k = 0; k < OS_FS_INDIRECT_PTRS; k++) {
      os_s32 p = read_indirect_ptr(fs, in->indirect, k);
      if (p >= 0) {
        free_block(fs, p);
        write_indirect_ptr(fs, in->indirect, k, -1);
      }
    }
    free_block(fs, in->indirect);
    in->indirect = -1;
  }
  in->size = 0;
}

static void
free_inode_if_unlinked(OsFileSystem *fs, os_u32 ino)
{
  if (ino >= OS_FS_MAX_INODES || !fs->inode_bitmap[ino]) {
    return;
  }
  FsInode *in = &fs->inodes[ino];
  if (in->nlink > 0) {
    return;
  }
  /* Defer reclamation if an open FD still references this inode */
  for (os_u32 i = 0; i < OS_FS_MAX_FDS; i++) {
    if (fs->fds[i].in_use && fs->fds[i].ino == ino) {
      return;
    }
  }
  truncate_inode_blocks(fs, in);
  os_zero(in, sizeof(*in));
  fs->inode_bitmap[ino] = 0;
  fs->sb.free_inodes++;
  fs->inodes_freed++;
}

static os_s32
dir_lookup(const OsFileSystem *fs, os_u32 dir_ino, const char *name)
{
  if (dir_ino >= OS_FS_MAX_INODES || fs->inodes[dir_ino].type != FS_TYPE_DIR) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < OS_FS_MAX_DIR_ENTRIES; i++) {
    if (fs->dirs[dir_ino][i].used &&
        os_strcmp(fs->dirs[dir_ino][i].name, name) == 0) {
      return (os_s32)fs->dirs[dir_ino][i].ino;
    }
  }
  return OS_ERR_NOTFOUND;
}

static os_s32
dir_add(OsFileSystem *fs, os_u32 dir_ino, const char *name, os_u32 child_ino)
{
  if (dir_lookup(fs, dir_ino, name) >= 0) {
    return OS_ERR_EXISTS;
  }
  for (os_u32 i = 0; i < OS_FS_MAX_DIR_ENTRIES; i++) {
    if (!fs->dirs[dir_ino][i].used) {
      fs->dirs[dir_ino][i].used = 1;
      fs->dirs[dir_ino][i].ino  = child_ino;
      os_strcpy(fs->dirs[dir_ino][i].name, name, OS_NAME_LEN);
      fs->inodes[dir_ino].size += (os_u32)sizeof(FsDirEntry);
      return OS_OK;
    }
  }
  return OS_ERR_FULL;
}

static os_s32
dir_remove(OsFileSystem *fs, os_u32 dir_ino, const char *name, os_u32 *removed_ino)
{
  for (os_u32 i = 0; i < OS_FS_MAX_DIR_ENTRIES; i++) {
    if (fs->dirs[dir_ino][i].used &&
        os_strcmp(fs->dirs[dir_ino][i].name, name) == 0) {
      if (removed_ino) {
        *removed_ino = fs->dirs[dir_ino][i].ino;
      }
      fs->dirs[dir_ino][i].used = 0;
      if (fs->inodes[dir_ino].size >= (os_u32)sizeof(FsDirEntry)) {
        fs->inodes[dir_ino].size -= (os_u32)sizeof(FsDirEntry);
      }
      return OS_OK;
    }
  }
  return OS_ERR_NOTFOUND;
}

/* Split "/a/b/c" into parent_ino ("/a/b") and leaf_name ("c") */
static os_s32
resolve_parent(const OsFileSystem *fs, const char *path,
               os_u32 *parent_ino_out, char *leaf_out)
{
  if (!fs || !path || path[0] != '/') {
    return OS_ERR_INVALID;
  }
  os_u32 cur = fs->sb.root_ino;
  os_u32 pos = 1;

  while (path[pos] == '/') {
    pos++;
  }
  if (path[pos] == '\0') {
    return OS_ERR_INVALID; /* Root has no leaf */
  }

  char seg[OS_NAME_LEN];
  for (;;) {
    os_u32 slen = 0;
    while (path[pos] != '\0' && path[pos] != '/') {
      if (slen + 1u < OS_NAME_LEN) {
        seg[slen++] = path[pos];
      }
      pos++;
    }
    seg[slen] = '\0';
    while (path[pos] == '/') {
      pos++;
    }

    if (path[pos] == '\0') {
      /* Reached final component */
      if (slen == 0) {
        return OS_ERR_INVALID;
      }
      *parent_ino_out = cur;
      os_strcpy(leaf_out, seg, OS_NAME_LEN);
      return OS_OK;
    }

    os_s32 next = dir_lookup(fs, cur, seg);
    if (next < 0 || fs->inodes[next].type != FS_TYPE_DIR) {
      return OS_ERR_NOTFOUND;
    }
    cur = (os_u32)next;
  }
}

static os_s32
resolve_path(const OsFileSystem *fs, const char *path)
{
  if (!fs || !path || path[0] != '/') {
    return OS_ERR_INVALID;
  }
  os_u32 pos = 1;
  while (path[pos] == '/') {
    pos++;
  }
  if (path[pos] == '\0') {
    return (os_s32)fs->sb.root_ino;
  }

  os_u32 parent = 0;
  char   leaf[OS_NAME_LEN];
  os_s32 rc = resolve_parent(fs, path, &parent, leaf);
  if (rc != OS_OK) {
    return rc;
  }
  return dir_lookup(fs, parent, leaf);
}

static os_s32
bmap(OsFileSystem *fs, FsInode *in, os_u32 lbn, os_u8 allocate)
{
  if (lbn < OS_FS_DIRECT_PTRS) {
    if (in->direct[lbn] < 0) {
      if (!allocate) {
        return OS_ERR_NOTFOUND;
      }
      os_s32 blk = alloc_block(fs);
      if (blk < 0) {
        return blk;
      }
      in->direct[lbn] = blk;
    }
    return in->direct[lbn];
  }

  os_u32 idx = lbn - OS_FS_DIRECT_PTRS;
  if (idx >= OS_FS_INDIRECT_PTRS) {
    return OS_ERR_FULL;
  }

  if (in->indirect < 0) {
    if (!allocate) {
      return OS_ERR_NOTFOUND;
    }
    os_s32 iblk = alloc_block(fs);
    if (iblk < 0) {
      return iblk;
    }
    for (os_u32 k = 0; k < OS_FS_INDIRECT_PTRS; k++) {
      write_indirect_ptr(fs, iblk, k, -1);
    }
    in->indirect = iblk;
  }

  os_s32 cur = read_indirect_ptr(fs, in->indirect, idx);
  if (cur < 0) {
    if (!allocate) {
      return OS_ERR_NOTFOUND;
    }
    os_s32 blk = alloc_block(fs);
    if (blk < 0) {
      return blk;
    }
    write_indirect_ptr(fs, in->indirect, idx, blk);
    cur = blk;
  }
  return cur;
}

void
fs_format(OsFileSystem *fs)
{
  if (!fs) {
    return;
  }
  os_zero(fs, sizeof(*fs));
  fs->sb.magic        = FS_MAGIC;
  fs->sb.total_inodes = OS_FS_MAX_INODES;
  fs->sb.total_blocks = OS_FS_MAX_BLOCKS;
  fs->sb.block_size   = OS_FS_BLOCK_SIZE;
  fs->sb.free_inodes  = OS_FS_MAX_INODES;
  fs->sb.free_blocks  = OS_FS_MAX_BLOCKS;

  os_s32 root     = alloc_inode(fs, FS_TYPE_DIR);
  fs->sb.root_ino = (root >= 0) ? (os_u32)root : 0;
}

os_s32
fs_mkdir(OsFileSystem *fs, const char *path)
{
  if (!fs || !path) {
    return OS_ERR_INVALID;
  }
  os_u32 parent = 0;
  char   leaf[OS_NAME_LEN];
  os_s32 rc = resolve_parent(fs, path, &parent, leaf);
  if (rc != OS_OK) {
    return rc;
  }
  if (dir_lookup(fs, parent, leaf) >= 0) {
    return OS_ERR_EXISTS;
  }
  os_s32 ino = alloc_inode(fs, FS_TYPE_DIR);
  if (ino < 0) {
    return ino;
  }
  rc = dir_add(fs, parent, leaf, (os_u32)ino);
  if (rc != OS_OK) {
    fs->inodes[ino].nlink = 0;
    free_inode_if_unlinked(fs, (os_u32)ino);
    return rc;
  }
  return OS_OK;
}

os_s32
fs_open(OsFileSystem *fs, const char *path, os_u32 flags)
{
  if (!fs || !path) {
    return OS_ERR_INVALID;
  }
  os_s32 ino = resolve_path(fs, path);
  if (ino < 0) {
    if ((flags & FS_O_CREATE) == 0) {
      return OS_ERR_NOTFOUND;
    }
    os_u32 parent = 0;
    char   leaf[OS_NAME_LEN];
    os_s32 rc = resolve_parent(fs, path, &parent, leaf);
    if (rc != OS_OK) {
      return rc;
    }
    ino = alloc_inode(fs, FS_TYPE_FILE);
    if (ino < 0) {
      return ino;
    }
    rc = dir_add(fs, parent, leaf, (os_u32)ino);
    if (rc != OS_OK) {
      fs->inodes[ino].nlink = 0;
      free_inode_if_unlinked(fs, (os_u32)ino);
      return rc;
    }
  } else if (fs->inodes[ino].type != FS_TYPE_FILE) {
    return OS_ERR_INVALID;
  }

  if ((flags & FS_O_TRUNC) != 0 && (flags & FS_O_WRONLY) != 0) {
    truncate_inode_blocks(fs, &fs->inodes[ino]);
  }

  for (os_u32 fd = 0; fd < OS_FS_MAX_FDS; fd++) {
    if (!fs->fds[fd].in_use) {
      fs->fds[fd].in_use = 1;
      fs->fds[fd].ino    = (os_u32)ino;
      fs->fds[fd].offset = 0;
      fs->fds[fd].flags  = flags;
      fs->total_opens++;
      return (os_s32)fd;
    }
  }
  return OS_ERR_FULL;
}

os_s32
fs_read(OsFileSystem *fs, os_s32 fd, void *buf, os_u32 len)
{
  if (!fs || !buf || fd < 0 || (os_u32)fd >= OS_FS_MAX_FDS || !fs->fds[fd].in_use) {
    return OS_ERR_INVALID;
  }
  FsOpenFile *of = &fs->fds[fd];
  if ((of->flags & FS_O_RDONLY) == 0) {
    return OS_ERR_PERM;
  }
  FsInode *in = &fs->inodes[of->ino];
  if (of->offset >= in->size) {
    return 0;
  }

  os_u32 avail = in->size - of->offset;
  os_u32 todo  = (len < avail) ? len : avail;
  os_u8 *dst   = (os_u8 *)buf;
  os_u32 done  = 0;

  while (done < todo) {
    os_u32 lbn   = of->offset / OS_FS_BLOCK_SIZE;
    os_u32 boff  = of->offset % OS_FS_BLOCK_SIZE;
    os_u32 chunk = OS_FS_BLOCK_SIZE - boff;
    if (chunk > todo - done) {
      chunk = todo - done;
    }
    os_s32 pblk = bmap(fs, in, lbn, 0);
    if (pblk < 0) {
      os_zero(dst + done, chunk);
    } else {
      os_copy(dst + done, &fs->blocks[pblk][boff], chunk);
    }
    of->offset += chunk;
    done       += chunk;
  }
  fs->total_reads++;
  return (os_s32)done;
}

os_s32
fs_write(OsFileSystem *fs, os_s32 fd, const void *buf, os_u32 len)
{
  if (!fs || !buf || fd < 0 || (os_u32)fd >= OS_FS_MAX_FDS || !fs->fds[fd].in_use) {
    return OS_ERR_INVALID;
  }
  FsOpenFile *of = &fs->fds[fd];
  if ((of->flags & FS_O_WRONLY) == 0) {
    return OS_ERR_PERM;
  }
  FsInode *in  = &fs->inodes[of->ino];
  const os_u8 *src = (const os_u8 *)buf;
  os_u32 done  = 0;

  while (done < len) {
    os_u32 lbn   = of->offset / OS_FS_BLOCK_SIZE;
    os_u32 boff  = of->offset % OS_FS_BLOCK_SIZE;
    os_u32 chunk = OS_FS_BLOCK_SIZE - boff;
    if (chunk > len - done) {
      chunk = len - done;
    }
    os_s32 pblk = bmap(fs, in, lbn, 1);
    if (pblk < 0) {
      break;
    }
    os_copy(&fs->blocks[pblk][boff], src + done, chunk);
    of->offset += chunk;
    done       += chunk;
    if (of->offset > in->size) {
      in->size = of->offset;
    }
  }
  fs->total_writes++;
  return (done > 0 || len == 0) ? (os_s32)done : OS_ERR_FULL;
}

os_s32
fs_seek(OsFileSystem *fs, os_s32 fd, os_u32 offset)
{
  if (!fs || fd < 0 || (os_u32)fd >= OS_FS_MAX_FDS || !fs->fds[fd].in_use) {
    return OS_ERR_INVALID;
  }
  fs->fds[fd].offset = offset;
  return OS_OK;
}

os_s32
fs_close(OsFileSystem *fs, os_s32 fd)
{
  if (!fs || fd < 0 || (os_u32)fd >= OS_FS_MAX_FDS || !fs->fds[fd].in_use) {
    return OS_ERR_INVALID;
  }
  os_u32 ino         = fs->fds[fd].ino;
  fs->fds[fd].in_use = 0;
  free_inode_if_unlinked(fs, ino);
  return OS_OK;
}

os_s32
fs_link(OsFileSystem *fs, const char *old_path, const char *new_path)
{
  if (!fs || !old_path || !new_path) {
    return OS_ERR_INVALID;
  }
  os_s32 target = resolve_path(fs, old_path);
  if (target < 0) {
    return target;
  }
  if (fs->inodes[target].type != FS_TYPE_FILE) {
    return OS_ERR_INVALID;
  }
  os_u32 parent = 0;
  char   leaf[OS_NAME_LEN];
  os_s32 rc = resolve_parent(fs, new_path, &parent, leaf);
  if (rc != OS_OK) {
    return rc;
  }
  rc = dir_add(fs, parent, leaf, (os_u32)target);
  if (rc != OS_OK) {
    return rc;
  }
  fs->inodes[target].nlink++;
  return OS_OK;
}

os_s32
fs_unlink(OsFileSystem *fs, const char *path)
{
  if (!fs || !path) {
    return OS_ERR_INVALID;
  }
  os_u32 parent = 0;
  char   leaf[OS_NAME_LEN];
  os_s32 rc = resolve_parent(fs, path, &parent, leaf);
  if (rc != OS_OK) {
    return rc;
  }
  os_u32 ino = 0;
  rc         = dir_remove(fs, parent, leaf, &ino);
  if (rc != OS_OK) {
    return rc;
  }
  if (fs->inodes[ino].nlink > 0) {
    fs->inodes[ino].nlink--;
  }
  free_inode_if_unlinked(fs, ino);
  return OS_OK;
}

os_s32
fs_stat(const OsFileSystem *fs, const char *path, FsStat *out)
{
  if (!fs || !path || !out) {
    return OS_ERR_INVALID;
  }
  os_s32 ino = resolve_path(fs, path);
  if (ino < 0) {
    return ino;
  }
  const FsInode *in = &fs->inodes[ino];
  os_u32 blks       = 0;
  for (os_u32 d = 0; d < OS_FS_DIRECT_PTRS; d++) {
    if (in->direct[d] >= 0) {
      blks++;
    }
  }
  if (in->indirect >= 0) {
    blks++; /* Count indirect pointer block itself */
    for (os_u32 k = 0; k < OS_FS_INDIRECT_PTRS; k++) {
      if (read_indirect_ptr(fs, in->indirect, k) >= 0) {
        blks++;
      }
    }
  }
  out->type        = in->type;
  out->ino         = (os_u32)ino;
  out->nlink       = in->nlink;
  out->size        = in->size;
  out->blocks_used = blks;
  return OS_OK;
}

os_s32
fs_dir_count(const OsFileSystem *fs, const char *path)
{
  if (!fs || !path) {
    return OS_ERR_INVALID;
  }
  os_s32 ino = resolve_path(fs, path);
  if (ino < 0 || fs->inodes[ino].type != FS_TYPE_DIR) {
    return OS_ERR_INVALID;
  }
  os_s32 count = 0;
  for (os_u32 i = 0; i < OS_FS_MAX_DIR_ENTRIES; i++) {
    if (fs->dirs[ino][i].used) {
      count++;
    }
  }
  return count;
}
