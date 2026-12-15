#include "os/mod04_deadlock.h"

/* ================= Banker's Algorithm ================= */

os_s32
banker_init(OsBanker *b, os_u32 num_procs, os_u32 num_res,
            const os_u32 *total_res)
{
  if (!b || !total_res || num_procs == 0 || num_procs > OS_BANKER_MAX_PROCS ||
      num_res == 0 || num_res > OS_MAX_RES_TYPES) {
    return OS_ERR_INVALID;
  }
  os_zero(b, sizeof(*b));
  b->num_procs = num_procs;
  b->num_res   = num_res;
  for (os_u32 r = 0; r < num_res; r++) {
    b->total[r]     = total_res[r];
    b->available[r] = total_res[r];
  }
  return OS_OK;
}

os_s32
banker_set_process(OsBanker *b, os_u32 p_idx,
                   const os_u32 *max_claim, const os_u32 *initial_alloc)
{
  if (!b || !max_claim || !initial_alloc || p_idx >= b->num_procs) {
    return OS_ERR_INVALID;
  }

  /* Validate claim and available budget before mutating state */
  for (os_u32 r = 0; r < b->num_res; r++) {
    if (initial_alloc[r] > max_claim[r]) {
      return OS_ERR_INVALID;
    }
    if (max_claim[r] > b->total[r]) {
      return OS_ERR_INVALID;
    }
    os_u32 new_avail = b->available[r] + b->allocated[p_idx][r];
    if (initial_alloc[r] > new_avail) {
      return OS_ERR_NOMEM;
    }
  }

  for (os_u32 r = 0; r < b->num_res; r++) {
    b->available[r]       = b->available[r] + b->allocated[p_idx][r] - initial_alloc[r];
    b->max_need[p_idx][r] = max_claim[r];
    b->allocated[p_idx][r] = initial_alloc[r];
    b->need[p_idx][r]     = max_claim[r] - initial_alloc[r];
  }
  return OS_OK;
}

os_u8
banker_is_safe(OsBanker *b, os_u32 *safe_seq_out, os_u32 *seq_len_out)
{
  if (seq_len_out) {
    *seq_len_out = 0;
  }
  if (!b) {
    return 0;
  }

  os_u32 work[OS_MAX_RES_TYPES];
  os_u8  finish[OS_BANKER_MAX_PROCS];
  os_u32 seq[OS_BANKER_MAX_PROCS];
  os_u32 count = 0;

  os_zero(finish, sizeof(finish));
  for (os_u32 r = 0; r < b->num_res; r++) {
    work[r] = b->available[r];
  }

  b->safety_checks++;

  while (count < b->num_procs) {
    os_u8 progressed = 0;
    for (os_u32 p = 0; p < b->num_procs; p++) {
      if (finish[p]) {
        continue;
      }
      os_u8 can_finish = 1;
      for (os_u32 r = 0; r < b->num_res; r++) {
        if (b->need[p][r] > work[r]) {
          can_finish = 0;
          break;
        }
      }
      if (can_finish) {
        for (os_u32 r = 0; r < b->num_res; r++) {
          work[r] += b->allocated[p][r];
        }
        finish[p]    = 1;
        seq[count++] = p;
        progressed   = 1;
      }
    }
    if (!progressed) {
      return 0; /* Unsafe state */
    }
  }

  if (safe_seq_out) {
    for (os_u32 i = 0; i < count; i++) {
      safe_seq_out[i] = seq[i];
    }
  }
  if (seq_len_out) {
    *seq_len_out = count;
  }
  return 1;
}

os_s32
banker_request(OsBanker *b, os_u32 p_idx, const os_u32 *req)
{
  if (!b || !req || p_idx >= b->num_procs) {
    return OS_ERR_INVALID;
  }

  for (os_u32 r = 0; r < b->num_res; r++) {
    if (req[r] > b->need[p_idx][r]) {
      return OS_ERR_INVALID; /* Exceeded declared max claim */
    }
    if (req[r] > b->available[r]) {
      return OS_ERR_WOULDBLOCK; /* Insufficient free resources right now */
    }
  }

  /* Tentatively allocate */
  for (os_u32 r = 0; r < b->num_res; r++) {
    b->available[r]        -= req[r];
    b->allocated[p_idx][r] += req[r];
    b->need[p_idx][r]      -= req[r];
  }

  if (banker_is_safe(b, 0, 0)) {
    b->requests_granted++;
    return OS_OK;
  }

  /* Roll back unsafe allocation */
  for (os_u32 r = 0; r < b->num_res; r++) {
    b->available[r]        += req[r];
    b->allocated[p_idx][r] -= req[r];
    b->need[p_idx][r]      += req[r];
  }
  b->requests_denied_unsafe++;
  return OS_ERR_DEADLOCK;
}

os_s32
banker_release(OsBanker *b, os_u32 p_idx, const os_u32 *rel)
{
  if (!b || !rel || p_idx >= b->num_procs) {
    return OS_ERR_INVALID;
  }
  for (os_u32 r = 0; r < b->num_res; r++) {
    if (rel[r] > b->allocated[p_idx][r]) {
      return OS_ERR_INVALID;
    }
  }
  for (os_u32 r = 0; r < b->num_res; r++) {
    b->allocated[p_idx][r] -= rel[r];
    b->available[r]        += rel[r];
    b->need[p_idx][r]      += rel[r];
  }
  b->releases_count++;
  return OS_OK;
}

/* ================= Wait-For Graph (WFG) ================= */

os_s32
wfg_init(OsWaitForGraph *g, os_u32 num_nodes)
{
  if (!g || num_nodes == 0 || num_nodes > OS_WFG_MAX_NODES) {
    return OS_ERR_INVALID;
  }
  os_zero(g, sizeof(*g));
  g->num_nodes = num_nodes;
  return OS_OK;
}

os_s32
wfg_add_edge(OsWaitForGraph *g, os_u32 waiter, os_u32 holder)
{
  if (!g || waiter >= g->num_nodes || holder >= g->num_nodes) {
    return OS_ERR_INVALID;
  }
  g->adj[waiter][holder] = 1;
  return OS_OK;
}

os_s32
wfg_remove_edge(OsWaitForGraph *g, os_u32 waiter, os_u32 holder)
{
  if (!g || waiter >= g->num_nodes || holder >= g->num_nodes) {
    return OS_ERR_INVALID;
  }
  g->adj[waiter][holder] = 0;
  return OS_OK;
}

os_s32
wfg_clear_node(OsWaitForGraph *g, os_u32 node)
{
  if (!g || node >= g->num_nodes) {
    return OS_ERR_INVALID;
  }
  for (os_u32 i = 0; i < g->num_nodes; i++) {
    g->adj[node][i] = 0;
    g->adj[i][node] = 0;
  }
  return OS_OK;
}

static os_u8
wfg_dfs(const OsWaitForGraph *g, os_u32 u, os_u8 *color, os_s32 *parent,
        os_u32 *cycle_out, os_u32 *cycle_len_out)
{
  color[u] = 1; /* GRAY: on current DFS recursion stack */
  for (os_u32 v = 0; v < g->num_nodes; v++) {
    if (!g->adj[u][v]) {
      continue;
    }
    if (color[v] == 1) {
      /* Back-edge u -> v found: reconstruct cycle */
      os_u32 rev[OS_WFG_MAX_NODES];
      os_u32 len = 0;
      os_s32 cur = (os_s32)u;
      while (cur >= 0 && len < OS_WFG_MAX_NODES) {
        rev[len++] = (os_u32)cur;
        if ((os_u32)cur == v) {
          break;
        }
        cur = parent[cur];
      }
      if (cycle_out) {
        for (os_u32 i = 0; i < len; i++) {
          cycle_out[i] = rev[len - 1u - i];
        }
      }
      if (cycle_len_out) {
        *cycle_len_out = len;
      }
      return 1;
    }
    if (color[v] == 0) {
      parent[v] = (os_s32)u;
      if (wfg_dfs(g, v, color, parent, cycle_out, cycle_len_out)) {
        return 1;
      }
    }
  }
  color[u] = 2; /* BLACK: completely explored */
  return 0;
}

os_u8
wfg_detect_cycle(OsWaitForGraph *g, os_u32 *cycle_out, os_u32 *cycle_len_out)
{
  if (cycle_len_out) {
    *cycle_len_out = 0;
  }
  if (!g) {
    return 0;
  }
  os_u8  color[OS_WFG_MAX_NODES];
  os_s32 parent[OS_WFG_MAX_NODES];
  os_zero(color, sizeof(color));
  for (os_u32 i = 0; i < OS_WFG_MAX_NODES; i++) {
    parent[i] = -1;
  }

  g->detections_run++;
  for (os_u32 u = 0; u < g->num_nodes; u++) {
    if (color[u] == 0) {
      if (wfg_dfs(g, u, color, parent, cycle_out, cycle_len_out)) {
        g->deadlocks_found++;
        return 1;
      }
    }
  }
  return 0;
}

os_s32
wfg_recover_victim(OsWaitForGraph *g, const os_u32 *priorities)
{
  if (!g) {
    return OS_ERR_INVALID;
  }
  os_u32 cycle[OS_WFG_MAX_NODES];
  os_u32 len = 0;
  if (!wfg_detect_cycle(g, cycle, &len) || len == 0) {
    return OS_ERR_NOTFOUND;
  }

  /* Pick victim with numerically largest priority value (lowest urgency) */
  os_u32 victim = cycle[0];
  for (os_u32 i = 1; i < len; i++) {
    os_u32 node = cycle[i];
    if (priorities) {
      if (priorities[node] > priorities[victim]) {
        victim = node;
      }
    } else if (node > victim) {
      victim = node;
    }
  }

  wfg_clear_node(g, victim);
  g->recoveries_done++;
  return (os_s32)victim;
}
