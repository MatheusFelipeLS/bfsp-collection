#ifndef DING_BNEH_H
#define DING_BNEH_H

#include <cstddef>
#include <vector>

#include "Instance.h"
#include "constructions/NEH.h"

// Ding, Song, Gupta, Wang, Zhang & Wu - "New block properties for flowshop
// scheduling with blocking and their application in an iterated greedy
// algorithm" (IJPR, 2016; Ding.md), Sec. 3.3, Algorithm B-NEH.
//
// The unit of work is the construction phase of B-IG: remove the job at
// position r of a complete sequence and reinsert it at the position (other than
// r) that minimises the makespan. Unlike HyprrLS (first-improvement sweep, one
// critical path per accepted move, fixed threshold Cmax(s)), B-NEH is adaptive:
//   - every candidate pi^k that is actually evaluated has its own critical path
//     analysed, and gives a lower bound Cmax(pi^k) + Delta_kq for every later
//     position (moving the job from k to that position inside pi^k);
//   - LB(pi^i) = max of all the bounds received so far;
//   - UB = best makespan found so far; pi^i is skipped when LB(pi^i) >= UB.
//
// The bound itself (Theorems 2-4) reuses the critical-path decomposition of the
// HyPRR port (HyprrLS::critical_path / insertion_lb, validated against the
// original code), with three changes needed by B-NEH:
//   - "no bound" is a sentinel, not -1: in B-NEH a bound is Cmax(pi^k) + Delta
//     with Cmax(pi^k) possibly > UB, so -1 would prune unjustified moves;
//   - the theorems only cover moves to ANOTHER block (q != k): same-block
//     moves get no bound (that is the classic property, not Ding's);
//   - Theorem 4 (T-sequence) uses per-job prefix sums -> O(1) as in the paper,
//     instead of a loop over the block's machines.
class DingBNEH {
  public:
    enum class Mode {
        Naive,     // baseline: every position rebuilt and fully recomputed, O(n*m) each
        Taillard,  // baseline: NEH::mtaillard_best_insertion (heads/tails + early cut-off)
        BNehNaive, // B-NEH, evaluated candidates fully recomputed (the paper's
                   // "O(1) bound vs O(mn) exact evaluation" setting)
        BNehHeads, // B-NEH, evaluated candidate reuses the heads of the reduced
                   // sequence for rows < i and recomputes rows i..n-1 (its full
                   // departure matrix is needed for the critical path)
        LastRef,   // one reference only: the job at the last position (its
                   // departure matrix = heads + one row, O(m)), bounds from it,
                   // remaining positions scored with Taillard + cut-off.
                   // Same best makespan; on ties the position may differ.
    };

    struct Best {
        size_t pos = 0;
        size_t cost = 0;
    };

    struct Work {
        size_t candidates = 0;       // positions considered (r excluded)
        size_t pruned = 0;           // of those, skipped by the bound
        size_t pruned_improving = 0; // pruned positions strictly better than the returned best (audit only)
        bool audit = false;          // evaluate every pruned position exactly
    };

    explicit DingBNEH(Instance &instance);

    // Removes seq[r] and returns its best reinsertion position (!= r) and the
    // resulting makespan. First argmin in every mode except LastRef.
    Best reinsert(const std::vector<size_t> &seq, size_t r, Mode mode);

    Work &work() { return m_work; }

  private:
    struct Block {
        int index;
        int type; // GH (normal) = 1, ST (anti) = -1, T (T-sequence) = 0
        int sm;
        int em;
        int ji;
        int jf;
        bool joined;
    };
    struct JobInfo {
        int n_blocks;
        int b;
        int i1;
    };

    Best naive(size_t a, size_t r);
    Best bneh(size_t a, size_t r, bool heads);
    Best last_ref(size_t a, size_t r);

    void reduced_heads();
    void reduced_tails();
    void build_candidate(size_t a, size_t i);
    size_t full_eval();
    size_t heads_eval(size_t a, size_t i);
    size_t taillard_eval(size_t a, size_t i, size_t bound);

    void critical_path();
    long delta(int k, int i) const;
    long range_sum(size_t job, int lo, int hi) const;
    void audit_pruned(size_t a, size_t i);

    void head_row(const std::vector<size_t> &prev, size_t job, std::vector<size_t> &out) const;
    void tail_row(const std::vector<size_t> &next, size_t job, std::vector<size_t> &out) const;

    Instance &m_instance;
    NEH m_neh;
    size_t m_n;
    size_t m_m;
    Work m_work;

    std::vector<size_t> m_zero;
    std::vector<size_t> m_reduced;                  // seq without seq[r]
    std::vector<size_t> m_cand;                     // candidate pi^i
    std::vector<std::vector<size_t>> m_e;           // heads of the reduced sequence
    std::vector<std::vector<size_t>> m_q;           // tails of the reduced sequence (+1 zero row)
    std::vector<std::vector<size_t>> m_d;           // departure rows of the candidate
    std::vector<const std::vector<size_t> *> m_rows; // candidate's departure matrix (rows from m_e or m_d)
    std::vector<size_t> m_row;                      // scratch row
    std::vector<long> m_lb;                         // LB(pi^i)
    std::vector<std::vector<long>> m_prefix;        // m_prefix[job][c] = sum_{c' < c} p(job, c')
    std::vector<size_t> m_pruned_cost;              // audit: exact makespan of each pruned position

    std::vector<Block> m_blocks;
    std::vector<JobInfo> m_jobs;
};

#endif
