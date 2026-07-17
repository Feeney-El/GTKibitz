use shakmaty::{Board, CastlingMode, Chess, Color, Position, Role, MoveList};
use shakmaty::fen::Fen;
use std::os::raw::c_char;
use std::ffi::{CStr, CString};
use shakmaty::uci::{UciMove};


pub fn add(left: u64, right: u64) -> u64 {
    left + right
}


fn piece_code(color: Color, role: Role) -> [u8; 2] {
    let color_char = if color == Color::White { b'w' } else { b'b' };
    let role_char = match role {
        Role::Pawn   => b'P',
        Role::Knight => b'N',
        Role::Bishop => b'B',
        Role::Rook   => b'R',
        Role::Queen  => b'Q',
        Role::King   => b'K',
    };
    [color_char, role_char]
}





#[unsafe(no_mangle)]
pub extern "C" fn get_board_array(fen_ptr: *const c_char, out_buffer: *mut u8, buffer_len: usize) -> i32 {

    if fen_ptr.is_null() || out_buffer.is_null() || buffer_len < 128 {
        return -1;
    }


    let fen_str = unsafe {
    match std::ffi::CStr::from_ptr(fen_ptr).to_str() {
        Ok(s) => s,
        Err(_) => return -1,
        }
    };


    let fen_in_rust: Fen = match fen_str.parse() {
        Ok(fen) => fen,
        Err(_) => return -1,
    };

    let pos:Chess = match fen_in_rust.into_position(CastlingMode::Standard) {
        Ok(p) => p,
        Err(_) => return -1,
    };  

    let board: &Board = pos.board();
    let out_slice = unsafe {
        std::slice::from_raw_parts_mut(out_buffer, buffer_len)
    };

    for row_index in 0..8 {
        let rank_of_gui = 7 - row_index; // which is a design mistake , the GUI use top left as 0,0. it should be 0,7
    
        for col_index in 0 ..8 {
            let square = shakmaty::Square::from_coords(
                shakmaty::File::new(col_index as u32),
                shakmaty::Rank::new(rank_of_gui as u32)
            );

            let idx = (row_index * 8 + col_index) *2;   // square need 2 byte
            match board.piece_at(square) {
                Some(piece) => {
                    let code = piece_code(piece.color, piece.role);
                    out_slice[idx] = code[0];
                    out_slice[idx+1]  = code[1];

                }
                None => {
                    out_slice[idx] = b' ';
                    out_slice[idx+1] = b' ';

                }


            }

        }
    
    }


    
    0


}




fn valid_movement_list(fen_str: &str) -> MoveList {
    let fen: Fen = fen_str.parse().expect("Failed to parse FEN");
    let pos: Chess = fen.into_position( CastlingMode::Standard).expect("Failed to generate position new!");

    pos.legal_moves()
}

#[unsafe(no_mangle)]
pub extern "C" fn generate_valid_move(
    fen_ptr: *const c_char,
    out_buffer: *mut c_char,
    buffer_size: usize,
) -> i32 {


    if fen_ptr.is_null() || out_buffer.is_null() || buffer_size == 0 {
        return -1; // Error: Null pointer or empty buffer
    }

    let fen_str = unsafe {
        match CStr::from_ptr(fen_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -1,
        }
    };

    // 1. Get the list of legal moves
    let moves = valid_movement_list(fen_str);
    // println!("Legal moves: {:?}", moves);

    let moves_str = moves.iter()
    .map(|m| UciMove::from_standard(m.clone()).to_string())
    .collect::<Vec<String>>()
    .join(" ");

    // println!("Serialized moves: {:?}", moves_list);
    // 3. Prepare the C-compatible string representation
    // let c_str = match CString::new(moves_str) {
    //     Ok(s) => s,
    //     Err(_) => return -2, // Null byte found in the middle of the string
    // };

    // let bytes = c_str.as_bytes_with_nul();
    // if bytes.len() > buffer_size {
    //     return -3; // Output buffer is too small to fit the serialized list
    // }

    // // 4. Copy the serialized moves into the C++ buffer
    // unsafe {
    //     std::ptr::copy_nonoverlapping(bytes.as_ptr(), out_buffer as *mut u8, bytes.len());
    // }
    let c_str = match CString::new(moves_str) {
        Ok(s) => s,
        Err(_) => return -2,
    };

    let bytes = c_str.as_bytes_with_nul();
    if bytes.len() > buffer_size {
        return -3; // Buffer too small
    }
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out_buffer as *mut u8, bytes.len());
    }
    0
}



#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;

    #[test]
    fn test_get_board_array_starting_position() {
        let fen = CString::new("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1").expect("CString::new failed");
        let mut buffer = [0u8; 128];

        let result = get_board_array(fen.as_ptr(), buffer.as_mut_ptr(), buffer.len());

        assert_eq!(result, 0, "Function should succeed");

        // Print the board for visual inspection
        for row in 0..8 {
            let mut line = String::new();
            for col in 0..8 {
                let idx = (row * 8 + col) * 2;
                let c1 = buffer[idx] as char;
                let c2 = buffer[idx + 1] as char;
                line.push(c1);
                line.push(c2);
                line.push(' ');
            }
            println!("{}", line);
        }

        // Check a specific square: row 0, col 0 should be "bR" (black rook)
        assert_eq!(buffer[0], b'b');
        assert_eq!(buffer[1], b'R');

        // Check row 7, col 4 should be "wK" (white king)
        let idx = (7 * 8 + 4) * 2;
        assert_eq!(buffer[idx], b'w');
        assert_eq!(buffer[idx + 1], b'K');


    }



    #[test]
    fn test_generate_valid_move() {
        let fen = CString::new("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2").unwrap();
        let mut out_buffer: Vec<i8> = vec![0i8; 256 * 3];
        let buffer_size = out_buffer.len();

        let result_2 = generate_valid_move(fen.as_ptr(), out_buffer.as_mut_ptr(), buffer_size);

        println!("result_2 = {}", result_2);
}
}






