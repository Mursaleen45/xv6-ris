#include "arch/mod01_if_stage.h"
#include "arch/mod09_branch_predictor.h"

void
if_init(IFStage *stage)
{
  arch_zero(stage, sizeof(*stage));
  for (arch_u32 i = 0; i < ARCH_IMEM_WORDS; i++) {
    stage->imem[i] = ARCH_NOP_INSTR;
  }
}

int
if_load_program(IFStage *stage, const arch_u32 *words, arch_u32 count)
{
  if (!stage || !words || count > ARCH_IMEM_WORDS) {
    return -1;
  }
  if_init(stage);
  for (arch_u32 i = 0; i < count; i++) {
    stage->imem[i] = words[i];
  }
  stage->prog_words = count;
  stage->pc = 0;
  return 0;
}

arch_u32
if_fetch_word(const IFStage *stage, arch_u32 pc)
{
  if ((pc & 0x3u) != 0) {
    return ARCH_NOP_INSTR;
  }
  arch_u32 word_idx = pc >> 2;
  if (word_idx >= stage->prog_words || word_idx >= ARCH_IMEM_WORDS) {
    return ARCH_NOP_INSTR;
  }
  return stage->imem[word_idx];
}

void
if_set_pc(IFStage *stage, arch_u32 new_pc)
{
  stage->pc = new_pc & ~0x3u;
}

void
if_step(IFStage *stage,
        const BranchPredictor *bp,
        IF_ID_Reg *if_id_out,
        arch_u8 stall,
        arch_u8 flush,
        arch_u8 redirect_en,
        arch_u32 redirect_pc)
{
  /* Redirect (branch misprediction / taken jump) overrides fetch and flushes IF/ID */
  if (redirect_en) {
    stage->pc = redirect_pc & ~0x3u;
    stage->flush_count++;
    arch_zero(if_id_out, sizeof(*if_id_out));
    if_id_out->instr = ARCH_NOP_INSTR;
    return;
  }

  /* Stall holds PC and preserves existing IF/ID register */
  if (stall) {
    stage->stall_count++;
    return;
  }

  /* Explicit flush injects a bubble into IF/ID */
  if (flush) {
    stage->flush_count++;
    arch_zero(if_id_out, sizeof(*if_id_out));
    if_id_out->instr = ARCH_NOP_INSTR;
    return;
  }

  arch_u32 cur_pc = stage->pc;
  arch_u32 word_idx = cur_pc >> 2;

  /* End of loaded program emits invalid NOP bubble without advancing past bounds */
  if (word_idx >= stage->prog_words) {
    arch_zero(if_id_out, sizeof(*if_id_out));
    if_id_out->pc = cur_pc;
    if_id_out->pc_plus4 = cur_pc + 4u;
    if_id_out->instr = ARCH_NOP_INSTR;
    if_id_out->valid = 0;
    return;
  }

  arch_u32 instr = stage->imem[word_idx];
  arch_u32 pc_plus4 = cur_pc + 4u;
  arch_u8 pred_taken = 0;
  arch_u32 pred_target = pc_plus4;

  /* Query Module 9 (Branch Predictor + BTB) only for branch/JAL opcodes */
  arch_u32 opcode = instr & 0x7Fu;
  if (bp && (opcode == 0x63u || opcode == 0x6Fu)) {
    bp_predict_const(bp, cur_pc, &pred_taken, &pred_target);
  }

  if_id_out->valid = 1;
  if_id_out->pc = cur_pc;
  if_id_out->pc_plus4 = pc_plus4;
  if_id_out->instr = instr;
  if_id_out->pred_taken = pred_taken;
  if_id_out->pred_target = pred_taken ? pred_target : pc_plus4;

  stage->pc = pred_taken ? pred_target : pc_plus4;
  stage->fetched_count++;
}
