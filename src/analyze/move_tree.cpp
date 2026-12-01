#include "move_tree.h"

#include <algorithm>
#include <sstream>

void MoveTree::reset(const std::string& root_fen) {
    m_root = std::make_unique<MoveNode>();
    m_root->fen = root_fen;
    m_initial_clock_ms = -1;
    m_has_clocks = false;
}

MoveNode* MoveTree::add(MoveNode* parent, const std::string& uci, const std::string& san, const std::string& fen) {
    for (auto& child : parent->children) {
        if (child->uci == uci) return child.get();
    }

    std::istringstream in(parent->fen);
    std::string board, side, castling, en_passant;
    int halfmove = 0, number = 1;
    in >> board >> side >> castling >> en_passant >> halfmove >> number;

    auto node = std::make_unique<MoveNode>();
    node->uci = uci;
    node->san = san;
    node->fen = fen;
    node->ply = parent->ply + 1;
    node->move_number = number;
    node->white = side != "b";
    node->parent = parent;
    parent->children.push_back(std::move(node));
    return parent->children.back().get();
}

std::vector<std::string> MoveTree::path_uci(const MoveNode* node) const {
    std::vector<std::string> moves;
    for (; node && node->parent; node = node->parent) moves.push_back(node->uci);
    std::reverse(moves.begin(), moves.end());
    return moves;
}

MoveNode* MoveTree::main_line_end(MoveNode* node) {
    while (!node->children.empty()) node = node->children.front().get();
    return node;
}

bool MoveTree::is_main_line(const MoveNode* node) {
    for (; node && node->parent; node = node->parent) {
        if (node->parent->children.empty() || node->parent->children.front().get() != node) return false;
    }
    return node != nullptr;
}

void MoveTree::make_main_line(MoveNode* node) {
    for (MoveNode* move = node; move && move->parent; move = move->parent) {
        auto& siblings = move->parent->children;
        auto found = std::find_if(siblings.begin(), siblings.end(),
                                  [move](const std::unique_ptr<MoveNode>& child) {
                                      return child.get() == move;
                                  });
        if (found != siblings.end() && found != siblings.begin()) {
            // Moves this sibling to the front and shifts the ones before it back by one, without
            // touching any node's address.
            std::rotate(siblings.begin(), found, found + 1);
        }
    }
}
