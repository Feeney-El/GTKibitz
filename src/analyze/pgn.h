#pragma once

#include "move_tree.h"

#include <string>

// Reads the first game of a PGN text into `tree`, starting from its [FEN] header or the standard
// position. On failure `error` says which move was not legal, and `tree` must not be used.
bool parse_pgn(const std::string& text, MoveTree& tree, std::string& error);
