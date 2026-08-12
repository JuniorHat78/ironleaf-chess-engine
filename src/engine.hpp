#pragma once

#include "chess.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace ironleaf {

struct SearchLimits {
    int depth = 64;
    std::uint64_t nodes = 0;
    int move_time_ms = -1;
    int white_time_ms = -1;
    int black_time_ms = -1;
    int white_increment_ms = 0;
    int black_increment_ms = 0;
    int moves_to_go = 0;
    bool infinite = false;
};

struct SearchResult {
    Move best_move{};
    Move ponder_move{};
    int score = 0;
    int depth = 0;
    std::uint64_t nodes = 0;
    std::int64_t elapsed_ms = 0;
    std::vector<Move> pv;
};

using InfoCallback = std::function<void(const SearchResult&)>;

class Searcher {
public:
    Searcher();

    SearchResult search(Board position, const SearchLimits& limits,
                        const InfoCallback& callback = {});
    void stop();
    void clear();
    void set_hash_size(std::size_t megabytes);
    [[nodiscard]] int evaluate(const Board& board) const;

private:
    static constexpr int MAX_PLY = 128;
    static constexpr int INF = 32000;
    static constexpr int MATE = 31000;
    static constexpr int MATE_THRESHOLD = 30000;

    enum Bound : std::uint8_t { BOUND_NONE = 0, BOUND_UPPER = 1, BOUND_LOWER = 2, BOUND_EXACT = 3 };

    struct TTEntry {
        std::uint64_t key = 0;
        std::uint32_t move = 0;
        std::int16_t score = 0;
        std::int8_t depth = -1;
        std::uint8_t flags = 0;
    };

    struct EvalEntry {
        std::uint64_t key = 0;
        std::int16_t score = 0;
    };

    struct PawnEntry {
        std::uint64_t key = 0;
        std::int16_t mg_score = 0;
        std::int16_t eg_score = 0;
    };

    Board board_;
    SearchLimits limits_;
    std::vector<TTEntry> table_;
    std::vector<EvalEntry> eval_table_;
    mutable std::vector<PawnEntry> pawn_table_;
    std::atomic<bool> stop_requested_{false};
    bool stopped_ = false;
    std::uint64_t nodes_ = 0;
    std::uint8_t generation_ = 0;
    std::chrono::steady_clock::time_point start_time_{};
    std::int64_t soft_time_ms_ = 0;
    std::int64_t hard_time_ms_ = 0;
    Move root_best_{};
    int root_score_ = 0;

    std::array<std::array<Move, 2>, MAX_PLY> killers_{};
    std::array<std::array<std::array<int, 64>, 64>, COLOR_NB> history_{};

    int negamax(int depth, int ply, int alpha, int beta, bool pv_node, bool allow_null);
    int quiescence(int ply, int alpha, int beta);
    int cached_evaluate();
    void score_moves(MoveList& moves, Move tt_move, int ply);
    [[nodiscard]] int move_order_score(Move move, Move tt_move, int ply) const;
    [[nodiscard]] bool has_non_pawn_material(Color side) const;
    [[nodiscard]] bool should_stop();
    [[nodiscard]] std::int64_t elapsed_ms() const;
    void configure_time();
    [[nodiscard]] std::vector<Move> extract_pv(int max_depth);
    [[nodiscard]] TTEntry* probe(std::uint64_t key);
    void store(std::uint64_t key, Move move, int depth, int score, Bound bound, int ply);
    [[nodiscard]] static int score_to_tt(int score, int ply);
    [[nodiscard]] static int score_from_tt(int score, int ply);
};

} // namespace ironleaf

