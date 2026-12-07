#include "speedups/DingBNEH.h"

#include <algorithm>
#include <limits>

// See include/speedups/DingBNEH.h.

namespace {
constexpr long NO_BOUND = std::numeric_limits<long>::min();
constexpr size_t NONE = std::numeric_limits<size_t>::max();
} // namespace

DingBNEH::DingBNEH(Instance &instance)
    : m_instance(instance), m_neh(instance), m_n(instance.num_jobs()), m_m(instance.num_machines()) {
    m_zero.assign(m_m, 0);
    m_reduced.reserve(m_n);
    m_cand.reserve(m_n);
    m_e.assign(m_n, std::vector<size_t>(m_m, 0));
    m_q.assign(m_n + 1, std::vector<size_t>(m_m, 0));
    m_d.assign(m_n, std::vector<size_t>(m_m, 0));
    m_rows.assign(m_n, nullptr);
    m_row.assign(m_m, 0);
    m_lb.assign(m_n, NO_BOUND);
    m_jobs.resize(m_n);
    m_prefix.assign(m_n, std::vector<long>(m_m + 1, 0));
    for (size_t job = 0; job < m_n; job++) {
        for (size_t c = 0; c < m_m; c++) {
            m_prefix[job][c + 1] = m_prefix[job][c] + m_instance.p(job, c);
        }
    }
}

// ---------------------------------------------------------------------------
// Row recurrences (same as HyprrLS): a zero row stands for "no previous / next".
// ---------------------------------------------------------------------------
void DingBNEH::head_row(const std::vector<size_t> &prev, size_t job, std::vector<size_t> &out) const {
    const size_t m = m_m;
    out[0] = std::max(prev[0] + (size_t)m_instance.p(job, 0), prev[1]);
    for (size_t c = 1; c + 1 < m; c++) {
        out[c] = std::max(out[c - 1] + (size_t)m_instance.p(job, c), prev[c + 1]);
    }
    out[m - 1] = out[m - 2] + (size_t)m_instance.p(job, m - 1);
}

void DingBNEH::tail_row(const std::vector<size_t> &next, size_t job, std::vector<size_t> &out) const {
    const size_t m = m_m;
    out[m - 1] = std::max(next[m - 1] + (size_t)m_instance.p(job, m - 1), next[m - 2]);
    for (size_t c = m - 2; c >= 1; c--) {
        out[c] = std::max(out[c + 1] + (size_t)m_instance.p(job, c), next[c - 1]);
    }
    out[0] = out[1] + (size_t)m_instance.p(job, 0);
}

void DingBNEH::reduced_heads() {
    for (size_t t = 0; t < m_reduced.size(); t++) {
        head_row(t == 0 ? m_zero : m_e[t - 1], m_reduced[t], m_e[t]);
    }
}

void DingBNEH::reduced_tails() {
    const size_t l = m_reduced.size();
    m_q[l] = m_zero;
    for (size_t t = l; t-- > 0;) {
        tail_row(m_q[t + 1], m_reduced[t], m_q[t]);
    }
}

void DingBNEH::build_candidate(size_t a, size_t i) {
    m_cand.assign(m_reduced.begin(), m_reduced.begin() + (long)i);
    m_cand.push_back(a);
    m_cand.insert(m_cand.end(), m_reduced.begin() + (long)i, m_reduced.end());
}

// Whole departure matrix of m_cand, from scratch.
size_t DingBNEH::full_eval() {
    for (size_t r = 0; r < m_n; r++) {
        head_row(r == 0 ? m_zero : m_d[r - 1], m_cand[r], m_d[r]);
        m_rows[r] = &m_d[r];
    }
    return m_d[m_n - 1][m_m - 1];
}

// Departure matrix of m_cand (job a at i): rows < i are the heads of the
// reduced sequence (m_e, unchanged), rows i..n-1 are recomputed.
size_t DingBNEH::heads_eval(size_t a, size_t i) {
    for (size_t r = 0; r < i; r++) {
        m_rows[r] = &m_e[r];
    }
    head_row(i == 0 ? m_zero : m_e[i - 1], a, m_d[i]);
    m_rows[i] = &m_d[i];
    for (size_t r = i + 1; r < m_n; r++) {
        head_row(m_d[r - 1], m_reduced[r - 1], m_d[r]);
        m_rows[r] = &m_d[r];
    }
    return m_d[m_n - 1][m_m - 1];
}

// Taillard: makespan of inserting a at i of the reduced sequence. Exact when
// < bound; otherwise some value >= bound (cut-off, as NEH::insert_calculation).
size_t DingBNEH::taillard_eval(size_t a, size_t i, size_t bound) {
    head_row(i == 0 ? m_zero : m_e[i - 1], a, m_row);
    const std::vector<size_t> &tail = m_q[i];
    size_t value = 0;
    for (size_t c = 0; c < m_m; c++) {
        value = std::max(value, m_row[c] + tail[c]);
        if (value >= bound) {
            break;
        }
    }
    return value;
}

// ---------------------------------------------------------------------------
// Critical path of the candidate whose departure matrix is m_rows / sequence
// m_cand. Same walk and block bookkeeping as HyprrLS::critical_path (port of
// HyPRR's Individual::caminhoCritico), reading the matrix through m_rows.
// ---------------------------------------------------------------------------
void DingBNEH::critical_path() {
    const int n = (int)m_n;
    const int m = (int)m_m;

    auto E = [&](int i, int j) -> long {
        if (i <= 0) {
            return 0;
        }
        if (j == 0) {
            return i >= 2 ? (long)(*m_rows[i - 2])[0] : 0;
        }
        return (long)(*m_rows[i - 1])[j - 1];
    };
    auto P = [&](int i, int j) -> long { return m_instance.p(m_cand[i - 1], j - 1); };

    m_blocks.clear();

    int j = m;
    int i = n;
    int cont = 0;
    int sub = 0;
    int last_machine = j;
    int last_job = i;

    Block block{};
    block.index = cont;
    block.ji = n - 1;
    block.jf = n - 1;
    block.em = m - 1;
    block.type = sub;
    block.joined = false;

    while (i != 1 || j != 1) {
        if (i != 1 && j != m && E(i, j) == E(i - 1, j + 1)) {
            i = i - 1;
            j = j + 1;

            if (sub != -1) {
                block.sm = last_machine - 1;
                block.ji = last_job - 1;
                if (sub == 1) {
                    block.joined = true;
                    m_blocks.push_back(block);
                    m_jobs[i] = {2, cont + 1, cont};
                } else {
                    block.joined = false;
                    m_blocks.push_back(block);
                    m_jobs[i] = {3, cont, cont};
                }
                ++cont;
                ++block.index;
                block.em = last_machine - 1;
                block.jf = last_job - 1;
                block.type = -1;
                sub = -1;
            } else {
                m_jobs[i] = {1, cont, cont};
            }

        } else if (i != 1 && E(i, j) == E(i - 1, j) + P(i, j)) {
            i = i - 1;

            if (sub != 1) {
                block.sm = last_machine - 1;
                block.ji = last_job - 1;
                if (sub == -1) {
                    block.joined = true;
                    m_blocks.push_back(block);
                    m_jobs[i] = {2, cont + 1, cont};
                } else {
                    block.joined = false;
                    m_blocks.push_back(block);
                    m_jobs[i] = {3, cont, cont};
                }
                ++cont;
                ++block.index;
                block.em = last_machine - 1;
                block.jf = last_job - 1;
                block.type = 1;
                sub = 1;
            } else {
                m_jobs[i] = {1, cont, cont};
            }

        } else {
            j = j - 1;

            if (sub != 0) {
                block.sm = last_machine - 1;
                block.ji = last_job - 1;
                block.joined = false;
                ++cont;
                m_blocks.push_back(block);
                ++block.index;
                block.em = last_machine - 1;
                block.jf = last_job - 1;
                block.type = 0;
                sub = 0;
            }
        }

        last_machine = j;
        last_job = i;
    }

    block.sm = last_machine - 1;
    block.ji = last_job - 1;
    if (block.type == 0) {
        m_jobs[i - 1] = {2, block.index, block.index};
    } else {
        m_jobs[i - 1] = {1, block.index, block.index};
    }
    m_blocks.push_back(block);
}

// sum_{c = lo..hi} p(job, c), 0-based machines; 0 when lo > hi.
long DingBNEH::range_sum(size_t job, int lo, int hi) const {
    if (lo > hi) {
        return 0;
    }
    return m_prefix[job][(size_t)hi + 1] - m_prefix[job][(size_t)lo];
}

// Delta of moving the job at position k of m_cand to final position i
// (Theorems 2-4), or NO_BOUND. Same case analysis as HyprrLS::insertion_lb;
// see the header for what changed.
long DingBNEH::delta(int k, int i) const {
    const int n = (int)m_n;
    const int nb = (int)m_blocks.size();
    auto p = [&](size_t job, int machine) -> long { return m_instance.p(job, (size_t)machine); };
    auto job = [&](int pos) -> size_t { return m_cand[(size_t)pos]; };

    const bool edge = (i == 0 || i == n - 1);

    int b_ins;
    if (m_jobs[i].n_blocks == 1 || edge) {
        b_ins = m_jobs[i].i1;
    } else if (m_jobs[i].n_blocks == 2) {
        b_ins = i < k ? m_jobs[i].i1 + 1 : m_jobs[i].i1;
    } else {
        b_ins = i < k ? m_jobs[i].i1 + 1 : m_jobs[i].i1 - 1;
    }
    if (b_ins < 0 || b_ins >= nb) {
        return NO_BOUND;
    }

    const int kb = m_jobs[k].b;
    if (b_ins == kb) {
        return NO_BOUND; // q == k: not covered by Theorems 2-4
    }

    const Block &ins = m_blocks[b_ins];
    const Block &own = m_blocks[kb];
    const size_t pi_zero = job(ins.jf);
    // p(pi(a), s_q) (p(pi(a), e_q) when inserting at the end)
    const long to_normal = (i != n - 1) ? p(job(k), ins.sm) : p(job(k), ins.em);
    const long to_anti = p(pi_zero, ins.em);

    // Theorem 4 (job in a T-sequence)
    if (own.type == 0) {
        long d = -range_sum(job(k), own.sm, own.em);
        if (k != 0) {
            d += range_sum(job(k - 1), own.sm + 1, own.em);
        } else {
            d += range_sum(job(k + 1), own.sm, own.em - 1);
        }
        if (ins.type == 1 || edge) {
            return d + to_normal;
        }
        if (ins.type == -1) {
            return d + to_anti;
        }
        return NO_BOUND;
    }

    // Theorem 2 (job in a normal block)
    if (own.type == 1) {
        if (ins.type == 1 || edge) {
            return to_normal - p(job(k), own.sm);
        }
        if (ins.type == -1) {
            return to_anti - p(job(k), own.sm);
        }
        return NO_BOUND;
    }

    // Theorem 3 (job in an anti-block)
    if (!own.joined && kb + 1 >= nb) {
        return NO_BOUND;
    }
    const long sub = own.joined ? p(job(own.ji), own.sm) : p(job(m_blocks[kb + 1].ji), m_blocks[kb + 1].em);
    if (ins.type == -1) {
        return to_anti - sub;
    }
    if (ins.type == 1 || edge) {
        return to_normal - sub;
    }
    return NO_BOUND;
}

void DingBNEH::audit_pruned(size_t a, size_t i) {
    if (!m_work.audit) {
        return;
    }
    build_candidate(a, i);
    m_pruned_cost.push_back(full_eval());
}

// ---------------------------------------------------------------------------
// Modes
// ---------------------------------------------------------------------------
DingBNEH::Best DingBNEH::reinsert(const std::vector<size_t> &seq, size_t r, Mode mode) {
    const size_t a = seq[r];
    m_reduced.assign(seq.begin(), seq.begin() + (long)r);
    m_reduced.insert(m_reduced.end(), seq.begin() + (long)r + 1, seq.end());
    m_pruned_cost.clear();

    Best best;
    switch (mode) {
    case Mode::Naive:
        return naive(a, r);
    case Mode::Taillard: {
        const auto [pos, cost] = m_neh.mtaillard_best_insertion(m_reduced, a, r);
        return Best{pos, cost};
    }
    case Mode::BNehNaive:
        best = bneh(a, r, false);
        break;
    case Mode::BNehHeads:
        best = bneh(a, r, true);
        break;
    case Mode::LastRef:
        best = last_ref(a, r);
        break;
    }
    for (size_t c : m_pruned_cost) {
        if (c < best.cost) {
            m_work.pruned_improving++;
        }
    }
    return best;
}

DingBNEH::Best DingBNEH::naive(size_t a, size_t r) {
    Best best{NONE, NONE};
    for (size_t i = 0; i < m_n; i++) {
        if (i == r) {
            continue;
        }
        build_candidate(a, i);
        const size_t cost = full_eval();
        if (cost < best.cost) {
            best = {i, cost};
        }
    }
    return best;
}

// Algorithm B-NEH (Sec. 3.3). Positions scanned in increasing order; Step 2 is
// the first iteration (the first allowed position is never pruned). Step 3.4
// is applied to every later position; the prune test of Step 3.1 is done when
// the position is reached, against the UB of that moment.
DingBNEH::Best DingBNEH::bneh(size_t a, size_t r, bool heads) {
    if (heads) {
        reduced_heads();
    }
    std::fill(m_lb.begin(), m_lb.end(), NO_BOUND);

    Best best{NONE, NONE};
    for (size_t i = 0; i < m_n; i++) {
        if (i == r) {
            continue;
        }
        m_work.candidates++;
        if (m_lb[i] != NO_BOUND && best.cost != NONE && m_lb[i] >= (long)best.cost) {
            m_work.pruned++;
            audit_pruned(a, i);
            continue;
        }

        build_candidate(a, i);
        const size_t cost = heads ? heads_eval(a, i) : full_eval();
        if (cost < best.cost) {
            best = {i, cost};
        }

        critical_path();
        for (size_t t = i + 1; t < m_n; t++) {
            if (t == r) {
                continue;
            }
            const long d = delta((int)i, (int)t);
            if (d != NO_BOUND) {
                m_lb[t] = std::max(m_lb[t], (long)cost + d);
            }
        }
    }
    return best;
}

DingBNEH::Best DingBNEH::last_ref(size_t a, size_t r) {
    reduced_heads();
    reduced_tails();
    std::fill(m_lb.begin(), m_lb.end(), NO_BOUND);

    // Reference: job at the end (departures = heads + one row), or one before
    // the end when the end is its original position.
    const size_t ref = r != m_n - 1 ? m_n - 1 : m_n - 2;
    build_candidate(a, ref);
    const size_t ref_cost = heads_eval(a, ref);
    critical_path();
    for (size_t t = 0; t < m_n; t++) {
        if (t == r || t == ref) {
            continue;
        }
        const long d = delta((int)ref, (int)t);
        if (d != NO_BOUND) {
            m_lb[t] = (long)ref_cost + d;
        }
    }

    Best best{ref, ref_cost};
    m_work.candidates++; // the reference itself
    for (size_t i = 0; i < m_n; i++) {
        if (i == r || i == ref) {
            continue;
        }
        m_work.candidates++;
        if (m_lb[i] != NO_BOUND && m_lb[i] >= (long)best.cost) {
            m_work.pruned++;
            audit_pruned(a, i);
            continue;
        }
        const size_t cost = taillard_eval(a, i, best.cost);
        if (cost < best.cost) {
            best = {i, cost};
        }
    }
    return best;
}
