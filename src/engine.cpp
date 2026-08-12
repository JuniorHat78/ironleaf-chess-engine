#include "engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace ironleaf {

namespace {

constexpr int MG_VALUE[PIECE_TYPE_NB] = {82, 337, 365, 477, 1025, 0};
constexpr int EG_VALUE[PIECE_TYPE_NB] = {94, 281, 297, 512, 936, 0};
constexpr int ORDER_VALUE[PIECE_TYPE_NB] = {100, 320, 330, 500, 900, 20000};
constexpr int PHASE_WEIGHT[PIECE_TYPE_NB] = {0, 1, 1, 2, 4, 0};

// PeSTO-style tapered piece-square terms, stored from a8 through h1. They are
// combined with Ironleaf's dynamic structure, mobility, and king-safety terms.
constexpr int MG_PSQT[PIECE_TYPE_NB][64] = {
    {
          0,   0,   0,   0,   0,   0,   0,   0,
         98, 134,  61,  95,  68, 126,  34, -11,
         -6,   7,  26,  31,  65,  56,  25, -20,
        -14,  13,   6,  21,  23,  12,  17, -23,
        -27,  -2,  -5,  12,  17,   6,  10, -25,
        -26,  -4,  -4, -10,   3,   3,  33, -12,
        -35,  -1, -20, -23, -15,  24,  38, -22,
          0,   0,   0,   0,   0,   0,   0,   0,
    },
    {
       -167, -89, -34, -49,  61, -97, -15,-107,
        -73, -41,  72,  36,  23,  62,   7, -17,
        -47,  60,  37,  65,  84, 129,  73,  44,
         -9,  17,  19,  53,  37,  69,  18,  22,
        -13,   4,  16,  13,  28,  19,  21,  -8,
        -23,  -9,  12,  10,  19,  17,  25, -16,
        -29, -53, -12,  -3,  -1,  18, -14, -19,
       -105, -21, -58, -33, -17, -28, -19, -23,
    },
    {
        -29,   4, -82, -37, -25, -42,   7,  -8,
        -26,  16, -18, -13,  30,  59,  18, -47,
        -16,  37,  43,  40,  35,  50,  37,  -2,
         -4,   5,  19,  50,  37,  37,   7,  -2,
         -6,  13,  13,  26,  34,  12,  10,   4,
          0,  15,  15,  15,  14,  27,  18,  10,
          4,  15,  16,   0,   7,  21,  33,   1,
        -33,  -3, -14, -21, -13, -12, -39, -21,
    },
    {
         32,  42,  32,  51,  63,   9,  31,  43,
         27,  32,  58,  62,  80,  67,  26,  44,
         -5,  19,  26,  36,  17,  45,  61,  16,
        -24, -11,   7,  26,  24,  35,  -8, -20,
        -36, -26, -12,  -1,   9,  -7,   6, -23,
        -45, -25, -16, -17,   3,   0,  -5, -33,
        -44, -16, -20,  -9,  -1,  11,  -6, -71,
        -19, -13,   1,  17,  16,   7, -37, -26,
    },
    {
        -28,   0,  29,  12,  59,  44,  43,  45,
        -24, -39,  -5,   1, -16,  57,  28,  54,
        -13, -17,   7,   8,  29,  56,  47,  57,
        -27, -27, -16, -16,  -1,  17,  -2,   1,
         -9, -26,  -9, -10,  -2,  -4,   3,  -3,
        -14,   2, -11,  -2,  -5,   2,  14,   5,
        -35,  -8,  11,   2,   8,  15,  -3,   1,
         -1, -18,  -9,  10, -15, -25, -31, -50,
    },
    {
        -65,  23,  16, -15, -56, -34,   2,  13,
         29,  -1, -20,  -7,  -8,  -4, -38, -29,
         -9,  24,   2, -16, -20,   6,  22, -22,
        -17, -20, -12, -27, -30, -25, -14, -36,
        -49,  -1, -27, -39, -46, -44, -33, -51,
        -14, -14, -22, -46, -44, -30, -15, -27,
          1,   7,  -8, -64, -43, -16,   9,   8,
        -15,  36,  12, -54,   8, -28,  24,  14,
    },
};

constexpr int EG_PSQT[PIECE_TYPE_NB][64] = {
    {
          0,   0,   0,   0,   0,   0,   0,   0,
        178, 173, 158, 134, 147, 132, 165, 187,
         94, 100,  85,  67,  56,  53,  82,  84,
         32,  24,  13,   5,  -2,   4,  17,  17,
         13,   9,  -3,  -7,  -7,  -8,   3,  -1,
          4,   7,  -6,   1,   0,  -5,  -1,  -8,
         13,   8,   8,  10,  13,   0,   2,  -7,
          0,   0,   0,   0,   0,   0,   0,   0,
    },
    {
        -58, -38, -13, -28, -31, -27, -63, -99,
        -25,  -8, -25,  -2,  -9, -25, -24, -52,
        -24, -20,  10,   9,  -1,  -9, -19, -41,
        -17,   3,  22,  22,  22,  11,   8, -18,
        -18,  -6,  16,  25,  16,  17,   4, -18,
        -23,  -3,  -1,  15,  10,  -3, -20, -22,
        -42, -20, -10,  -5,  -2, -20, -23, -44,
        -29, -51, -23, -15, -22, -18, -50, -64,
    },
    {
        -14, -21, -11,  -8,  -7,  -9, -17, -24,
         -8,  -4,   7, -12,  -3, -13,  -4, -14,
          2,  -8,   0,  -1,  -2,   6,   0,   4,
         -3,   9,  12,   9,  14,  10,   3,   2,
         -6,   3,  13,  19,   7,  10,  -3,  -9,
        -12,  -3,   8,  10,  13,   3,  -7, -15,
        -14, -18,  -7,  -1,   4,  -9, -15, -27,
        -23,  -9, -23,  -5,  -9, -16,  -5, -17,
    },
    {
         13,  10,  18,  15,  12,  12,   8,   5,
         11,  13,  13,  11,  -3,   3,   8,   3,
          7,   7,   7,   5,   4,  -3,  -5,  -3,
          4,   3,  13,   1,   2,   1,  -1,   2,
          3,   5,   8,   4,  -5,  -6,  -8, -11,
         -4,   0,  -5,  -1,  -7, -12,  -8, -16,
         -6,  -6,   0,   2,  -9,  -9, -11,  -3,
         -9,   2,   3,  -1,  -5, -13,   4, -20,
    },
    {
         -9,  22,  22,  27,  27,  19,  10,  20,
        -17,  20,  32,  41,  58,  25,  30,   0,
        -20,   6,   9,  49,  47,  35,  19,   9,
          3,  22,  24,  45,  57,  40,  57,  36,
        -18,  28,  19,  47,  31,  34,  39,  23,
        -16, -27,  15,   6,   9,  17,  10,   5,
        -22, -23, -30, -16, -16, -23, -36, -32,
        -33, -28, -22, -43,  -5, -32, -20, -41,
    },
    {
        -74, -35, -18, -18, -11,  15,   4, -17,
        -12,  17,  14,  17,  17,  38,  23,  11,
         10,  17,  23,  15,  20,  45,  44,  13,
         -8,  22,  24,  27,  26,  33,  26,   3,
        -18,  -4,  21,  24,  27,  23,   9, -11,
        -19,  -3,  11,  21,  23,  16,   7,  -9,
        -27, -11,   4,  13,  14,   4,  -5, -17,
        -53, -34, -21, -11, -28, -14, -24, -43,
    },
};

constexpr int file_of(int square) { return square & 7; }
constexpr int rank_of(int square) { return square >> 3; }
constexpr Bitboard bit(int square) { return Bitboard(1) << square; }

int relative_rank(Color color, int square) {
    return color == WHITE ? rank_of(square) : 7 - rank_of(square);
}

int psqt(PieceType pt, Color color, int square, bool endgame) {
    const int rr = relative_rank(color, square);
    const int index = (7 - rr) * 8 + file_of(square);
    return endgame ? EG_PSQT[pt][index] : MG_PSQT[pt][index];
}

int slider_mobility(const Board& board, int square, Color color, PieceType pt) {
    constexpr int bishop_dirs[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    constexpr int rook_dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int count = 0;
    const int sets = pt == QUEEN ? 2 : 1;
    for (int set = 0; set < sets; ++set) {
        const auto* dirs = (pt == BISHOP || (pt == QUEEN && set == 0)) ? bishop_dirs : rook_dirs;
        for (int d = 0; d < 4; ++d) {
            int f = file_of(square) + dirs[d][0];
            int r = rank_of(square) + dirs[d][1];
            while (unsigned(f) < 8U && unsigned(r) < 8U) {
                const Piece p = board.piece_at(r * 8 + f);
                if (p == EMPTY) ++count;
                else {
                    if (color_of(p) != color) ++count;
                    break;
                }
                f += dirs[d][0];
                r += dirs[d][1];
            }
        }
    }
    return count;
}

bool is_passed_pawn(const Board& board, Color color, int square) {
    const Color enemy = ~color;
    Bitboard pawns = board.pieces(enemy, PAWN);
    const int f = file_of(square);
    const int r = rank_of(square);
    while (pawns) {
        const int other = pop_lsb(pawns);
        if (std::abs(file_of(other) - f) <= 1
            && (color == WHITE ? rank_of(other) > r : rank_of(other) < r)) return false;
    }
    return true;
}

int evaluate_side(const Board& board, Color color, bool endgame_component) {
    int score = 0;
    const Color enemy = ~color;
    const Bitboard own_pawns = board.pieces(color, PAWN);
    const Bitboard enemy_pawns = board.pieces(enemy, PAWN);

    for (PieceType pt : {PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING}) {
        Bitboard pieces = board.pieces(color, pt);
        while (pieces) {
            const int square = pop_lsb(pieces);
            score += (endgame_component ? EG_VALUE[pt] : MG_VALUE[pt]);
            score += psqt(pt, color, square, endgame_component);

            if (pt == PAWN) {
                const int file = file_of(square);
                const int rr = relative_rank(color, square);
                const Bitboard file_mask = 0x0101010101010101ULL << file;
                if (popcount(own_pawns & file_mask) > 1) score -= endgame_component ? 10 : 14;
                const Bitboard adjacent = (file > 0 ? (0x0101010101010101ULL << (file - 1)) : 0)
                    | (file < 7 ? (0x0101010101010101ULL << (file + 1)) : 0);
                if (!(own_pawns & adjacent)) score -= endgame_component ? 8 : 12;
                if (is_passed_pawn(board, color, square)) {
                    constexpr int mg_bonus[8] = {0, 4, 10, 20, 36, 62, 105, 0};
                    constexpr int eg_bonus[8] = {0, 8, 18, 36, 68, 115, 190, 0};
                    score += endgame_component ? eg_bonus[rr] : mg_bonus[rr];
                }
                if (PAWN_ATTACKS[enemy][square] & own_pawns) score += endgame_component ? 8 : 10;
            } else if (pt == KNIGHT) {
                score += popcount(KNIGHT_ATTACKS[square] & ~board.occupied(color))
                    * (endgame_component ? 3 : 4);
            } else if (pt == BISHOP) {
                score += slider_mobility(board, square, color, BISHOP)
                    * (endgame_component ? 4 : 5);
            } else if (pt == ROOK) {
                score += slider_mobility(board, square, color, ROOK)
                    * (endgame_component ? 3 : 2);
                const Bitboard file_mask = 0x0101010101010101ULL << file_of(square);
                if (!(own_pawns & file_mask)) score += 12;
                if (!((own_pawns | enemy_pawns) & file_mask)) score += 10;
            } else if (pt == QUEEN) {
                score += slider_mobility(board, square, color, QUEEN);
            }
        }
    }

    if (popcount(board.pieces(color, BISHOP)) >= 2) score += endgame_component ? 38 : 30;

    const int king = board.king_square(color);
    if (king >= 0 && !endgame_component) {
        const int direction = color == WHITE ? 1 : -1;
        const int kr = rank_of(king), kf = file_of(king);
        int shield = 0;
        for (int df = -1; df <= 1; ++df) {
            const int f = kf + df, r = kr + direction;
            if (unsigned(f) < 8U && unsigned(r) < 8U
                && board.piece_at(r * 8 + f) == make_piece(color, PAWN)) ++shield;
        }
        score += shield * 14;

        for (int df = -1; df <= 1; ++df) {
            const int file = kf + df;
            if (unsigned(file) >= 8U) continue;
            const Bitboard file_mask = 0x0101010101010101ULL << file;
            if (!(own_pawns & file_mask)) {
                score -= 11;
                if (!(enemy_pawns & file_mask)) score -= 7;
            }
        }

        Bitboard enemy_pawn_attacks = 0;
        Bitboard pawns = enemy_pawns;
        while (pawns) {
            const int pawn = pop_lsb(pawns);
            enemy_pawn_attacks |= PAWN_ATTACKS[enemy][pawn];
            if (std::abs(file_of(pawn) - kf) <= 1) {
                const int advance = relative_rank(enemy, pawn);
                score -= std::max(0, advance - 2) * 4;
            }
        }
        const Bitboard king_ring = KING_ATTACKS[king];
        score -= 9 * popcount(enemy_pawn_attacks & king_ring);

        Bitboard enemy_knight_attacks = 0;
        Bitboard knights = board.pieces(enemy, KNIGHT);
        while (knights) enemy_knight_attacks |= KNIGHT_ATTACKS[pop_lsb(knights)];
        score -= 6 * popcount(enemy_knight_attacks & king_ring);
    }
    return score;
}

} // namespace

Searcher::Searcher() { set_hash_size(64); }

void Searcher::set_hash_size(std::size_t megabytes) {
    const std::size_t bytes = std::max<std::size_t>(1, megabytes) * 1024ULL * 1024ULL;
    const std::size_t eval_bytes = bytes / 8;
    table_.assign(std::max<std::size_t>(1, (bytes - eval_bytes) / sizeof(TTEntry)), TTEntry{});
    eval_table_.assign(std::max<std::size_t>(1, eval_bytes / sizeof(EvalEntry)), EvalEntry{});
}

void Searcher::clear() {
    std::fill(table_.begin(), table_.end(), TTEntry{});
    std::fill(eval_table_.begin(), eval_table_.end(), EvalEntry{});
    for (auto& color : history_)
        for (auto& from : color) from.fill(0);
    for (auto& pair : killers_) pair = {};
}

void Searcher::stop() { stop_requested_.store(true, std::memory_order_relaxed); }

int Searcher::evaluate(const Board& board) const {
    int phase = 0;
    for (Color c : {WHITE, BLACK})
        for (PieceType pt : {KNIGHT, BISHOP, ROOK, QUEEN})
            phase += PHASE_WEIGHT[pt] * popcount(board.pieces(c, pt));
    phase = std::min(24, phase);

    const int mg = evaluate_side(board, WHITE, false) - evaluate_side(board, BLACK, false);
    const int eg = evaluate_side(board, WHITE, true) - evaluate_side(board, BLACK, true);
    int score = (mg * phase + eg * (24 - phase)) / 24;
    score += board.side_to_move() == WHITE ? 12 : -12;
    return board.side_to_move() == WHITE ? score : -score;
}

int Searcher::cached_evaluate() {
    if (eval_table_.empty()) return evaluate(board_);
    EvalEntry& entry = eval_table_[board_.key() % eval_table_.size()];
    if (entry.key == board_.key()) return entry.score;
    const int score = evaluate(board_);
    entry.key = board_.key();
    entry.score = std::int16_t(std::clamp(score, -32767, 32767));
    return score;
}

std::int64_t Searcher::elapsed_ms() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_time_).count();
}

void Searcher::configure_time() {
    soft_time_ms_ = std::numeric_limits<std::int64_t>::max();
    hard_time_ms_ = std::numeric_limits<std::int64_t>::max();
    if (limits_.infinite || limits_.nodes || limits_.depth < 64) return;

    if (limits_.move_time_ms >= 0) {
        hard_time_ms_ = std::max(1, limits_.move_time_ms - 2);
        soft_time_ms_ = std::max<std::int64_t>(1, hard_time_ms_ * 82 / 100);
        return;
    }

    const bool white = board_.side_to_move() == WHITE;
    const int remaining = white ? limits_.white_time_ms : limits_.black_time_ms;
    const int increment = white ? limits_.white_increment_ms : limits_.black_increment_ms;
    if (remaining < 0) return;
    const int moves = limits_.moves_to_go > 0 ? limits_.moves_to_go : 28;
    const std::int64_t reserve = std::min<std::int64_t>(100, remaining / 10);
    const std::int64_t usable = std::max<std::int64_t>(1, remaining - reserve);
    const std::int64_t allocation = std::max<std::int64_t>(1, usable / moves + increment * 3 / 4);
    soft_time_ms_ = std::min<std::int64_t>(usable, allocation * 8 / 10);
    hard_time_ms_ = std::min<std::int64_t>(usable, std::max<std::int64_t>(allocation * 3, 5));
}

bool Searcher::should_stop() {
    if (stopped_) return true;
    if (stop_requested_.load(std::memory_order_relaxed)) return stopped_ = true;
    if (limits_.nodes && nodes_ >= limits_.nodes) return stopped_ = true;
    if (hard_time_ms_ != std::numeric_limits<std::int64_t>::max() && elapsed_ms() >= hard_time_ms_)
        return stopped_ = true;
    return false;
}

Searcher::TTEntry* Searcher::probe(std::uint64_t key) {
    if (table_.empty()) return nullptr;
    TTEntry& entry = table_[key % table_.size()];
    return entry.key == key ? &entry : nullptr;
}

int Searcher::score_to_tt(int score, int ply) {
    if (score > MATE_THRESHOLD) return score + ply;
    if (score < -MATE_THRESHOLD) return score - ply;
    return score;
}

int Searcher::score_from_tt(int score, int ply) {
    if (score > MATE_THRESHOLD) return score - ply;
    if (score < -MATE_THRESHOLD) return score + ply;
    return score;
}

void Searcher::store(std::uint64_t key, Move move, int depth, int score, Bound bound, int ply) {
    if (table_.empty() || stopped_) return;
    TTEntry& entry = table_[key % table_.size()];
    const int old_generation = entry.flags >> 2;
    if (entry.key != key || depth >= entry.depth || old_generation != generation_) {
        entry.key = key;
        entry.move = move.value;
        entry.score = std::int16_t(std::clamp(score_to_tt(score, ply), -32767, 32767));
        entry.depth = std::int8_t(std::clamp(depth, -1, 127));
        entry.flags = std::uint8_t((generation_ << 2) | bound);
    } else if (move && entry.key == key) {
        entry.move = move.value;
    }
}

bool Searcher::has_non_pawn_material(Color side) const {
    return board_.pieces(side, KNIGHT) || board_.pieces(side, BISHOP)
        || board_.pieces(side, ROOK) || board_.pieces(side, QUEEN);
}

int Searcher::move_order_score(Move move, Move tt_move, int ply) const {
    if (move == tt_move) return 2'000'000;
    const Piece attacker = board_.piece_at(move.from());
    if (move.is_capture()) {
        Piece victim = board_.piece_at(move.to());
        if (move.is_en_passant()) victim = make_piece(~board_.side_to_move(), PAWN);
        return 1'000'000 + 16 * ORDER_VALUE[type_of(victim)] - ORDER_VALUE[type_of(attacker)]
            + move.promotion() * 1000;
    }
    if (move.promotion()) return 900'000 + move.promotion() * 1000;
    if (ply < MAX_PLY) {
        if (move == killers_[ply][0]) return 800'000;
        if (move == killers_[ply][1]) return 790'000;
    }
    return history_[board_.side_to_move()][move.from()][move.to()];
}

void Searcher::score_moves(MoveList& moves, Move tt_move, int ply) {
    std::array<int, 256> scores{};
    for (int i = 0; i < moves.size; ++i) scores[i] = move_order_score(moves.moves[i], tt_move, ply);
    for (int i = 1; i < moves.size; ++i) {
        const Move move = moves.moves[i];
        const int score = scores[i];
        int j = i;
        while (j > 0 && scores[j - 1] < score) {
            moves.moves[j] = moves.moves[j - 1];
            scores[j] = scores[j - 1];
            --j;
        }
        moves.moves[j] = move;
        scores[j] = score;
    }
}

int Searcher::quiescence(int ply, int alpha, int beta) {
    if ((nodes_ & 1023ULL) == 0 && should_stop()) return 0;
    ++nodes_;
    if (ply >= MAX_PLY - 1) return cached_evaluate();
    if (board_.halfmove_clock() >= 100 || board_.repetition_count() >= 2
        || board_.is_insufficient_material()) return 0;

    const bool checked = board_.in_check(board_.side_to_move());
    int best = -INF;
    if (!checked) {
        best = cached_evaluate();
        if (best >= beta) return best;
        if (best > alpha) alpha = best;
    }

    MoveList moves;
    board_.generate_pseudo_legal(moves, checked ? GenMode::ALL : GenMode::TACTICAL);
    score_moves(moves, Move{}, ply);
    const Color us = board_.side_to_move();
    int legal = 0;
    for (Move move : moves) {
        if (!checked && move.is_capture() && !move.promotion()) {
            Piece victim = board_.piece_at(move.to());
            if (move.is_en_passant()) victim = make_piece(~us, PAWN);
            if (best + ORDER_VALUE[type_of(victim)] + 180 < alpha) continue;
        }
        Undo undo;
        if (!board_.make_move(move, undo)) continue;
        if (board_.in_check(us)) {
            board_.undo_move(move, undo);
            continue;
        }
        ++legal;
        const int score = -quiescence(ply + 1, -beta, -alpha);
        board_.undo_move(move, undo);
        if (stopped_) return 0;
        if (score > best) best = score;
        if (score > alpha) {
            alpha = score;
            if (alpha >= beta) return alpha;
        }
    }
    if (checked && legal == 0) return -MATE + ply;
    return best == -INF ? alpha : best;
}

int Searcher::negamax(int depth, int ply, int alpha, int beta, bool pv_node, bool allow_null) {
    if ((nodes_ & 1023ULL) == 0 && should_stop()) return 0;
    ++nodes_;
    if (ply >= MAX_PLY - 1) return cached_evaluate();
    if (ply > 0 && (board_.halfmove_clock() >= 100 || board_.repetition_count() >= 2
                    || board_.is_insufficient_material())) return 0;

    alpha = std::max(alpha, -MATE + ply);
    beta = std::min(beta, MATE - ply - 1);
    if (alpha >= beta) return alpha;

    const bool checked = board_.in_check(board_.side_to_move());
    if (checked) ++depth;
    if (depth <= 0) return quiescence(ply, alpha, beta);

    const std::uint64_t position_key = board_.key();
    Move tt_move{};
    if (TTEntry* entry = probe(position_key)) {
        tt_move = Move(entry->move);
        if (entry->depth >= depth && ply > 0) {
            const int tt_score = score_from_tt(entry->score, ply);
            const Bound bound = Bound(entry->flags & 3);
            if (bound == BOUND_EXACT || (bound == BOUND_LOWER && tt_score >= beta)
                || (bound == BOUND_UPPER && tt_score <= alpha)) return tt_score;
        }
    }

    const int original_alpha = alpha;
    const int static_eval = cached_evaluate();

    if (!pv_node && !checked) {
        if (depth <= 6 && static_eval - 85 * depth >= beta) return static_eval;
        if (depth <= 2 && static_eval + 260 * depth <= alpha) {
            const int razor = quiescence(ply, alpha, beta);
            if (razor <= alpha) return razor;
        }
        if (allow_null && depth >= 3 && static_eval >= beta
            && has_non_pawn_material(board_.side_to_move())) {
            Undo undo;
            board_.make_null_move(undo);
            const int reduction = 2 + depth / 4 + std::min(2, std::max(0, (static_eval - beta) / 180));
            const int score = -negamax(depth - 1 - reduction, ply + 1, -beta, -beta + 1, false, false);
            board_.undo_null_move(undo);
            if (stopped_) return 0;
            if (score >= beta) return score;
        }
    }

    MoveList moves;
    board_.generate_pseudo_legal(moves);
    score_moves(moves, tt_move, ply);
    const Color us = board_.side_to_move();
    Move best_move{};
    int best_score = -INF;
    int legal_moves = 0;

    for (Move move : moves) {
        Undo undo;
        if (!board_.make_move(move, undo)) continue;
        if (board_.in_check(us)) {
            board_.undo_move(move, undo);
            continue;
        }
        ++legal_moves;
        const bool gives_check = board_.in_check(board_.side_to_move());
        const bool quiet = !move.is_capture() && !move.promotion();
        // Checked nodes are extended once on entry above. Extending the checking move
        // as well would double-extend forcing sequences and can make depth grow.
        const int new_depth = depth - 1;
        int score;

        if (legal_moves == 1) {
            score = -negamax(new_depth, ply + 1, -beta, -alpha, pv_node, true);
        } else {
            int reduction = 0;
            if (depth >= 3 && legal_moves >= 3 && quiet && !gives_check) {
                reduction = 1 + (depth >= 6) + (legal_moves >= 8) + (legal_moves >= 18);
                if (pv_node) --reduction;
                const int hist = history_[us][move.from()][move.to()];
                if (hist > 4000) --reduction;
                reduction = std::clamp(reduction, 1, std::max(1, new_depth - 1));
            }
            if (reduction > 0) {
                score = -negamax(new_depth - reduction, ply + 1, -alpha - 1, -alpha, false, true);
            } else {
                score = alpha + 1;
            }
            if (score > alpha)
                score = -negamax(new_depth, ply + 1, -alpha - 1, -alpha, false, true);
            if (score > alpha && score < beta)
                score = -negamax(new_depth, ply + 1, -beta, -alpha, pv_node, true);
        }
        board_.undo_move(move, undo);
        if (stopped_) return 0;

        if (score > best_score) {
            best_score = score;
            best_move = move;
            if (ply == 0) {
                root_best_ = move;
                root_score_ = score;
            }
        }
        if (score > alpha) {
            alpha = score;
            if (alpha >= beta) {
                if (quiet && ply < MAX_PLY) {
                    if (killers_[ply][0] != move) {
                        killers_[ply][1] = killers_[ply][0];
                        killers_[ply][0] = move;
                    }
                    int& hist = history_[us][move.from()][move.to()];
                    hist += depth * depth;
                    if (hist > 16000) hist /= 2;
                }
                break;
            }
        }
    }

    if (legal_moves == 0) return checked ? -MATE + ply : 0;
    const Bound bound = best_score >= beta ? BOUND_LOWER
        : (best_score > original_alpha ? BOUND_EXACT : BOUND_UPPER);
    store(position_key, best_move, depth, best_score, bound, ply);
    return best_score;
}

std::vector<Move> Searcher::extract_pv(int max_depth) {
    std::vector<Move> pv;
    Board copy = board_;
    for (int i = 0; i < max_depth; ++i) {
        TTEntry* entry = probe(copy.key());
        if (!entry || !entry->move) break;
        const Move candidate(entry->move);
        MoveList legal;
        copy.generate_legal(legal);
        auto found = std::find(legal.begin(), legal.end(), candidate);
        if (found == legal.end()) break;
        pv.push_back(candidate);
        Undo undo;
        copy.make_move(candidate, undo);
        if (copy.repetition_count() >= 2) break;
    }
    return pv;
}

SearchResult Searcher::search(Board position, const SearchLimits& limits,
                              const InfoCallback& callback) {
    board_ = std::move(position);
    limits_ = limits;
    stop_requested_.store(false, std::memory_order_relaxed);
    stopped_ = false;
    nodes_ = 0;
    root_best_ = Move{};
    root_score_ = 0;
    start_time_ = std::chrono::steady_clock::now();
    generation_ = std::uint8_t((generation_ + 1) & 63);
    configure_time();

    SearchResult completed;
    MoveList legal;
    board_.generate_legal(legal);
    if (legal.size == 0) {
        completed.elapsed_ms = elapsed_ms();
        return completed;
    }
    completed.best_move = legal.moves[0];

    int previous_score = 0;
    const int max_depth = std::clamp(limits.depth, 1, 64);
    for (int depth = 1; depth <= max_depth; ++depth) {
        int delta = depth >= 5 ? 30 : INF;
        int alpha = depth >= 5 ? std::max(-INF, previous_score - delta) : -INF;
        int beta = depth >= 5 ? std::min(INF, previous_score + delta) : INF;
        int score = 0;
        while (true) {
            root_best_ = completed.best_move;
            score = negamax(depth, 0, alpha, beta, true, true);
            if (stopped_) break;
            if (score <= alpha) {
                alpha = std::max(-INF, alpha - delta);
                delta *= 2;
                continue;
            }
            if (score >= beta) {
                beta = std::min(INF, beta + delta);
                delta *= 2;
                continue;
            }
            break;
        }
        if (stopped_) break;

        previous_score = score;
        completed.best_move = root_best_;
        completed.score = score;
        completed.depth = depth;
        completed.nodes = nodes_;
        completed.elapsed_ms = elapsed_ms();
        completed.pv = extract_pv(depth);
        if (!completed.pv.empty()) {
            completed.best_move = completed.pv.front();
            if (completed.pv.size() > 1) completed.ponder_move = completed.pv[1];
        }
        if (callback) callback(completed);

        if (std::abs(score) > MATE_THRESHOLD) break;
        if (limits_.nodes && nodes_ >= limits_.nodes) break;
        if (soft_time_ms_ != std::numeric_limits<std::int64_t>::max()
            && elapsed_ms() >= soft_time_ms_) break;
        if (stop_requested_.load(std::memory_order_relaxed)) break;
    }

    completed.nodes = nodes_;
    completed.elapsed_ms = elapsed_ms();
    return completed;
}

} // namespace ironleaf
