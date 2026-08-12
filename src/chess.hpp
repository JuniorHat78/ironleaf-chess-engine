#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ironleaf {

using Bitboard = std::uint64_t;

enum Color : int { WHITE = 0, BLACK = 1, COLOR_NB = 2 };
inline constexpr Color operator~(Color c) { return Color(c ^ 1); }

enum PieceType : int {
    PAWN = 0,
    KNIGHT = 1,
    BISHOP = 2,
    ROOK = 3,
    QUEEN = 4,
    KING = 5,
    PIECE_TYPE_NB = 6,
    NO_PIECE_TYPE = 6
};

enum Piece : int {
    EMPTY = 0,
    W_PAWN = 1,
    W_KNIGHT = 2,
    W_BISHOP = 3,
    W_ROOK = 4,
    W_QUEEN = 5,
    W_KING = 6,
    B_PAWN = 7,
    B_KNIGHT = 8,
    B_BISHOP = 9,
    B_ROOK = 10,
    B_QUEEN = 11,
    B_KING = 12
};

inline constexpr Piece make_piece(Color c, PieceType pt) {
    return Piece(1 + int(pt) + 6 * int(c));
}
inline constexpr Color color_of(Piece p) { return p >= B_PAWN ? BLACK : WHITE; }
inline constexpr PieceType type_of(Piece p) {
    return p == EMPTY ? NO_PIECE_TYPE : PieceType((int(p) - 1) % 6);
}

enum MoveFlag : unsigned {
    MF_NONE = 0,
    MF_CAPTURE = 1,
    MF_DOUBLE_PUSH = 2,
    MF_EN_PASSANT = 4,
    MF_CASTLE = 8
};

struct Move {
    std::uint32_t value = 0;

    constexpr Move() = default;
    constexpr explicit Move(std::uint32_t v) : value(v) {}
    constexpr Move(int from, int to, int promotion = 0, unsigned flags = MF_NONE)
        : value(std::uint32_t(from) | (std::uint32_t(to) << 6)
                | (std::uint32_t(promotion) << 12) | (std::uint32_t(flags) << 15)) {}

    constexpr int from() const { return int(value & 63U); }
    constexpr int to() const { return int((value >> 6) & 63U); }
    constexpr int promotion() const { return int((value >> 12) & 7U); }
    constexpr unsigned flags() const { return unsigned((value >> 15) & 15U); }
    constexpr bool is_capture() const { return (flags() & MF_CAPTURE) != 0; }
    constexpr bool is_en_passant() const { return (flags() & MF_EN_PASSANT) != 0; }
    constexpr bool is_castle() const { return (flags() & MF_CASTLE) != 0; }
    constexpr bool is_double_push() const { return (flags() & MF_DOUBLE_PUSH) != 0; }
    constexpr explicit operator bool() const { return value != 0; }
    friend constexpr bool operator==(Move a, Move b) { return a.value == b.value; }
    friend constexpr bool operator!=(Move a, Move b) { return !(a == b); }
};

struct MoveList {
    std::array<Move, 256> moves{};
    int size = 0;
    void push(Move m) {
        if (size < int(moves.size())) moves[size++] = m;
    }
    Move* begin() { return moves.data(); }
    Move* end() { return moves.data() + size; }
    const Move* begin() const { return moves.data(); }
    const Move* end() const { return moves.data() + size; }
};

enum class GenMode { ALL, TACTICAL };

struct Undo {
    Piece moved = EMPTY;
    Piece captured = EMPTY;
    std::uint8_t castling = 0;
    std::int8_t ep_square = -1;
    int halfmove_clock = 0;
    int fullmove_number = 1;
    std::uint64_t key = 0;
};

class Board {
public:
    static constexpr std::string_view START_FEN =
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

    Board();

    bool set_fen(std::string_view fen);
    void set_startpos();
    [[nodiscard]] std::string fen() const;

    [[nodiscard]] Color side_to_move() const { return side_; }
    [[nodiscard]] Piece piece_at(int square) const { return squares_[square]; }
    [[nodiscard]] Bitboard pieces(Color c, PieceType pt) const { return piece_bb_[c][pt]; }
    [[nodiscard]] Bitboard occupied(Color c) const { return occupied_[c]; }
    [[nodiscard]] Bitboard occupied() const { return occupied_[WHITE] | occupied_[BLACK]; }
    [[nodiscard]] std::uint8_t castling_rights() const { return castling_; }
    [[nodiscard]] int ep_square() const { return ep_square_; }
    [[nodiscard]] int halfmove_clock() const { return halfmove_clock_; }
    [[nodiscard]] int fullmove_number() const { return fullmove_number_; }
    [[nodiscard]] std::uint64_t key() const { return key_; }

    void generate_pseudo_legal(MoveList& list, GenMode mode = GenMode::ALL) const;
    void generate_legal(MoveList& list, GenMode mode = GenMode::ALL);
    [[nodiscard]] bool is_square_attacked(int square, Color by) const;
    [[nodiscard]] bool in_check(Color side) const;
    [[nodiscard]] int king_square(Color side) const;

    bool make_move(Move move, Undo& undo);
    void undo_move(Move move, const Undo& undo);
    void make_null_move(Undo& undo);
    void undo_null_move(const Undo& undo);

    [[nodiscard]] Move parse_uci_move(std::string_view text);
    [[nodiscard]] static std::string move_to_uci(Move move);
    [[nodiscard]] int repetition_count() const;
    [[nodiscard]] bool is_insufficient_material() const;

private:
    std::array<Piece, 64> squares_{};
    std::array<std::array<Bitboard, PIECE_TYPE_NB>, COLOR_NB> piece_bb_{};
    std::array<Bitboard, COLOR_NB> occupied_{};
    Color side_ = WHITE;
    std::uint8_t castling_ = 0;
    std::int8_t ep_square_ = -1;
    int halfmove_clock_ = 0;
    int fullmove_number_ = 1;
    std::uint64_t key_ = 0;
    std::vector<std::uint64_t> key_history_;

    void clear();
    void add_piece(int square, Piece piece);
    void remove_piece(int square);
    void move_piece(int from, int to);
    void compute_key();
};

[[nodiscard]] std::uint64_t perft(Board& board, int depth);
[[nodiscard]] bool run_self_tests(std::string& report);
[[nodiscard]] int square_from_string(std::string_view text);
[[nodiscard]] std::string square_to_string(int square);
[[nodiscard]] int popcount(Bitboard b);
[[nodiscard]] int lsb(Bitboard b);
[[nodiscard]] int pop_lsb(Bitboard& b);

extern std::array<Bitboard, 64> KNIGHT_ATTACKS;
extern std::array<Bitboard, 64> KING_ATTACKS;
extern std::array<std::array<Bitboard, 64>, COLOR_NB> PAWN_ATTACKS;

void initialize_chess_tables();

} // namespace ironleaf
