#ifndef CHESS_ENGINE_H
#define CHESS_ENGINE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t get_board_array(const char* fen_ptr, uint8_t* out_buffer, size_t buffer_len);

#ifdef __cplusplus
}
#endif

#endif