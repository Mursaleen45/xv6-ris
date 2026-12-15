#include "os/mod08_disk_sched.h"

static void
sort_u32(os_u32 *arr, os_u32 n)
{
  for (os_u32 i = 1; i < n; i++) {
    os_u32 key = arr[i];
    os_u32 j   = i;
    while (j > 0 && arr[j - 1u] > key) {
      arr[j] = arr[j - 1u];
      j--;
    }
    arr[j] = key;
  }
}

static void
move_head(DiskSchedResult *res, os_u32 *head, os_s32 *cur_dir, os_u32 target,
          os_u8 record_service)
{
  os_u32 dist = os_abs_diff(*head, target);
  if (target != *head) {
    os_s32 new_dir = (target > *head) ? 1 : -1;
    if (*cur_dir != 0 && new_dir != *cur_dir) {
      res->direction_reversals++;
    }
    *cur_dir = new_dir;
  }
  res->total_seek += dist;
  if (dist > res->max_single_seek) {
    res->max_single_seek = dist;
  }
  *head = target;
  if (record_service && res->serviced_count < OS_DISK_MAX_REQS) {
    res->order[res->serviced_count++] = target;
  }
}

os_s32
disk_schedule(DiskSchedAlgo algo, os_u32 max_cylinders,
              os_u32 initial_head, os_s32 initial_dir,
              const os_u32 *requests, os_u32 count,
              DiskSchedResult *out)
{
  if (!out || max_cylinders == 0 || initial_head >= max_cylinders ||
      count > OS_DISK_MAX_REQS || (count > 0 && !requests)) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < count; i++) {
    if (requests[i] >= max_cylinders) {
      return OS_ERR_INVALID;
    }
  }

  os_zero(out, sizeof(*out));
  out->algo          = algo;
  out->max_cylinders = max_cylinders;
  out->initial_head  = initial_head;
  out->initial_dir   = (initial_dir >= 0) ? 1 : -1;

  os_u32 head    = initial_head;
  os_s32 cur_dir = out->initial_dir;

  if (count == 0) {
    out->final_head = head;
    return OS_OK;
  }

  if (algo == DISK_FCFS) {
    for (os_u32 i = 0; i < count; i++) {
      move_head(out, &head, &cur_dir, requests[i], 1);
    }
  } else if (algo == DISK_SSTF) {
    os_u8 done[OS_DISK_MAX_REQS];
    os_zero(done, sizeof(done));
    for (os_u32 step = 0; step < count; step++) {
      os_s32 best_i    = -1;
      os_u32 best_dist = 0xFFFFFFFFu;
      for (os_u32 i = 0; i < count; i++) {
        if (done[i]) {
          continue;
        }
        os_u32 d = os_abs_diff(head, requests[i]);
        if (d < best_dist) {
          best_dist = d;
          best_i    = (os_s32)i;
        }
      }
      if (best_i >= 0) {
        done[best_i] = 1;
        move_head(out, &head, &cur_dir, requests[best_i], 1);
      }
    }
  } else {
    /* Partition requests into left (< head) and right (>= head) sorted lists */
    os_u32 left[OS_DISK_MAX_REQS];
    os_u32 right[OS_DISK_MAX_REQS];
    os_u32 n_left  = 0;
    os_u32 n_right = 0;

    for (os_u32 i = 0; i < count; i++) {
      if (requests[i] < initial_head) {
        left[n_left++] = requests[i];
      } else {
        right[n_right++] = requests[i];
      }
    }
    sort_u32(left, n_left);
    sort_u32(right, n_right);

    if (out->initial_dir >= 0) {
      /* Sweep ascending first */
      for (os_u32 i = 0; i < n_right; i++) {
        move_head(out, &head, &cur_dir, right[i], 1);
      }
      if (n_left > 0) {
        if (algo == DISK_SCAN) {
          move_head(out, &head, &cur_dir, max_cylinders - 1u, 0);
          for (os_u32 i = n_left; i > 0; i--) {
            move_head(out, &head, &cur_dir, left[i - 1u], 1);
          }
        } else if (algo == DISK_LOOK) {
          for (os_u32 i = n_left; i > 0; i--) {
            move_head(out, &head, &cur_dir, left[i - 1u], 1);
          }
        } else if (algo == DISK_CSCAN) {
          move_head(out, &head, &cur_dir, max_cylinders - 1u, 0);
          move_head(out, &head, &cur_dir, 0, 0);
          for (os_u32 i = 0; i < n_left; i++) {
            move_head(out, &head, &cur_dir, left[i], 1);
          }
        } else if (algo == DISK_CLOOK) {
          for (os_u32 i = 0; i < n_left; i++) {
            move_head(out, &head, &cur_dir, left[i], 1);
          }
        }
      }
    } else {
      /* Sweep descending first */
      for (os_u32 i = n_left; i > 0; i--) {
        move_head(out, &head, &cur_dir, left[i - 1u], 1);
      }
      if (n_right > 0) {
        if (algo == DISK_SCAN) {
          move_head(out, &head, &cur_dir, 0, 0);
          for (os_u32 i = 0; i < n_right; i++) {
            move_head(out, &head, &cur_dir, right[i], 1);
          }
        } else if (algo == DISK_LOOK) {
          for (os_u32 i = 0; i < n_right; i++) {
            move_head(out, &head, &cur_dir, right[i], 1);
          }
        } else if (algo == DISK_CSCAN) {
          move_head(out, &head, &cur_dir, 0, 0);
          move_head(out, &head, &cur_dir, max_cylinders - 1u, 0);
          for (os_u32 i = n_right; i > 0; i--) {
            move_head(out, &head, &cur_dir, right[i - 1u], 1);
          }
        } else if (algo == DISK_CLOOK) {
          for (os_u32 i = n_right; i > 0; i--) {
            move_head(out, &head, &cur_dir, right[i - 1u], 1);
          }
        }
      }
    }
  }

  out->final_head    = head;
  out->avg_seek_x100 = (out->total_seek * 100u) / count;
  return OS_OK;
}

const char *
disk_algo_name(DiskSchedAlgo algo)
{
  switch (algo) {
  case DISK_FCFS:  return "FCFS";
  case DISK_SSTF:  return "SSTF";
  case DISK_SCAN:  return "SCAN";
  case DISK_CSCAN: return "C-SCAN";
  case DISK_LOOK:  return "LOOK";
  case DISK_CLOOK: return "C-LOOK";
  default:         return "Unknown";
  }
}
