#include "chess.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <sstream>

namespace ironleaf {

std::array<Bitboard, 64> KNIGHT_ATTACKS{};
std::array<Bitboard, 64> KING_ATTACKS{};
std::array<std::array<Bitboard, 64>, COLOR_NB> PAWN_ATTACKS{};

namespace {

std::array<std::array<std::uint64_t, 64>, 12> ZOBRIST_PIECE{};
std::array<std::uint64_t, 16> ZOBRIST_CASTLING{};
std::array<std::uint64_t, 8> ZOBRIST_EP{};
std::uint64_t ZOBRIST_SIDE = 0;
bool TABLES_INITIALIZED = false;

constexpr int CASTLE_WHITE_KING = 1;
constexpr int CASTLE_WHITE_QUEEN = 2;
constexpr int CASTLE_BLACK_KING = 4;
constexpr int CASTLE_BLACK_QUEEN = 8;

constexpr Bitboard bit(int square) { return Bitboard(1) << square; }
constexpr int file_of(int square) { return square & 7; }
constexpr int rank_of(int square) { return square >> 3; }
constexpr bool on_board(int file, int rank) {
    return unsigned(file) < 8U && unsigned(rank) < 8U;
}

std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

Piece piece_from_fen(char c) {
    switch (c) {
        case 'P': return W_PAWN;
        case 'N': return W_KNIGHT;
        case 'B': return W_BISHOP;
        case 'R': return W_ROOK;
        case 'Q': return W_QUEEN;
        case 'K': return W_KING;
        case 'p': return B_PAWN;
        case 'n': return B_KNIGHT;
        case 'b': return B_BISHOP;
        case 'r': return B_ROOK;
        case 'q': return B_QUEEN;
        case 'k': return B_KING;
        default: return EMPTY;
    }
}

char fen_from_piece(Piece p) {
    constexpr char chars[] = " PNBRQKpnbrqk";
    return chars[int(p)];
}

int promotion_piece_type(int code) {
    switch (code) {
        case 1: return KNIGHT;
        case 2: return BISHOP;
        case 3: return ROOK;
        case 4: return QUEEN;
        default: return NO_PIECE_TYPE;
    }
}

void add_promotions(MoveList& list, int from, int to, unsigned flags) {
    list.push(Move(from, to, 4, flags));
    list.push(Move(from, to, 3, flags));
    list.push(Move(from, to, 2, flags));
    list.push(Move(from, to, 1, flags));
}

} // namespace

int popcount(Bitboard b) { return std::popcount(b); }
int lsb(Bitboard b) { return b ? std::countr_zero(b) : -1; }
int pop_lsb(Bitboard& b) {
    const int square = lsb(b);
    b &= b - 1;
    return square;
}

void initialize_chess_tables() {
    if (TABLES_INITIALIZED) return;
    TABLES_INITIALIZED = true;

    constexpr int knight_steps[8][2] = {
        {1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
    constexpr int king_steps[8][2] = {
        {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};

    for (int square = 0; square < 64; ++square) {
        const int f = file_of(square);
        const int r = rank_of(square);
        for (const auto& step : knight_steps) {
            const int nf = f + step[0], nr = r + step[1];
            if (on_board(nf, nr)) KNIGHT_ATTACKS[square] |= bit(nr * 8 + nf);
        }
        for (const auto& step : king_steps) {
            const int nf = f + step[0], nr = r + step[1];
            if (on_board(nf, nr)) KING_ATTACKS[square] |= bit(nr * 8 + nf);
        }
        if (on_board(f - 1, r + 1)) PAWN_ATTACKS[WHITE][square] |= bit((r + 1) * 8 + f - 1);
        if (on_board(f + 1, r + 1)) PAWN_ATTACKS[WHITE][square] |= bit((r + 1) * 8 + f + 1);
        if (on_board(f - 1, r - 1)) PAWN_ATTACKS[BLACK][square] |= bit((r - 1) * 8 + f - 1);
        if (on_board(f + 1, r - 1)) PAWN_ATTACKS[BLACK][square] |= bit((r - 1) * 8 + f + 1);
    }

    std::uint64_t seed = 0x49524F4E4C454146ULL;
    for (auto& piece : ZOBRIST_PIECE)
        for (auto& square : piece) square = splitmix64(seed);
    for (auto& value : ZOBRIST_CASTLING) value = splitmix64(seed);
    for (auto& value : ZOBRIST_EP) value = splitmix64(seed);
    ZOBRIST_SIDE = splitmix64(seed);
}

Board::Board() {
    initialize_chess_tables();
    set_startpos();
}

void Board::clear() {
    squares_.fill(EMPTY);
    for (auto& color : piece_bb_) color.fill(0);
    occupied_.fill(0);
    side_ = WHITE;
    castling_ = 0;
    ep_square_ = -1;
    halfmove_clock_ = 0;
    fullmove_number_ = 1;
    key_ = 0;
    key_history_.clear();
}

void Board::add_piece(int square, Piece piece) {
    squares_[square] = piece;
    if (piece == EMPTY) return;
    const Color c = color_of(piece);
    const PieceType pt = type_of(piece);
    piece_bb_[c][pt] |= bit(square);
    occupied_[c] |= bit(square);
    key_ ^= ZOBRIST_PIECE[int(piece) - 1][square];
}

void Board::remove_piece(int square) {
    const Piece piece = squares_[square];
    if (piece == EMPTY) return;
    const Color c = color_of(piece);
    const PieceType pt = type_of(piece);
    piece_bb_[c][pt] &= ~bit(square);
    occupied_[c] &= ~bit(square);
    key_ ^= ZOBRIST_PIECE[int(piece) - 1][square];
    squares_[square] = EMPTY;
}

void Board::move_piece(int from, int to) {
    const Piece piece = squares_[from];
    remove_piece(from);
    add_piece(to, piece);
}

void Board::compute_key() {
    key_ = 0;
    for (int square = 0; square < 64; ++square) {
        const Piece p = squares_[square];
        if (p != EMPTY) key_ ^= ZOBRIST_PIECE[int(p) - 1][square];
    }
    key_ ^= ZOBRIST_CASTLING[castling_];
    if (ep_square_ >= 0) key_ ^= ZOBRIST_EP[file_of(ep_square_)];
    if (side_ == BLACK) key_ ^= ZOBRIST_SIDE;
}

bool Board::set_fen(std::string_view fen_view) {
    clear();
    std::istringstream stream{std::string(fen_view)};
    std::string placement, active, castling, ep;
    int halfmove = 0, fullmove = 1;
    if (!(stream >> placement >> active >> castling >> ep)) return false;
    stream >> halfmove >> fullmove;

    int rank = 7, file = 0;
    int white_kings = 0, black_kings = 0;
    for (char c : placement) {
        if (c == '/') {
            if (file != 8 || rank == 0) return false;
            --rank;
            file = 0;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            file += c - '0';
            if (file > 8) return false;
        } else {
            const Piece p = piece_from_fen(c);
            if (p == EMPTY || file >= 8 || rank < 0) return false;
            add_piece(rank * 8 + file, p);
            ++file;
            white_kings += p == W_KING;
            black_kings += p == B_KING;
        }
    }
    if (rank != 0 || file != 8 || white_kings != 1 || black_kings != 1) return false;

    if (active == "w") side_ = WHITE;
    else if (active == "b") side_ = BLACK;
    else return false;

    castling_ = 0;
    if (castling != "-") {
        for (char c : castling) {
            if (c == 'K') castling_ |= CASTLE_WHITE_KING;
            else if (c == 'Q') castling_ |= CASTLE_WHITE_QUEEN;
            else if (c == 'k') castling_ |= CASTLE_BLACK_KING;
            else if (c == 'q') castling_ |= CASTLE_BLACK_QUEEN;
            else return false;
        }
    }

    ep_square_ = -1;
    if (ep != "-") {
        const int square = square_from_string(ep);
        if (square < 0 || (rank_of(square) != 2 && rank_of(square) != 5)) return false;
        ep_square_ = std::int8_t(square);
    }
    halfmove_clock_ = std::max(0, halfmove);
    fullmove_number_ = std::max(1, fullmove);
    compute_key();
    key_history_.push_back(key_);
    return true;
}

void Board::set_startpos() { set_fen(START_FEN); }

std::string Board::fen() const {
    std::ostringstream out;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const Piece p = squares_[rank * 8 + file];
            if (p == EMPTY) {
                ++empty;
            } else {
                if (empty) out << empty;
                empty = 0;
                out << fen_from_piece(p);
            }
        }
        if (empty) out << empty;
        if (rank) out << '/';
    }
    out << (side_ == WHITE ? " w " : " b ");
    if (!castling_) out << '-';
    else {
        if (castling_ & CASTLE_WHITE_KING) out << 'K';
        if (castling_ & CASTLE_WHITE_QUEEN) out << 'Q';
        if (castling_ & CASTLE_BLACK_KING) out << 'k';
        if (castling_ & CASTLE_BLACK_QUEEN) out << 'q';
    }
    out << ' ' << (ep_square_ >= 0 ? square_to_string(ep_square_) : "-")
        << ' ' << halfmove_clock_ << ' ' << fullmove_number_;
    return out.str();
}

int Board::king_square(Color side) const { return lsb(piece_bb_[side][KING]); }

bool Board::is_square_attacked(int square, Color by) const {
    if (square < 0) return false;
    if (PAWN_ATTACKS[~by][square] & piece_bb_[by][PAWN]) return true;
    if (KNIGHT_ATTACKS[square] & piece_bb_[by][KNIGHT]) return true;
    if (KING_ATTACKS[square] & piece_bb_[by][KING]) return true;

    const int sf = file_of(square), sr = rank_of(square);
    constexpr int directions[8][2] = {
        {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    for (int i = 0; i < 8; ++i) {
        int f = sf + directions[i][0], r = sr + directions[i][1];
        while (on_board(f, r)) {
            const Piece p = squares_[r * 8 + f];
            if (p != EMPTY) {
                if (color_of(p) == by) {
                    const PieceType pt = type_of(p);
                    if (i < 4 ? (pt == ROOK || pt == QUEEN) : (pt == BISHOP || pt == QUEEN))
                        return true;
                }
                break;
            }
            f += directions[i][0];
            r += directions[i][1];
        }
    }
    return false;
}

bool Board::in_check(Color side) const { return is_square_attacked(king_square(side), ~side); }

void Board::generate_pseudo_legal(MoveList& list, GenMode mode) const {
    list.size = 0;
    const Color us = side_;
    const Color them = ~us;
    const bool tactical = mode == GenMode::TACTICAL;
    const Bitboard own = occupied_[us];
    const Bitboard enemy = occupied_[them];
    const Bitboard all = own | enemy;

    Bitboard pawns = piece_bb_[us][PAWN];
    while (pawns) {
        const int from = pop_lsb(pawns);
        const int f = file_of(from), r = rank_of(from);
        const int step = us == WHITE ? 8 : -8;
        const int promotion_rank = us == WHITE ? 6 : 1;
        const int start_rank = us == WHITE ? 1 : 6;
        const int to = from + step;
        if (to >= 0 && to < 64 && !(all & bit(to))) {
            if (r == promotion_rank) {
                add_promotions(list, from, to, MF_NONE);
            } else if (!tactical) {
                list.push(Move(from, to));
                const int twice = from + 2 * step;
                if (r == start_rank && !(all & bit(twice)))
                    list.push(Move(from, twice, 0, MF_DOUBLE_PUSH));
            }
        }

        const int capture_offsets[2] = {step - 1, step + 1};
        for (int offset : capture_offsets) {
            const int target = from + offset;
            if (target < 0 || target >= 64 || std::abs(file_of(target) - f) != 1) continue;
            if (enemy & bit(target)) {
                if (r == promotion_rank) add_promotions(list, from, target, MF_CAPTURE);
                else list.push(Move(from, target, 0, MF_CAPTURE));
            } else if (target == ep_square_) {
                list.push(Move(from, target, 0, MF_CAPTURE | MF_EN_PASSANT));
            }
        }
    }

    Bitboard knights = piece_bb_[us][KNIGHT];
    while (knights) {
        const int from = pop_lsb(knights);
        Bitboard targets = KNIGHT_ATTACKS[from] & ~own;
        if (tactical) targets &= enemy;
        while (targets) {
            const int to = pop_lsb(targets);
            list.push(Move(from, to, 0, (enemy & bit(to)) ? MF_CAPTURE : MF_NONE));
        }
    }

    constexpr int bishop_dirs[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    constexpr int rook_dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (PieceType pt : {BISHOP, ROOK, QUEEN}) {
        Bitboard sliders = piece_bb_[us][pt];
        while (sliders) {
            const int from = pop_lsb(sliders);
            const int sets = pt == QUEEN ? 2 : 1;
            for (int set = 0; set < sets; ++set) {
                const auto* dirs = (pt == BISHOP || (pt == QUEEN && set == 0)) ? bishop_dirs : rook_dirs;
                for (int d = 0; d < 4; ++d) {
                    int f = file_of(from) + dirs[d][0];
                    int r = rank_of(from) + dirs[d][1];
                    while (on_board(f, r)) {
                        const int to = r * 8 + f;
                        if (own & bit(to)) break;
                        if (enemy & bit(to)) {
                            list.push(Move(from, to, 0, MF_CAPTURE));
                            break;
                        }
                        if (!tactical) list.push(Move(from, to));
                        f += dirs[d][0];
                        r += dirs[d][1];
                    }
                }
            }
        }
    }

    const int king = king_square(us);
    if (king >= 0) {
        Bitboard targets = KING_ATTACKS[king] & ~own;
        if (tactical) targets &= enemy;
        while (targets) {
            const int to = pop_lsb(targets);
            list.push(Move(king, to, 0, (enemy & bit(to)) ? MF_CAPTURE : MF_NONE));
        }

        if (!tactical && !in_check(us)) {
            if (us == WHITE && king == 4) {
                if ((castling_ & CASTLE_WHITE_KING) && squares_[7] == W_ROOK
                    && squares_[5] == EMPTY && squares_[6] == EMPTY
                    && !is_square_attacked(5, BLACK) && !is_square_attacked(6, BLACK))
                    list.push(Move(4, 6, 0, MF_CASTLE));
                if ((castling_ & CASTLE_WHITE_QUEEN) && squares_[0] == W_ROOK
                    && squares_[1] == EMPTY && squares_[2] == EMPTY && squares_[3] == EMPTY
                    && !is_square_attacked(3, BLACK) && !is_square_attacked(2, BLACK))
                    list.push(Move(4, 2, 0, MF_CASTLE));
            } else if (us == BLACK && king == 60) {
                if ((castling_ & CASTLE_BLACK_KING) && squares_[63] == B_ROOK
                    && squares_[61] == EMPTY && squares_[62] == EMPTY
                    && !is_square_attacked(61, WHITE) && !is_square_attacked(62, WHITE))
                    list.push(Move(60, 62, 0, MF_CASTLE));
                if ((castling_ & CASTLE_BLACK_QUEEN) && squares_[56] == B_ROOK
                    && squares_[57] == EMPTY && squares_[58] == EMPTY && squares_[59] == EMPTY
                    && !is_square_attacked(59, WHITE) && !is_square_attacked(58, WHITE))
                    list.push(Move(60, 58, 0, MF_CASTLE));
            }
        }
    }
}

bool Board::make_move(Move move, Undo& undo) {
    const int from = move.from(), to = move.to();
    if (from < 0 || from >= 64 || to < 0 || to >= 64) return false;
    const Piece moving = squares_[from];
    if (moving == EMPTY || color_of(moving) != side_) return false;

    undo.moved = moving;
    undo.captured = EMPTY;
    undo.castling = castling_;
    undo.ep_square = ep_square_;
    undo.halfmove_clock = halfmove_clock_;
    undo.fullmove_number = fullmove_number_;
    undo.key = key_;

    key_ ^= ZOBRIST_CASTLING[castling_];
    if (ep_square_ >= 0) key_ ^= ZOBRIST_EP[file_of(ep_square_)];
    ep_square_ = -1;

    const Color us = side_;
    const PieceType moving_type = type_of(moving);
    if (move.is_en_passant()) {
        const int captured_square = to + (us == WHITE ? -8 : 8);
        undo.captured = squares_[captured_square];
        remove_piece(captured_square);
    } else if (squares_[to] != EMPTY) {
        undo.captured = squares_[to];
        remove_piece(to);
    }

    remove_piece(from);
    if (move.promotion()) {
        const int promoted = promotion_piece_type(move.promotion());
        if (moving_type != PAWN || promoted == NO_PIECE_TYPE) return false;
        add_piece(to, make_piece(us, PieceType(promoted)));
    } else {
        add_piece(to, moving);
    }

    if (move.is_castle()) {
        if (to == 6) move_piece(7, 5);
        else if (to == 2) move_piece(0, 3);
        else if (to == 62) move_piece(63, 61);
        else if (to == 58) move_piece(56, 59);
    }

    if (moving_type == KING) {
        if (us == WHITE) castling_ &= ~(CASTLE_WHITE_KING | CASTLE_WHITE_QUEEN);
        else castling_ &= ~(CASTLE_BLACK_KING | CASTLE_BLACK_QUEEN);
    }
    if (from == 0 || to == 0) castling_ &= ~CASTLE_WHITE_QUEEN;
    if (from == 7 || to == 7) castling_ &= ~CASTLE_WHITE_KING;
    if (from == 56 || to == 56) castling_ &= ~CASTLE_BLACK_QUEEN;
    if (from == 63 || to == 63) castling_ &= ~CASTLE_BLACK_KING;

    if (move.is_double_push()) ep_square_ = std::int8_t(from + (us == WHITE ? 8 : -8));
    halfmove_clock_ = (moving_type == PAWN || undo.captured != EMPTY) ? 0 : halfmove_clock_ + 1;
    if (us == BLACK) ++fullmove_number_;

    side_ = ~side_;
    key_ ^= ZOBRIST_SIDE;
    key_ ^= ZOBRIST_CASTLING[castling_];
    if (ep_square_ >= 0) key_ ^= ZOBRIST_EP[file_of(ep_square_)];
    key_history_.push_back(key_);
    return true;
}

void Board::undo_move(Move move, const Undo& undo) {
    if (!key_history_.empty()) key_history_.pop_back();
    side_ = ~side_;
    const Color us = side_;
    const int from = move.from(), to = move.to();

    if (move.is_castle()) {
        if (to == 6) move_piece(5, 7);
        else if (to == 2) move_piece(3, 0);
        else if (to == 62) move_piece(61, 63);
        else if (to == 58) move_piece(59, 56);
    }

    remove_piece(to);
    add_piece(from, undo.moved);

    if (move.is_en_passant()) {
        const int captured_square = to + (us == WHITE ? -8 : 8);
        add_piece(captured_square, undo.captured);
    } else if (undo.captured != EMPTY) {
        add_piece(to, undo.captured);
    }

    castling_ = undo.castling;
    ep_square_ = undo.ep_square;
    halfmove_clock_ = undo.halfmove_clock;
    fullmove_number_ = undo.fullmove_number;
    key_ = undo.key;
}

void Board::make_null_move(Undo& undo) {
    undo.moved = EMPTY;
    undo.captured = EMPTY;
    undo.castling = castling_;
    undo.ep_square = ep_square_;
    undo.halfmove_clock = halfmove_clock_;
    undo.fullmove_number = fullmove_number_;
    undo.key = key_;
    if (ep_square_ >= 0) key_ ^= ZOBRIST_EP[file_of(ep_square_)];
    ep_square_ = -1;
    ++halfmove_clock_;
    if (side_ == BLACK) ++fullmove_number_;
    side_ = ~side_;
    key_ ^= ZOBRIST_SIDE;
    key_history_.push_back(key_);
}

void Board::undo_null_move(const Undo& undo) {
    if (!key_history_.empty()) key_history_.pop_back();
    side_ = ~side_;
    castling_ = undo.castling;
    ep_square_ = undo.ep_square;
    halfmove_clock_ = undo.halfmove_clock;
    fullmove_number_ = undo.fullmove_number;
    key_ = undo.key;
}

void Board::generate_legal(MoveList& list, GenMode mode) {
    MoveList pseudo;
    generate_pseudo_legal(pseudo, mode);
    list.size = 0;
    const Color us = side_;
    for (Move move : pseudo) {
        Undo undo;
        if (!make_move(move, undo)) continue;
        const bool legal = !in_check(us);
        undo_move(move, undo);
        if (legal) list.push(move);
    }
}

Move Board::parse_uci_move(std::string_view text) {
    if (text.size() < 4) return Move{};
    MoveList legal;
    generate_legal(legal);
    for (Move move : legal) {
        if (move_to_uci(move) == text) return move;
    }
    return Move{};
}

std::string Board::move_to_uci(Move move) {
    if (!move) return "0000";
    std::string result = square_to_string(move.from()) + square_to_string(move.to());
    if (move.promotion()) {
        constexpr char promotion_chars[] = " nbrq";
        result.push_back(promotion_chars[move.promotion()]);
    }
    return result;
}

int Board::repetition_count() const {
    if (key_history_.empty()) return 0;
    int count = 0;
    const int last = int(key_history_.size()) - 1;
    const int limit = std::max(0, last - halfmove_clock_);
    for (int i = last; i >= limit; i -= 2)
        if (key_history_[i] == key_) ++count;
    return count;
}

bool Board::is_insufficient_material() const {
    if (piece_bb_[WHITE][PAWN] || piece_bb_[BLACK][PAWN]
        || piece_bb_[WHITE][ROOK] || piece_bb_[BLACK][ROOK]
        || piece_bb_[WHITE][QUEEN] || piece_bb_[BLACK][QUEEN]) return false;

    const int knights = popcount(piece_bb_[WHITE][KNIGHT] | piece_bb_[BLACK][KNIGHT]);
    const Bitboard bishops = piece_bb_[WHITE][BISHOP] | piece_bb_[BLACK][BISHOP];
    const int bishop_count = popcount(bishops);
    if (knights + bishop_count <= 1) return true;
    if (knights == 0) {
        bool light = false, dark = false;
        Bitboard copy = bishops;
        while (copy) {
            const int square = pop_lsb(copy);
            ((file_of(square) + rank_of(square)) & 1 ? dark : light) = true;
        }
        return !(light && dark);
    }
    return false;
}

std::uint64_t perft(Board& board, int depth) {
    if (depth <= 0) return 1;
    MoveList moves;
    board.generate_pseudo_legal(moves);
    std::uint64_t nodes = 0;
    const Color us = board.side_to_move();
    for (Move move : moves) {
        Undo undo;
        if (!board.make_move(move, undo)) continue;
        if (!board.in_check(us)) nodes += perft(board, depth - 1);
        board.undo_move(move, undo);
    }
    return nodes;
}

bool run_self_tests(std::string& report) {
    struct Test { const char* name; const char* fen; int depth; std::uint64_t expected; };
    constexpr Test tests[] = {
        {"startpos d1", Board::START_FEN.data(), 1, 20},
        {"startpos d2", Board::START_FEN.data(), 2, 400},
        {"startpos d3", Board::START_FEN.data(), 3, 8902},
        {"startpos d4", Board::START_FEN.data(), 4, 197281},
        {"castle stress d1", "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQBBPPP/R3K2R w KQkq - 0 1", 1, 45},
        {"castle stress d2", "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQBBPPP/R3K2R w KQkq - 0 1", 2, 1947},
        {"castle stress d3", "r3k2r/p1ppqpb1/bn2pnp1/2pP4/1p2P3/2N2N2/PPQBBPPP/R3K2R w KQkq - 0 1", 3, 85877},
        {"position3 d3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 3, 2812},
        {"position5 d3", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379},
        {"position4 d3", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q1P2N2/P2P2PP/R2Q1RK1 w kq - 0 1", 3, 7422},
        {"position6 d3", "r4rk1/1pp1qppp/p1np1n2/4p3/2B1P1b1/2PP1N2/PP3PPP/RNBQR1K1 w - - 0 10", 3, 51664},
    };

    std::ostringstream out;
    bool ok = true;
    for (const Test& test : tests) {
        Board board;
        if (!board.set_fen(test.fen)) {
            out << "FAIL " << test.name << ": invalid test FEN\n";
            ok = false;
            continue;
        }
        const std::uint64_t actual = perft(board, test.depth);
        if (actual == test.expected) out << "PASS ";
        else { out << "FAIL "; ok = false; }
        out << test.name << ": " << actual << " (expected " << test.expected << ")\n";
    }
    report = out.str();
    return ok;
}

int square_from_string(std::string_view text) {
    if (text.size() != 2 || text[0] < 'a' || text[0] > 'h' || text[1] < '1' || text[1] > '8')
        return -1;
    return (text[1] - '1') * 8 + (text[0] - 'a');
}

std::string square_to_string(int square) {
    if (square < 0 || square >= 64) return "--";
    std::string text = "a1";
    text[0] = char('a' + file_of(square));
    text[1] = char('1' + rank_of(square));
    return text;
}

} // namespace ironleaf
