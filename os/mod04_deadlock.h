#ifndef OS_MOD04_DEADLOCK_H
#define OS_MOD04_DEADLOCK_H

#include "os/os_types.h"

/*
 * Module 04: Deadlock Avoidance & Detection
 * Implements:
 *   1. Banker's Algorithm (Dijkstra) - Safety algorithm + tentative
 *      resource-request evaluation with automatic rollback on unsafe state.
 *   2. Wait-For Graph (WFG) - Directed graph cycle detection via 3-color DFS
 *      plus priority-based victim selection for deadlock recovery.
 */

typedef struct {
  os_u32 num_procs;
  os_u32 num_res;
  os_u32 total[OS_MAX_RES_TYPES];
  os_u32 available[OS_MAX_RES_TYPES];
  os_u32 max_need[OS_BANKER_MAX_PROCS][OS_MAX_RES_TYPES];
  os_u32 allocated[OS_BANKER_MAX_PROCS][OS_MAX_RES_TYPES];
  os_u32 need[OS_BANKER_MAX_PROCS][OS_MAX_RES_TYPES];

  /* Telemetry */
  os_u32 safety_checks;
  os_u32 requests_granted;
  os_u32 requests_denied_unsafe;
  os_u32 releases_count;
} OsBanker;

typedef struct {
  os_u32 num_nodes;
  os_u8  adj[OS_WFG_MAX_NODES][OS_WFG_MAX_NODES]; /* adj[u][v]=1 => u waits for v */
  os_u32 detections_run;
  os_u32 deadlocks_found;
  os_u32 recoveries_done;
} OsWaitForGraph;

/* Banker's Algorithm API */
os_s32 banker_init(OsBanker *b, os_u32 num_procs, os_u32 num_res,
                   const os_u32 *total_res);
os_s32 banker_set_process(OsBanker *b, os_u32 p_idx,
                          const os_u32 *max_claim, const os_u32 *initial_alloc);
os_u8  banker_is_safe(OsBanker *b, os_u32 *safe_seq_out, os_u32 *seq_len_out);
os_s32 banker_request(OsBanker *b, os_u32 p_idx, const os_u32 *req);
os_s32 banker_release(OsBanker *b, os_u32 p_idx, const os_u32 *rel);

/* Wait-For Graph API */
os_s32 wfg_init(OsWaitForGraph *g, os_u32 num_nodes);
os_s32 wfg_add_edge(OsWaitForGraph *g, os_u32 waiter, os_u32 holder);
os_s32 wfg_remove_edge(OsWaitForGraph *g, os_u32 waiter, os_u32 holder);
os_s32 wfg_clear_node(OsWaitForGraph *g, os_u32 node);
os_u8  wfg_detect_cycle(OsWaitForGraph *g, os_u32 *cycle_out, os_u32 *cycle_len_out);
os_s32 wfg_recover_victim(OsWaitForGraph *g, const os_u32 *priorities);

#endif /* OS_MOD04_DEADLOCK_H */
