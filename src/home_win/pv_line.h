#pragma once

#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

// One resolved move along an engine's principal variation, ready for display, hover preview,
// and insertion into the Analyze tab's move tree.
struct PvMove {
    std::string uci;
    std::string san;
    std::string fen_after;
    int move_number = 1;
    bool white = true;

    bool operator==(const PvMove& other) const {
        return uci == other.uci && san == other.san && fen_after == other.fen_after &&
               move_number == other.move_number && white == other.white;
    }
};

// One MultiPV line reported by an engine for a single board position.
struct PvLine {
    int multipv = 1;
    int depth = 0;
    int white_centipawns = 0;
    bool mate = false;
    int mate_moves = 0;
    std::string base_fen;
    int base_ply = 0;
    std::vector<PvMove> moves;
    bool truncated = false;

    bool operator==(const PvLine& other) const {
        return multipv == other.multipv && white_centipawns == other.white_centipawns &&
               mate == other.mate && mate_moves == other.mate_moves &&
               base_fen == other.base_fen && base_ply == other.base_ply &&
               moves == other.moves && truncated == other.truncated;
    }
};

// Compact score label for a PV line, from White's point of view (e.g. "+2.00", "-0.45", "+M3").
inline std::string pv_score_text(bool mate, int mate_moves, int white_centipawns) {
    if (mate) {
        if (mate_moves == 0) return "#";
        return (white_centipawns >= 0 ? "+M" : "-M") + std::to_string(mate_moves);
    }
    std::ostringstream out;
    out << std::showpos << std::fixed << std::setprecision(2) << white_centipawns / 100.0;
    return out.str();
}
