#ifndef CHESS_ENGINE_H
#define CHESS_ENGINE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t get_board_array(const char* fen_ptr, uint8_t* out_buffer, size_t buffer_len);

int32_t generate_valid_move(const char* fen_ptr, char* out_buffer, size_t buffer_size);
// SAN for one move in the position it was played in. `fen` must be the position
// *before* the move. Returns 0 and writes e.g. "Nbd2"/"O-O"/"Qg7#"; non-zero
// means the move could not be rendered, so the caller should show the UCI string.
int32_t san_from_fen_and_uci(
        const char* fen,
        const char* uci_move,
        char* out_buffer,
        size_t buffer_size
    );
// The UCI move for a SAN move played in `fen`. Non-zero means the SAN is not a legal move there.
int32_t uci_from_fen_and_san(
        const char* fen,
        const char* san,
        char* out_buffer,
        size_t buffer_size
    );
int32_t play_move_and_get_fen(
        const char* fen,
        const char* uci_move,
        char* out_buffer,
        size_t buffer_size
    );
// What the position's check state is: 0 = nothing, 1 = the side to move is in check, 2 = checkmate,
// negative on a bad FEN. Pass the position *after* a move: 1 means that move gave check, 2 that it
// mated.
int32_t check_state_from_fen(const char* fen);

// Result codes returned by game_state_from_history.
enum GameStateCode {
    GAME_STATE_ONGOING = 0,
    GAME_STATE_CHECKMATE_WHITE_WINS = 1,
    GAME_STATE_CHECKMATE_BLACK_WINS = 2,
    GAME_STATE_DRAW_STALEMATE = 3,
    GAME_STATE_DRAW_THREEFOLD = 4,
    GAME_STATE_DRAW_FIFTY_MOVE = 5,
    GAME_STATE_DRAW_INSUFFICIENT_MATERIAL = 6,
};

// Evaluates the game state after replaying space-separated `uci_moves` (may be empty or NULL)
// from `start_fen`. Checks checkmate before draw rules (stalemate, insufficient material,
// threefold repetition, fifty-move rule). Returns a GameStateCode, or negative on invalid input.
int32_t game_state_from_history(const char* start_fen, const char* uci_moves);

// Whether `side` (0 = White, 1 = Black) has insufficient material to force or help-mate in `fen`.
// Returns 1 if insufficient, 0 if sufficient, negative on invalid FEN or side.
int32_t has_insufficient_material_from_fen(const char* fen, int32_t side);

struct ChessEngine;
struct ChessEngine* chess_engine_launch(const char* path);
int chess_engine_send(struct ChessEngine* engine, const char* content);
char* chess_engine_read_until(struct ChessEngine* engine, const char* prefix);
char* chess_engine_read_all_until(struct ChessEngine* engine, const char* prefix);
char* chess_engine_read_line(struct ChessEngine* engine);
int chess_engine_terminate(struct ChessEngine* engine);
void chess_engine_destroy(struct ChessEngine* engine);
void chess_engine_kill(struct ChessEngine* engine);
void chess_engine_free_string(char* s);



#ifdef __cplusplus
}
#endif

#endif