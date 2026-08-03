#ifndef CHESS_ENGINE_H
#define CHESS_ENGINE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t get_board_array(const char* fen_ptr, uint8_t* out_buffer, size_t buffer_len);

int32_t generate_valid_move(const char* fen_ptr, char* out_buffer, size_t buffer_size);
int32_t play_move_and_get_fen(
        const char* fen,
        const char* uci_move,
        char* out_buffer,
        size_t buffer_size
    );

struct ChessEngine;
struct ChessEngine* chess_engine_launch(const char* path);
int chess_engine_send(struct ChessEngine* engine, const char* content);
char* chess_engine_read_until(struct ChessEngine* engine, const char* prefix);
int chess_engine_terminate(struct ChessEngine* engine);
void chess_engine_destroy(struct ChessEngine* engine);
void chess_engine_free_string(char* s);



#ifdef __cplusplus
}
#endif

#endif