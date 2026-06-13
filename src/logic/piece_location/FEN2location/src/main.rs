use shakmaty::{CastlingMode, Chess, Position, uci};
use shakmaty::fen::Fen;
use shakmaty::uci::UciMove;

fn main() {
    let fen_str = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

    // Parse FEN
    let fen: Fen = fen_str.parse().unwrap();
    let mut pos: Chess = fen.into_position(CastlingMode::Standard).unwrap();

    // Parse move
    let uci: UciMove = "b1c3".parse().unwrap();

    // Convert UCI -> Move
    let mv1 = uci.to_move(&pos).unwrap();

    // Play move
    pos.play_unchecked(mv1);

    // Convert back to FEN
    let new_fen = Fen::from_position(&pos, shakmaty::EnPassantMode::Legal);

    let uci2: UciMove = "g1f3".parse().unwrap();
    
    let mv2 = uci2.to_move(&pos).unwrap();
    pos.play_unchecked(mv2);


    let new_new_fen = Fen::from_position(&pos, shakmaty::EnPassantMode::Legal);
    println!("{}", new_fen);

    println!("{}", new_new_fen);


}

