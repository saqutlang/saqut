// ---- DEFINITE ASSIGNMENT: forward dataflow over the CFG for uninit $variables.
// State: U = definitely uninitialized, I = definitely initialized, M = maybe. (0 = no path
// reaches this point yet)
#include "heavyir/VerifierFlow.h"

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>

namespace saqut::hir::verification {

namespace {

enum : uint8_t { DA_NONE = 0, DA_U = 1, DA_I = 2, DA_M = 3 };
using State = std::vector<uint8_t>; // one entry per uninit $variable

uint8_t join(uint8_t a, uint8_t b) {
    if (a == DA_NONE)
        return b;
    if (b == DA_NONE)
        return a;
    return a == b ? a : (uint8_t)DA_M;
}

// What one instruction does with the uninit $variables (indices into the list)
struct Access {
    std::vector<size_t> reads;
    int initTarget = -1;
    int assigned = -1;
};

// The uninit $variables of a function and the accesses of its instructions to them
class UninitializedVariables {
  public:
    explicit UninitializedVariables(const Function &f) {
        for (auto &v : f.vars)
            if (v->uninit) {
                indices_[v.get()] = variables_.size();
                variables_.push_back(v.get());
            }
    }
    size_t size() const { return variables_.size(); }
    const Var &operator[](size_t index) const { return *variables_[index]; }

    Access accessOf(const Instruction &I) const {
        Access access;
        size_t from = 0;
        if (I.op == Op::Init && !I.ops.empty()) {
            auto it = indices_.find(I.ops[0]);
            if (it != indices_.end())
                access.initTarget = (int)it->second;
            from = 1;
        }
        for (size_t k = from; k < I.ops.size(); ++k) {
            auto it = indices_.find(I.ops[k]);
            if (it != indices_.end())
                access.reads.push_back(it->second);
        }
        if (I.dest) {
            auto it = indices_.find(I.dest);
            if (it != indices_.end())
                access.assigned = (int)it->second;
        }
        return access;
    }

  private:
    std::vector<const Var *> variables_;
    std::unordered_map<const Value *, size_t> indices_;
};

// The solved dataflow: the state at the start and at the end of every block
class AssignmentStates {
  public:
    AssignmentStates(const Function &f, const UninitializedVariables &variables)
        : f_(f), variables_(variables), in_(f.blocks.size(), State(variables.size(), DA_NONE)),
          out_(in_), preds_(f.blocks.size()) {
        connect();
        solve();
    }
    const State &in(size_t block) const { return in_[block]; }
    bool unreachable(size_t block) const { return block != 0 && preds_[block].empty(); }
    // s = the state at this point is M; what is missing for the use: the 'uninitialized path'
    std::string why(size_t b, size_t v, uint8_t s) const {
        std::unordered_set<size_t> seen;
        std::string n = via(b, v, s, seen);
        return n.empty()
                   ? std::string()
                   : ": '" + n + "' branch is " + (s == DA_U ? "uninitialized" : "initialized");
    }

  private:
    void connect() {
        for (size_t i = 0; i < f_.blocks.size(); ++i)
            index_[f_.blocks[i].get()] = i;
        for (size_t i = 0; i < f_.blocks.size(); ++i)
            if (auto *t = f_.blocks[i]->terminator())
                for (auto *s : t->blocks)
                    if (index_.count(s))
                        preds_[index_[s]].push_back(i);
    }
    // transfer: init -> I; (other operations do not change the state)
    State transfer(size_t b, State s) const {
        for (auto &I : f_.blocks[b]->insts) {
            const Access access = variables_.accessOf(*I);
            if (access.initTarget >= 0)
                s[access.initTarget] = DA_I;
        }
        return s;
    }
    // joins the end state of a block into the start state of `target`; true if that changed
    bool joinInto(size_t target, const State &end) {
        bool changed = false;
        for (size_t v = 0; v < variables_.size(); ++v) {
            uint8_t j = join(in_[target][v], end[v]);
            if (j != in_[target][v]) {
                in_[target][v] = j;
                changed = true;
            }
        }
        return changed;
    }
    // start: begin at entry (all U) and revisit the blocks that changed
    void solve() {
        std::vector<size_t> work{0};
        in_[0].assign(variables_.size(), DA_U);
        std::vector<bool> queued(f_.blocks.size(), false);
        queued[0] = true;
        while (!work.empty()) {
            size_t b = work.back();
            work.pop_back();
            queued[b] = false;
            State o = transfer(b, in_[b]);
            out_[b] = o;
            if (auto *t = f_.blocks[b]->terminator())
                for (auto *s : t->blocks) {
                    if (!index_.count(s))
                        continue;
                    size_t sb = index_[s];
                    if (joinInto(sb, o) && !queued[sb]) {
                        queued[sb] = true;
                        work.push_back(sb);
                    }
                }
        }
    }
    // The reason for state M: via which path the value does / does not have the 'target' state
    std::string via(size_t b, size_t v, uint8_t want, std::unordered_set<size_t> &seen) const {
        if (!seen.insert(b).second)
            return "";
        for (size_t p : preds_[b])
            if (out_[p][v] == want)
                return f_.blocks[p]->name;
        for (size_t p : preds_[b])
            if (out_[p][v] == DA_M) {
                auto r = via(p, v, want, seen);
                if (!r.empty())
                    return r;
            }
        return "";
    }

    const Function &f_;
    const UninitializedVariables &variables_;
    std::vector<State> in_, out_;
    std::vector<std::vector<size_t>> preds_;
    std::unordered_map<const Block *, size_t> index_;
};

// Walks one block with its solved start state and reports the accesses that are not allowed
class BlockAssignmentCheck {
  public:
    BlockAssignmentCheck(Report &report, const UninitializedVariables &variables,
                         const AssignmentStates &states, const Block &bb, size_t b)
        : report_(report), variables_(variables), states_(states), bb_(bb), b_(b),
          state_(states.in(b)) {}

    void run() {
        for (auto &instruction : bb_.insts) {
            const Instruction &I = *instruction;
            const Access access = variables_.accessOf(I);
            for (size_t v : access.reads)
                needInit(I, v, "reading");
            if (access.assigned >= 0)
                needInit(I, (size_t)access.assigned, "assignment");
            if (access.initTarget >= 0)
                checkInit(I, (size_t)access.initTarget);
            if (I.op == Op::Ret)
                checkReturn(I);
        }
    }

  private:
    void needInit(const Instruction &I, size_t v, const char *what) {
        std::string n = "$" + variables_[v].name;
        if (state_[v] == DA_U)
            report_.at(&I, &bb_,
                       std::string(opName(I.op)) + ": " + n + " is uninitialized; 'init " +
                           variables_[v].type->str() + " " + n + ", ...' is required before " +
                           what);
        else if (state_[v] == DA_M)
            report_.at(&I, &bb_,
                       std::string(opName(I.op)) + ": " + n + " may be uninitialized (" + what +
                           " is not allowed)" + states_.why(b_, v, DA_U));
    }
    void checkInit(const Instruction &I, size_t v) {
        std::string n = "$" + variables_[v].name;
        if (state_[v] == DA_I)
            report_.at(&I, &bb_,
                       "init: " + n +
                           " is already initialized (later changes are the assignment '" + n +
                           " = ...')");
        else if (state_[v] == DA_M)
            report_.at(&I, &bb_,
                       "init: " + n + " may already be initialized" + states_.why(b_, v, DA_I));
        state_[v] = DA_I;
    }
    void checkReturn(const Instruction &I) {
        for (size_t v = 0; v < variables_.size(); ++v)
            if (state_[v] == DA_M)
                report_.at(&I, &bb_,
                           "ret: $" + variables_[v].name +
                               " may be uninitialized (it must be definite at ret)" +
                               states_.why(b_, v, DA_U));
    }

    Report &report_;
    const UninitializedVariables &variables_;
    const AssignmentStates &states_;
    const Block &bb_;
    size_t b_;
    State state_;
};

} // namespace

void verifyDefiniteAssignment(Report &report, const Function &f) {
    const UninitializedVariables variables(f);
    if (variables.size() == 0)
        return;
    const AssignmentStates states(f, variables);
    for (size_t b = 0; b < f.blocks.size(); ++b)
        if (!states.unreachable(b))
            BlockAssignmentCheck(report, variables, states, *f.blocks[b], b).run();
}

} // namespace saqut::hir::verification
