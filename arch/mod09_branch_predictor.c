#include "arch/mod09_branch_predictor.h"

static arch_u32
bp_index(arch_u32 pc)
{
  return (pc >> 2) & (ARCH_BP_ENTRIES - 1u);
}

static arch_u32
bp_tag(arch_u32 pc)
{
  return pc >> 8;
}

void
bp_init(BranchPredictor *bp, BranchPredMode mode)
{
  arch_zero(bp, sizeof(*bp));
  bp->mode = mode;

  /* Initialize 2-bit counters to Weakly Not Taken (1) and 1-bit to Not Taken (0) */
  for (arch_u32 i = 0; i < ARCH_BP_ENTRIES; i++) {
    bp->pht[i] = (mode == BP_TWO_BIT_BIMODAL) ? 1u : 0u;
  }
}

void
bp_predict_const(const BranchPredictor *bp,
                 arch_u32 pc,
                 arch_u8 *pred_taken,
                 arch_u32 *pred_target)
{
  *pred_taken = 0;
  *pred_target = pc + 4u;

  if (!bp || bp->mode == BP_STATIC_NOT_TAKEN) {
    return;
  }

  arch_u32 idx = bp_index(pc);
  arch_u32 tag = bp_tag(pc);
  const BTBEntry *entry = &bp->btb[idx];

  /* Only predict taken if BTB holds a valid matching target */
  if (!entry->valid || entry->tag != tag) {
    return;
  }

  arch_u8 dir_taken = 0;
  if (bp->mode == BP_ONE_BIT) {
    dir_taken = (bp->pht[idx] >= 1u) ? 1u : 0u;
  } else { /* BP_TWO_BIT_BIMODAL: 0=SNT, 1=WNT, 2=WT, 3=ST */
    dir_taken = (bp->pht[idx] >= 2u) ? 1u : 0u;
  }

  if (dir_taken) {
    *pred_taken = 1;
    *pred_target = entry->target;
  }
}

void
bp_predict(BranchPredictor *bp,
           arch_u32 pc,
           arch_u8 *pred_taken,
           arch_u32 *pred_target)
{
  bp_predict_const(bp, pc, pred_taken, pred_target);
  if (!bp || bp->mode == BP_STATIC_NOT_TAKEN) {
    return;
  }
  arch_u32 idx = bp_index(pc);
  arch_u32 tag = bp_tag(pc);
  if (bp->btb[idx].valid && bp->btb[idx].tag == tag) {
    bp->btb_hits++;
  } else {
    bp->btb_misses++;
  }
}

void
bp_update(BranchPredictor *bp,
          arch_u32 pc,
          arch_u8 actual_taken,
          arch_u32 actual_target,
          arch_u8 was_correct)
{
  if (!bp) return;

  bp->predictions++;
  if (was_correct) {
    bp->correct++;
  } else {
    bp->mispredictions++;
  }

  if (bp->mode == BP_STATIC_NOT_TAKEN) {
    return;
  }

  arch_u32 idx = bp_index(pc);
  arch_u32 tag = bp_tag(pc);

  if (bp->btb[idx].valid && bp->btb[idx].tag == tag) {
    bp->btb_hits++;
  } else {
    bp->btb_misses++;
  }

  /* Update BTB when branch/jump is taken */
  if (actual_taken) {
    bp->btb[idx].valid  = 1;
    bp->btb[idx].tag    = tag;
    bp->btb[idx].target = actual_target;
  }

  /* Update PHT state machine */
  if (bp->mode == BP_ONE_BIT) {
    bp->pht[idx] = actual_taken ? 1u : 0u;
  } else { /* BP_TWO_BIT_BIMODAL saturating counter [0..3] */
    if (actual_taken) {
      if (bp->pht[idx] < 3u) bp->pht[idx]++;
    } else {
      if (bp->pht[idx] > 0u) bp->pht[idx]--;
    }
  }
}

/* Returns prediction accuracy in hundredths of a percent (e.g. 9500 = 95.00%) */
arch_u32
bp_accuracy_x100(const BranchPredictor *bp)
{
  if (!bp || bp->predictions == 0) {
    return 10000u;
  }
  return (arch_u32)(((arch_u64)bp->correct * 10000u) / bp->predictions);
}
