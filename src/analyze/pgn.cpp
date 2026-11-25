#include "pgn.h"

#include "chess_logic_rs.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <vector>

namespace {

constexpr const char* kStartFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

int uc(char c) { return static_cast<unsigned char>(c); }

bool is_delimiter(char c) {
    return std::isspace(uc(c)) || std::strchr("{}()[];$", c) != nullptr;
}

// "12. Nf3" for White, "12... Nf3" for Black, as the move is written in the game.
std::string numbered(const std::string& fen, const std::string& san) {
    std::istringstream in(fen);
    std::string board, side, castling, en_passant;
    int halfmove = 0, number = 1;
    in >> board >> side >> castling >> en_passant >> halfmove >> number;
    return std::to_string(number) + (side == "b" ? "... " : ". ") + san;
}

struct Level {
    MoveNode* last;
    MoveNode* cursor;
};

}

bool parse_pgn(const std::string& text, MoveTree& tree, std::string& error) {
    std::string fen = kStartFen;
    const size_t n = text.size();
    size_t i = 0;

    while (true) {
        while (i < n && std::isspace(uc(text[i]))) ++i;
        if (i >= n || text[i] != '[') break;
        const size_t close = text.find(']', i);
        if (close == std::string::npos) break;
        const std::string header = text.substr(i + 1, close - i - 1);
        const size_t open_quote = header.find('"');
        const size_t close_quote = header.rfind('"');
        if (header.compare(0, 4, "FEN ") == 0 && open_quote != std::string::npos && close_quote > open_quote) {
            fen = header.substr(open_quote + 1, close_quote - open_quote - 1);
        }
        i = close + 1;
    }

    std::vector<uint8_t> probe(128);
    if (get_board_array(fen.c_str(), probe.data(), probe.size()) != 0) {
        error = "The FEN header is not a legal position.";
        return false;
    }
    tree.reset(fen);

    std::vector<Level> open;
    MoveNode* cursor = tree.root();
    MoveNode* last = nullptr;

    while (i < n) {
        const char c = text[i];
        const bool line_start = i == 0 || text[i - 1] == '\n';

        if (std::isspace(uc(c))) {
            ++i;
        } else if (c == '{') {
            const size_t end = text.find('}', i);
            i = end == std::string::npos ? n : end + 1;
        } else if (c == ';' || (c == '%' && line_start)) {
            const size_t end = text.find('\n', i);
            i = end == std::string::npos ? n : end;
        } else if (c == '$') {
            ++i;
            while (i < n && std::isdigit(uc(text[i]))) ++i;
        } else if (c == '[') {
            break;
        } else if (c == '(') {
            open.push_back({last, cursor});
            if (last) cursor = last->parent;
            last = nullptr;
            ++i;
        } else if (c == ')') {
            if (open.empty()) {
                error = "A ')' has no matching '('.";
                return false;
            }
            last = open.back().last;
            cursor = open.back().cursor;
            open.pop_back();
            ++i;
        } else {
            const size_t start = i;
            while (i < n && !is_delimiter(text[i])) ++i;
            if (i == start) {
                ++i;
                continue;
            }

            std::string word = text.substr(start, i - start);
            size_t digits = 0;
            while (digits < word.size() && std::isdigit(uc(word[digits]))) ++digits;
            if (digits == word.size()) continue;
            if (word[digits] == '.') {
                while (digits < word.size() && word[digits] == '.') ++digits;
                word.erase(0, digits);
            }
            while (!word.empty() && (word.back() == '!' || word.back() == '?')) word.pop_back();

            if (word == "1-0" || word == "0-1" || word == "1/2-1/2" || word == "*") {
                if (open.empty()) break;
                continue;
            }
            if (word == "e.p." || word.empty()) continue;
            if (word == "0-0") word = "O-O";
            if (word == "0-0-0") word = "O-O-O";

            char uci[16] = {0};
            char next[256] = {0};
            char san[64] = {0};
            if (uci_from_fen_and_san(cursor->fen.c_str(), word.c_str(), uci, sizeof uci) != 0 ||
                play_move_and_get_fen(cursor->fen.c_str(), uci, next, sizeof next) != 0 ||
                san_from_fen_and_uci(cursor->fen.c_str(), uci, san, sizeof san) != 0) {
                error = "Illegal move " + numbered(cursor->fen, word) + " in this position.";
                return false;
            }
            last = tree.add(cursor, uci, san, next);
            cursor = last;
        }
    }

    if (!open.empty()) {
        error = "A '(' is never closed.";
        return false;
    }
    if (tree.root()->children.empty()) {
        error = "The PGN has no moves.";
        return false;
    }
    return true;
}

std::string movetext_until(const MoveNode* node) {
    std::vector<const MoveNode*> path;
    for (; node && node->parent; node = node->parent) path.push_back(node);
    std::reverse(path.begin(), path.end());

    std::string text;
    const MoveNode* previous = nullptr;
    for (const MoveNode* move : path) {
        if (!text.empty()) text += ' ';
        if (move->white) {
            text += std::to_string(move->move_number) + ". ";
        } else if (!previous || !previous->white) {
            // A Black move that opens the line carries its number, as PGN writes it after a diagram.
            text += std::to_string(move->move_number) + "... ";
        }
        text += move->san;
        previous = move;
    }
    return text;
}
