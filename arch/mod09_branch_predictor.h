#ifndef ARCH_MOD09_BRANCH_PREDICTOR_H
#define ARCH_MOD09_BRANCH_PREDICTOR_H

#include "arch/arch_types.h"

/*
 * Module 9: Dynamic Branch Predictor + Branch Target Buffer (BTB)
 * - 3 modes: Static Not-Taken, 1-Bit Dynamic, 2-Bit Saturating Bimodal FSM
 * - 64-entry Pattern History Table (PHT) + 64-entry Tag-checked BTB
 * - Prediction accuracy and BTB hit/miss telemetry
 */

void     bp_init(BranchPredictor *bp, BranchPredMode mode);
void     bp_predict_const(const BranchPredictor *bp,
                          arch_u32 pc,
                          arch_u8 *pred_taken,
                          arch_u32 *pred_target);
void     bp_predict(BranchPredictor *bp,
                    arch_u32 pc,
                    arch_u8 *pred_taken,
                    arch_u32 *pred_target);
void     bp_update(BranchPredictor *bp,
                   arch_u32 pc,
                   arch_u8 actual_taken,
                   arch_u32 actual_target,
                   arch_u8 was_correct);
arch_u32 bp_accuracy_x100(const BranchPredictor *bp);

#endif /* ARCH_MOD09_BRANCH_PREDICTOR_H */
