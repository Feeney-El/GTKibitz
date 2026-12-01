#include "pgn.h"

#include "chess_logic_rs.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <vector>

namespace {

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

// Parses "H:MM:SS(.frac)", "MM:SS(.frac)", or "SS(.frac)" into milliseconds, or -1 on failure.
int parse_hms_ms(const std::string& raw) {
    std::string s = raw;
    while (!s.empty() && std::isspace(uc(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(uc(s.back()))) s.pop_back();
    if (s.empty()) return -1;

    // Split optional fractional seconds.
    int frac_ms = 0;
    if (const size_t dot = s.find('.'); dot != std::string::npos) {
        const std::string frac = s.substr(dot + 1);
        s = s.substr(0, dot);
        if (frac.empty()) return -1;
        int scale = 100;
        for (char c : frac) {
            if (!std::isdigit(uc(c))) return -1;
            if (scale > 0) {
                frac_ms += (c - '0') * scale;
                scale /= 10;
            }
        }
    }

    std::vector<int> parts;
    std::istringstream in(s);
    std::string part;
    while (std::getline(in, part, ':')) {
        if (part.empty()) return -1;
        for (char c : part) {
            if (!std::isdigit(uc(c))) return -1;
        }
        parts.push_back(std::stoi(part));
    }
    if (parts.empty() || parts.size() > 3) return -1;

    long long total_seconds = 0;
    for (int v : parts) total_seconds = total_seconds * 60 + v;
    return static_cast<int>(total_seconds * 1000 + frac_ms);
}

// Parses a PGN [TimeControl "600"] or [TimeControl "600+5"] base time in milliseconds, or -1.
int parse_time_control_ms(const std::string& value) {
    if (value.empty() || value == "-" || value == "?") return -1;
    size_t i = 0;
    while (i < value.size() && std::isdigit(uc(value[i]))) ++i;
    if (i == 0) return -1;
    // Reject correspondence style like "1/86400".
    if (i < value.size() && value[i] != '+') return -1;
    try {
        const long long seconds = std::stoll(value.substr(0, i));
        if (seconds <= 0 || seconds > 86400) return -1;
        return static_cast<int>(seconds * 1000);
    } catch (...) {
        return -1;
    }
}

// Extracts [%clk ...], [%timestamp ...], and [%emt ...] tags from a brace comment body.
// Chess.com wraps lines inside comments (e.g. "[%clk\n0:09:57.1][%timestamp\n11]"), so any
// whitespace is allowed between the tag name and its value.
void parse_comment_clocks(const std::string& comment, MoveNode* node, MoveTree& tree) {
    if (!node) return;
    size_t pos = 0;
    while ((pos = comment.find("[%", pos)) != std::string::npos) {
        const size_t close = comment.find(']', pos + 2);
        if (close == std::string::npos) break;
        const std::string body = comment.substr(pos + 2, close - (pos + 2));
        pos = close + 1;

        size_t name_end = 0;
        while (name_end < body.size() && !std::isspace(uc(body[name_end]))) ++name_end;
        std::string tag = body.substr(0, name_end);
        for (char& ch : tag) ch = static_cast<char>(std::tolower(uc(ch)));

        size_t val_start = name_end;
        while (val_start < body.size() && std::isspace(uc(body[val_start]))) ++val_start;
        size_t val_end = body.size();
        while (val_end > val_start && std::isspace(uc(body[val_end - 1]))) --val_end;
        const std::string value = body.substr(val_start, val_end - val_start);
        if (value.empty()) continue;

        if (tag == "clk") {
            const int ms = parse_hms_ms(value);
            if (ms >= 0) {
                node->clock_ms = ms;
                tree.set_has_clocks(true);
            }
        } else if (tag == "timestamp") {
            bool all_digits = true;
            for (char c : value) {
                if (!std::isdigit(uc(c))) {
                    all_digits = false;
                    break;
                }
            }
            if (all_digits) {
                try {
                    // Chess.com [%timestamp N] is move duration in tenths of a second (deciseconds).
                    const long long ds = std::stoll(value);
                    if (ds >= 0 && ds <= 864000) {
                        node->spent_ms = static_cast<int>(ds * 100);
                        tree.set_has_clocks(true);
                    }
                } catch (...) {}
            }
        } else if (tag == "emt" && node->spent_ms < 0) {
            const int ms = parse_hms_ms(value);
            if (ms >= 0) {
                node->spent_ms = ms;
                tree.set_has_clocks(true);
            }
        }
    }
}

}

bool parse_pgn(const std::string& text, MoveTree& tree, std::string& error) {
    std::string fen = kStartFen;
    int initial_clock_ms = -1;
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
        if (open_quote != std::string::npos && close_quote > open_quote) {
            const std::string val = header.substr(open_quote + 1, close_quote - open_quote - 1);
            if (header.compare(0, 4, "FEN ") == 0) {
                fen = val;
            } else if (header.compare(0, 12, "TimeControl ") == 0) {
                initial_clock_ms = parse_time_control_ms(val);
            }
        }
        i = close + 1;
    }

    std::vector<uint8_t> probe(128);
    if (get_board_array(fen.c_str(), probe.data(), probe.size()) != 0) {
        error = "The FEN header is not a legal position.";
        return false;
    }
    tree.reset(fen);
    if (initial_clock_ms >= 0) tree.set_initial_clock_ms(initial_clock_ms);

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
            const size_t content_end = end == std::string::npos ? n : end;
            if (last) {
                parse_comment_clocks(text.substr(i + 1, content_end - (i + 1)), last, tree);
            }
            i = end == std::string::npos ? n : end + 1;
        } else if (c == ';' || (c == '%' && line_start)) {
            const size_t end = text.find('\n', i);
            i = end == std::string::npos ? n : end;
        } else if (c == '$') {
            ++i;
            const size_t nag_start = i;
            while (i < n && std::isdigit(uc(text[i]))) ++i;
            if (last && i > nag_start) {
                try {
                    const int nag = std::stoi(text.substr(nag_start, i - nag_start));
                    const MoveAnnotation ann = move_annotation_from_nag(nag);
                    if (ann != MoveAnnotation::None) last->pgn_annotation = ann;
                } catch (...) {}
            }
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
            size_t suffix_pos = word.size();
            while (suffix_pos > 0 && (word[suffix_pos - 1] == '!' || word[suffix_pos - 1] == '?')) {
                --suffix_pos;
            }
            const std::string suffix = word.substr(suffix_pos);
            word.erase(suffix_pos);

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
            if (const MoveAnnotation ann = move_annotation_from_suffix(suffix);
                ann != MoveAnnotation::None) {
                last->pgn_annotation = ann;
            }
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

namespace {

// One move, numbered when the line needs it: a White move always carries its number, and a Black
// move does unless White's move immediately precedes it on the same line.
void append_pgn_move(std::string& out, const MoveNode* move, bool follows_white) {
    if (!out.empty()) out += ' ';
    if (move->white) {
        out += std::to_string(move->move_number) + ". ";
    } else if (!follows_white) {
        out += std::to_string(move->move_number) + "... ";
    }
    out += move->san;
    if (const char* symbol = move_annotation_symbol(move->pgn_annotation);
        symbol != nullptr && symbol[0] != '\0') {
        out += symbol;
    }
}

// One line of play from `move` down its first child. After each move its alternatives are written
// as parenthesised variations — in PGN a variation follows the move it replaces. `alternatives` is
// false for the first move of a variation: the caller already wrote that position's alternatives,
// and writing them again would walk back up the tree forever.
void append_pgn_line(std::string& out, const MoveNode* move, bool follows_white, bool alternatives) {
    for (; move; move = move->children.empty() ? nullptr : move->children.front().get()) {
        append_pgn_move(out, move, follows_white);
        follows_white = move->white;
        if (alternatives && move->parent) {
            for (const auto& sibling : move->parent->children) {
                if (sibling.get() == move) continue;
                std::string variation;
                append_pgn_line(variation, sibling.get(), false, false);
                out += " (" + variation + ")";
                // The variation interrupts the line, so the next move carries its own number.
                follows_white = false;
            }
        }
        alternatives = true;
    }
}

} // namespace

std::string pgn_from_tree(const MoveTree& tree) {
    if (!tree.root() || tree.root()->children.empty()) return {};

    // The movetext is built on its own so a header prefix cannot leave a stray space before its
    // first move.
    std::string movetext;
    append_pgn_line(movetext, tree.root()->children.front().get(), false, true);
    movetext += " *";

    if (tree.root_fen() == kStartFen) return movetext;
    return "[FEN \"" + tree.root_fen() + "\"]\n\n" + movetext;
}
