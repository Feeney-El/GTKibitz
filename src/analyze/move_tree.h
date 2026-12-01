#pragma once

#include "move_annotation.h"

#include <memory>
#include <string>
#include <vector>

// One move of the Analyze tab's game tree. The root has no move and stands for the loaded position.
struct MoveNode {
    std::string uci;
    std::string san;
    std::string fen; // the position after this move
    int ply = 0;     // plies from the root
    int move_number = 0;
    bool white = false; // made by White
    int clock_ms = -1;  // remaining clock after this move ([%clk]), -1 when absent
    int spent_ms = -1;  // time spent on this move ([%timestamp] / [%emt]), -1 when absent
    MoveAnnotation pgn_annotation = MoveAnnotation::None;
    MoveAnnotation eval_annotation = MoveAnnotation::None;
    MoveAnnotation effective_annotation() const {
        return eval_annotation != MoveAnnotation::None ? eval_annotation : pgn_annotation;
    }
    MoveNode* parent = nullptr;
    std::vector<std::unique_ptr<MoveNode>> children; // children[0] is the main line, the rest are variations
};

// Every move played or read from a PGN, as a tree from one starting position. Nodes never move
// in memory, so a pointer to a node stays valid while the tree keeps it.
class MoveTree {
public:
    void reset(const std::string& root_fen);

    MoveNode* root() { return m_root.get(); }
    const MoveNode* root() const { return m_root.get(); }

    // Adds a move below `parent`, or returns the child that already has the same UCI move.
    MoveNode* add(MoveNode* parent, const std::string& uci, const std::string& san, const std::string& fen);

    const std::string& root_fen() const { return m_root->fen; }

    int initial_clock_ms() const { return m_initial_clock_ms; }
    void set_initial_clock_ms(int ms) { m_initial_clock_ms = ms; }
    bool has_clocks() const { return m_has_clocks; }
    void set_has_clocks(bool has) { m_has_clocks = has; }

    // The UCI moves from the root to `node`, in order.
    std::vector<std::string> path_uci(const MoveNode* node) const;

    // The last move of the main line below `node`.
    static MoveNode* main_line_end(MoveNode* node);

    // True when every move on the path from the root to `node` is its parent's first child, so
    // `node` is already on the main line (the root is trivially on it).
    static bool is_main_line(const MoveNode* node);

    // Reorders every fork on the path to `node` so the branch through it comes first: the move and
    // everything after it become the main line, and the line that was main becomes a variation.
    // Nodes themselves do not move in memory, so pointers and the open menu's move stay valid.
    static void make_main_line(MoveNode* node);

private:
    std::unique_ptr<MoveNode> m_root = std::make_unique<MoveNode>();
    int m_initial_clock_ms = -1;
    bool m_has_clocks = false;
};
