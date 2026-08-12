#include "chess.hpp"
#include "engine.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace ironleaf {

namespace {

std::mutex OUTPUT_MUTEX;

void print_line(const std::string& line) {
    std::lock_guard<std::mutex> lock(OUTPUT_MUTEX);
    std::cout << line << std::endl;
}

std::vector<std::string> split(const std::string& line) {
    std::istringstream input(line);
    std::vector<std::string> tokens;
    for (std::string token; input >> token;) tokens.push_back(token);
    return tokens;
}

void apply_position(Board& board, const std::vector<std::string>& tokens) {
    if (tokens.size() < 2) return;
    std::size_t index = 1;
    if (tokens[index] == "startpos") {
        board.set_startpos();
        ++index;
    } else if (tokens[index] == "fen") {
        ++index;
        std::string fen;
        int fields = 0;
        while (index < tokens.size() && tokens[index] != "moves" && fields < 6) {
            if (!fen.empty()) fen += ' ';
            fen += tokens[index++];
            ++fields;
        }
        if (!board.set_fen(fen)) {
            print_line("info string invalid FEN");
            return;
        }
    } else return;

    if (index < tokens.size() && tokens[index] == "moves") ++index;
    for (; index < tokens.size(); ++index) {
        const Move move = board.parse_uci_move(tokens[index]);
        if (!move) {
            print_line("info string illegal position move " + tokens[index]);
            break;
        }
        Undo undo;
        board.make_move(move, undo);
    }
}

SearchLimits parse_go(const std::vector<std::string>& tokens) {
    SearchLimits limits;
    for (std::size_t i = 1; i < tokens.size(); ++i) {
        auto integer_after = [&](int& target) {
            if (i + 1 < tokens.size()) target = std::max(0, std::atoi(tokens[++i].c_str()));
        };
        if (tokens[i] == "depth") integer_after(limits.depth);
        else if (tokens[i] == "nodes" && i + 1 < tokens.size())
            limits.nodes = std::strtoull(tokens[++i].c_str(), nullptr, 10);
        else if (tokens[i] == "movetime") integer_after(limits.move_time_ms);
        else if (tokens[i] == "wtime") integer_after(limits.white_time_ms);
        else if (tokens[i] == "btime") integer_after(limits.black_time_ms);
        else if (tokens[i] == "winc") integer_after(limits.white_increment_ms);
        else if (tokens[i] == "binc") integer_after(limits.black_increment_ms);
        else if (tokens[i] == "movestogo") integer_after(limits.moves_to_go);
        else if (tokens[i] == "infinite") limits.infinite = true;
    }
    return limits;
}

std::string score_text(int score) {
    if (std::abs(score) > 30000) {
        const int moves = score > 0 ? (31000 - score + 1) / 2 : -(31000 + score) / 2;
        return "mate " + std::to_string(moves);
    }
    return "cp " + std::to_string(score);
}

void print_info(const SearchResult& info) {
    const std::uint64_t nps = info.elapsed_ms > 0 ? info.nodes * 1000ULL / info.elapsed_ms : info.nodes * 1000ULL;
    std::ostringstream out;
    out << "info depth " << info.depth << " score " << score_text(info.score)
        << " nodes " << info.nodes << " nps " << nps << " time " << info.elapsed_ms;
    if (!info.pv.empty()) {
        out << " pv";
        for (Move move : info.pv) out << ' ' << Board::move_to_uci(move);
    }
    print_line(out.str());
}

std::string game_status(Board& board) {
    if (board.halfmove_clock() >= 100) return "draw fifty-move";
    if (board.repetition_count() >= 3) return "draw repetition";
    if (board.is_insufficient_material()) return "draw insufficient-material";
    MoveList legal;
    board.generate_legal(legal);
    if (legal.size) return "ongoing";
    if (board.in_check(board.side_to_move()))
        return board.side_to_move() == WHITE ? "checkmate black" : "checkmate white";
    return "draw stalemate";
}

std::uint64_t print_perft_divide(Board& board, int depth) {
    if (depth <= 0) {
        print_line("Nodes searched: 1");
        return 1;
    }
    MoveList moves;
    board.generate_pseudo_legal(moves);
    const Color us = board.side_to_move();
    std::uint64_t total = 0;
    for (Move move : moves) {
        Undo undo;
        if (!board.make_move(move, undo)) continue;
        if (board.in_check(us)) {
            board.undo_move(move, undo);
            continue;
        }
        const std::uint64_t count = perft(board, depth - 1);
        board.undo_move(move, undo);
        total += count;
        print_line(Board::move_to_uci(move) + ": " + std::to_string(count));
    }
    print_line("Nodes searched: " + std::to_string(total));
    return total;
}

int run_bench() {
    constexpr const char* positions[] = {
        "r1bq1rk1/pp2bppp/2n1pn2/2pp4/8/1PN1PN2/PBPP1PPP/R2QKB1R w KQ - 2 9",
        "2r2rk1/1p1bqppp/p2ppn2/8/2B1P3/P1N1Q3/1PP2PPP/2RR2K1 w - - 0 18",
        "8/5pk1/4p1p1/3pP2p/3P1P1P/6P1/5K2/8 w - - 0 38",
        "r3r1k1/ppp2ppp/2n2q2/3p4/3P1B2/2P2Q1P/PP3PP1/R3R1K1 w - - 1 20",
        "2rq1rk1/pp2bppp/3ppn2/2p5/4P3/1PN1B3/P1PQ1PPP/2RR2K1 w - - 4 16"
    };
    Searcher searcher;
    SearchLimits limits;
    limits.depth = 9;
    std::uint64_t nodes = 0;
    const auto start = std::chrono::steady_clock::now();
    for (const char* fen : positions) {
        Board board;
        board.set_fen(fen);
        const SearchResult result = searcher.search(board, limits);
        nodes += result.nodes;
        std::cout << Board::move_to_uci(result.best_move) << ' ' << result.score
                  << ' ' << result.nodes << " nodes\n";
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    std::cout << "bench " << nodes << " nodes " << ms << " ms "
              << (ms ? nodes * 1000ULL / ms : nodes * 1000ULL) << " nps\n";
    return 0;
}

} // namespace

} // namespace ironleaf

int main(int argc, char** argv) {
    using namespace ironleaf;
    initialize_chess_tables();

    if (argc >= 2 && std::string(argv[1]) == "--selftest") {
        std::string report;
        const bool ok = run_self_tests(report);
        std::cout << report;
        return ok ? 0 : 1;
    }
    if (argc >= 2 && std::string(argv[1]) == "--bench") return run_bench();
    if (argc >= 3 && std::string(argv[1]) == "--perft") {
        const int depth = std::max(0, std::atoi(argv[2]));
        Board board;
        if (argc >= 4 && !board.set_fen(argv[3])) {
            std::cerr << "Invalid FEN\n";
            return 2;
        }
        const auto start = std::chrono::steady_clock::now();
        const auto nodes = perft(board, depth);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        std::cout << nodes << " nodes in " << ms << " ms\n";
        return 0;
    }

    Board board;
    Searcher searcher;
    std::thread search_thread;

    auto stop_search = [&]() {
        if (search_thread.joinable()) {
            searcher.stop();
            search_thread.join();
        }
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        const auto tokens = split(line);
        if (tokens.empty()) continue;
        const std::string& command = tokens[0];

        if (command == "uci") {
            print_line("id name Ironleaf 0.1");
            print_line("id author OpenAI Codex and project owner");
            print_line("option name Hash type spin default 64 min 1 max 2048");
            print_line("option name Clear Hash type button");
            print_line("uciok");
        } else if (command == "isready") {
            print_line("readyok");
        } else if (command == "ucinewgame") {
            stop_search();
            searcher.clear();
            board.set_startpos();
        } else if (command == "setoption") {
            stop_search();
            const auto name_it = std::find(tokens.begin(), tokens.end(), "name");
            const auto value_it = std::find(tokens.begin(), tokens.end(), "value");
            if (name_it != tokens.end() && name_it + 1 != tokens.end()) {
                if (*(name_it + 1) == "Hash" && value_it != tokens.end() && value_it + 1 != tokens.end())
                    searcher.set_hash_size(std::clamp(std::atoi((value_it + 1)->c_str()), 1, 2048));
                else if (*(name_it + 1) == "Clear") searcher.clear();
            }
        } else if (command == "position") {
            stop_search();
            apply_position(board, tokens);
        } else if (command == "go") {
            stop_search();
            if (tokens.size() >= 3 && tokens[1] == "perft") {
                const int depth = std::atoi(tokens[2].c_str());
                Board copy = board;
                print_perft_divide(copy, depth);
                continue;
            }
            const SearchLimits limits = parse_go(tokens);
            const Board copy = board;
            search_thread = std::thread([&searcher, copy, limits]() mutable {
                const SearchResult result = searcher.search(copy, limits, print_info);
                std::string best = "bestmove " + Board::move_to_uci(result.best_move);
                if (result.ponder_move) best += " ponder " + Board::move_to_uci(result.ponder_move);
                print_line(best);
            });
        } else if (command == "stop") {
            stop_search();
        } else if (command == "quit") {
            stop_search();
            break;
        } else if (command == "d") {
            print_line("Fen: " + board.fen());
        } else if (command == "eval") {
            print_line("Final evaluation: " + std::to_string(searcher.evaluate(board)));
        } else if (command == "status") {
            stop_search();
            print_line("status " + game_status(board));
        } else if (command == "islegal" && tokens.size() >= 2) {
            stop_search();
            print_line(std::string("legal ") + (board.parse_uci_move(tokens[1]) ? "true" : "false"));
        } else if (command == "selftest") {
            stop_search();
            std::string report;
            const bool ok = run_self_tests(report);
            std::istringstream lines(report);
            for (std::string item; std::getline(lines, item);) if (!item.empty()) print_line("info string " + item);
            print_line(ok ? "selftest ok" : "selftest failed");
        }
    }
    stop_search();
    return 0;
}
