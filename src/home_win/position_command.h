#pragma once

#include <string>
#include <vector>

// Builds the UCI `position` command that replays a game from the FEN it started at.
// Sending only the current FEN throws away the move history, so an engine cannot
// tell how often a position occurred or how many quiet moves were made — it cannot
// detect threefold repetition or the fifty-move rule. With the full move list the
// engine reconstructs both from the standard UCI position semantics.
//
// Works for a standard game (start FEN is the initial position) and for an analysis
// started from a pasted FEN (start FEN is that loaded position).
inline std::string build_position_command(const std::string& start_fen,
                                          const std::vector<std::string>& moves) {
    std::string cmd = "position fen " + start_fen;
    if (!moves.empty()) {
        cmd += " moves";
        for (const auto& move : moves) {
            cmd += ' ';
            cmd += move;
        }
    }
    return cmd;
}
