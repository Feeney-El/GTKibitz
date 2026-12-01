#pragma once

#include "move_tree.h"

#include <string>

// The standard starting position: the implicit initial position of a PGN that carries no [FEN]
// header. A reset returns the Analyze tab here too.
constexpr const char* kStartFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// Reads the first game of a PGN text into `tree`, starting from its [FEN] header or the standard
// position. On failure `error` says which move was not legal, and `tree` must not be used.
bool parse_pgn(const std::string& text, MoveTree& tree, std::string& error);

// The moves from the tree's root to `node`, inclusive, in the order they were played: "1. e4 e5
// 2. Nf3 Nc6". No headers, no result, no variations. Each move keeps its own number and side, so a
// game read from a FEN starts at its real move ("27... Rb8") instead of pretending to be the first.
std::string movetext_until(const MoveNode* node);

// The whole tree as PGN text: a [FEN] header when the game does not start at the standard position,
// then the main line with every alternative written as a parenthesised variation after the move it
// replaces, PGN annotations as move suffixes, and the result "*". Comments, clocks and the other
// headers are not written, because the tree does not keep them; the text parses back into the same
// moves and variations.
std::string pgn_from_tree(const MoveTree& tree);
