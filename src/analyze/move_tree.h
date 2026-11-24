#pragma once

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

    // The UCI moves from the root to `node`, in order.
    std::vector<std::string> path_uci(const MoveNode* node) const;

    // The last move of the main line below `node`.
    static MoveNode* main_line_end(MoveNode* node);

private:
    std::unique_ptr<MoveNode> m_root = std::make_unique<MoveNode>();
};
