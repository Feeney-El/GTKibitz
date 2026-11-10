#pragma once

#include <optional>
#include <string>
#include <utility>

// Where the rook of a castling move starts and ends, in logical board
// coordinates (row 0 = rank 8, col 0 = file a).
struct CastlingRookSquares {
    std::pair<int, int> from;
    std::pair<int, int> to;
};

// Returns the rook's squares when a move is a castle, otherwise nullopt.
//
// The logic library plays shakmaty with CastlingMode::Standard, so castling is
// always a king travelling exactly two files (e1g1/e1c1, e8g8/e8c8) and the rook
// squares follow from that: king-side h -> f, queen-side a -> d, same rank.
// A castling UCI string never mentions the rook, which is why it has to be
// derived here.
//
// `moving_piece` is the two-character piece code ("wK", "bK", ...) of the piece
// that made the move. Callers that only have the post-move board can pass the
// piece sitting on the destination square: a completed castle leaves the king
// there, and no other move can (promotion never yields a king).
inline std::optional<CastlingRookSquares> castling_rook_squares(
        const std::string& moving_piece,
        std::pair<int, int> from,
        std::pair<int, int> to) {
    if (moving_piece.size() != 2) return std::nullopt;
    if (moving_piece[1] != 'K' && moving_piece[1] != 'k') return std::nullopt;

    const int row = from.first;
    if (row != to.first || row < 0 || row > 7) return std::nullopt;

    const int dcol = to.second - from.second;
    if (dcol == 2) {                       // king-side: rook h -> f
        return CastlingRookSquares{{row, 7}, {row, 5}};
    }
    if (dcol == -2) {                      // queen-side: rook a -> d
        return CastlingRookSquares{{row, 0}, {row, 3}};
    }
    return std::nullopt;
}
