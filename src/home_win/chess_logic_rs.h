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
#ifdef __cplusplus
}
#endif

#endif