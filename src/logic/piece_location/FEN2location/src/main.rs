use shakmaty::{Chess, CastlingMode, Position};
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
    let mv = uci.to_move(&pos).unwrap();

    // Play move
    pos.play_unchecked(&mv);

    // Convert back to FEN
    let new_fen = Fen::from_position(&pos, shakmaty::EnPassantMode::Legal);

    println!("{}", new_fen);
}
