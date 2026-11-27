use shakmaty::{Board, CastlingMode, Chess, Color, Position, Role, MoveList, EnPassantMode};
use shakmaty::san::SanPlus;
use shakmaty::fen::{Fen, LossyFenError, LossyFenErrorKinds};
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

    if cfg!(test) {
        println!("This will ONLY print when running 'cargo test'");
        println!("Legal moves: {:?}", moves);
    }
    let moves_str = moves.iter()
        .map(|m| UciMove::from_standard(m.clone()).to_string())
        .collect::<Vec<String>>()
        .join(" ");
    
    if cfg!(test) {
        println!("{}", moves_str);
    }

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





#[unsafe(no_mangle)]
pub extern "C" fn play_move_and_get_fen(
    fen_ptr: *const c_char,
    uci_move_ptr: *const c_char,
    out_buffer: *mut c_char,
    buffer_size: usize,
) -> i32 {
    if fen_ptr.is_null() || uci_move_ptr.is_null() || out_buffer.is_null() || buffer_size == 0 {
        return -1; // Null pointer or empty buffer
    }

    let fen_str = unsafe {
        match CStr::from_ptr(fen_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -2,
        }
    };

    let uci_move_str = unsafe {
        match CStr::from_ptr(uci_move_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -3,
        }
    };

    // 1. Parse the incoming FEN
    let fen_in_rust: Fen = match fen_str.parse() {
        Ok(fen) => fen,
        Err(_) => return -4,
    };

    let pos: Chess = match fen_in_rust.into_position(CastlingMode::Standard) {
        Ok(p) => p,
        Err(_) => return -5,
    };

    // 2. Parse the UCI move string
    let uci_move: UciMove = match uci_move_str.parse() {
        Ok(m) => m,
        Err(_) => return -6,
    };

    // 3. Resolve it to a standard move matching this position
    let m = match uci_move.to_move(&pos) {
        Ok(resolved_move) => resolved_move,
        Err(err) => {
            // Print the exact error, the FEN, and the attempted move to the console
            println!("--- RUST FFI ERROR (-7) ---");
            println!("Attempted Move: '{}'", uci_move_str);
            println!("Current FEN: '{}'", fen_str);
            println!("Shakmaty Error: {:?}", err);
            println!("---------------------------");
            return -7;
        }    
    };

    // 4. Play the move on the board
    let next_pos = match pos.play(m) {
        Ok(new_pos) => new_pos,
        Err(_) => return -8, // Illegal move for this position
    };

    // 5. Convert the new position back to a FEN string
    let next_setup = next_pos.to_setup(EnPassantMode::Legal);
    let next_fen_str = Fen::try_from_setup(next_setup).unwrap_or_else(LossyFenError::ignore).to_string();
    println!("{}", next_fen_str);
    // 6. Write the resulting FEN to the output buffer
    let c_str = match CString::new(next_fen_str) {
        Ok(s) => s,
        Err(_) => return -9,
    };

    let bytes = c_str.as_bytes_with_nul();
    if bytes.len() > buffer_size {
        return -10; // Buffer is too small to hold the FEN string
    }

    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out_buffer as *mut u8, bytes.len());
    }

    0 // Success
}



/// What the position's check state is, as the board's cues need it: 0 = nothing,
/// 1 = the side to move is in check, 2 = checkmate. Negative when the FEN cannot
/// be read. Callers pass the position *after* a move, so 1 means that move gave
/// check and 2 that it mated.
#[unsafe(no_mangle)]
pub extern "C" fn check_state_from_fen(fen_ptr: *const c_char) -> i32 {
    if fen_ptr.is_null() {
        return -1;
    }

    let fen_str = unsafe {
        match CStr::from_ptr(fen_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -2,
        }
    };

    let fen_in_rust: Fen = match fen_str.parse() {
        Ok(fen) => fen,
        Err(_) => return -3,
    };

    let pos: Chess = match fen_in_rust.into_position(CastlingMode::Standard) {
        Ok(p) => p,
        Err(_) => return -4,
    };

    // Mate is check plus no legal answer; a stalemate is neither, and is not a cue.
    if !pos.is_check() {
        0
    } else if pos.legal_moves().is_empty() {
        2
    } else {
        1
    }
}

/// Render one move in Standard Algebraic Notation for the position it was played in.
///
/// The caller supplies the FEN *before* the move: SAN depends on the position
/// (disambiguation, castling, en passant), and shakmaty has no takeback, so the
/// pre-move position cannot be recovered afterwards.
///
/// Returns 0 on success and writes a NUL-terminated SAN string (e.g. "Nbd2",
/// "O-O", "exd5", "e8=Q", "Qg7#") into `out_buffer`. Non-zero means the FEN or
/// the move could not be read, or the move is illegal in that position — the
/// caller should then fall back to the UCI string rather than drop the move.
#[unsafe(no_mangle)]
pub extern "C" fn san_from_fen_and_uci(
    fen_ptr: *const c_char,
    uci_move_ptr: *const c_char,
    out_buffer: *mut c_char,
    buffer_size: usize,
) -> i32 {
    if fen_ptr.is_null() || uci_move_ptr.is_null() || out_buffer.is_null() || buffer_size == 0 {
        return -1;
    }

    let fen_str = unsafe {
        match CStr::from_ptr(fen_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -2,
        }
    };

    let uci_move_str = unsafe {
        match CStr::from_ptr(uci_move_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -3,
        }
    };

    let fen_in_rust: Fen = match fen_str.parse() {
        Ok(fen) => fen,
        Err(_) => return -4,
    };

    let pos: Chess = match fen_in_rust.into_position(CastlingMode::Standard) {
        Ok(p) => p,
        Err(_) => return -5,
    };

    let uci_move: UciMove = match uci_move_str.parse() {
        Ok(m) => m,
        Err(_) => return -6,
    };

    // Resolving against the position rejects illegal moves, so SanPlus is only
    // ever asked about a legal move (it documents corruption on illegal input).
    let m = match uci_move.to_move(&pos) {
        Ok(resolved) => resolved,
        Err(_) => return -7,
    };

    // SanPlus::from_move takes the position by value and plays on its own copy,
    // so the caller's position is untouched, and it adds the check/mate suffix.
    let san_str = SanPlus::from_move(pos, m).to_string();

    let c_str = match CString::new(san_str) {
        Ok(s) => s,
        Err(_) => return -8,
    };

    let bytes = c_str.as_bytes_with_nul();
    if bytes.len() > buffer_size {
        return -9;
    }

    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), out_buffer as *mut u8, bytes.len());
    }

    0 // Success
}



#[unsafe(no_mangle)]
pub extern "C" fn uci_from_fen_and_san(
    fen_ptr: *const c_char,
    san_ptr: *const c_char,
    out_buffer: *mut c_char,
    buffer_size: usize,
) -> i32 {
    if fen_ptr.is_null() || san_ptr.is_null() || out_buffer.is_null() || buffer_size == 0 {
        return -1;
    }

    let fen_str = unsafe {
        match CStr::from_ptr(fen_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -2,
        }
    };

    let san_str = unsafe {
        match CStr::from_ptr(san_ptr).to_str() {
            Ok(s) => s,
            Err(_) => return -3,
        }
    };

    let fen_in_rust: Fen = match fen_str.parse() {
        Ok(fen) => fen,
        Err(_) => return -4,
    };

    let pos: Chess = match fen_in_rust.into_position(CastlingMode::Standard) {
        Ok(p) => p,
        Err(_) => return -5,
    };

    let san: SanPlus = match san_str.parse() {
        Ok(san) => san,
        Err(_) => return -6,
    };

    let m = match san.san.to_move(&pos) {
        Ok(m) => m,
        Err(_) => return -7,
    };

    let c_str = match CString::new(UciMove::from_standard(m).to_string()) {
        Ok(s) => s,
        Err(_) => return -8,
    };

    let bytes = c_str.as_bytes_with_nul();
    if bytes.len() > buffer_size {
        return -9;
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
    fn test_fen_generate() {
        let fen = CString::new("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1").unwrap();
        let uci_move = CString::new("e2e4").unwrap();
        let mut out_buffer = vec![0u8; 128];

        let result = play_move_and_get_fen(
            fen.as_ptr(),
            uci_move.as_ptr(),
            out_buffer.as_mut_ptr() as *mut c_char,
            out_buffer.len(),
        );
        
        assert_eq!(result, 0);
        let next_fen_cstr = unsafe { CStr::from_ptr(out_buffer.as_ptr() as *const c_char) };
        let next_fen_str = next_fen_cstr.to_str().unwrap();
        println!("New FEN: {}", next_fen_str);
        
        // Assert that the turn switched to black ('b') and the pawn moved to e4
        assert!(next_fen_str.contains("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));
    }



    #[test]
    fn test_generate_valid_move() {
        let fen = CString::new("rnbq1bnr/pppkP1pp/8/3p1p2/5p2/8/PPPP2PP/RNBQKBNR w KQ - 1 8").unwrap();
        let mut out_buffer: Vec<i8> = vec![0i8; 256 * 3];
        let buffer_size = out_buffer.len();

        let result_2 = generate_valid_move(fen.as_ptr(), out_buffer.as_mut_ptr(), buffer_size);

        println!("result_2 = {}", result_2);
}
}






