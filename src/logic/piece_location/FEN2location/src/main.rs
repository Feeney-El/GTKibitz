use shakmaty::{CastlingMode, Chess, EnPassantMode, MoveList, Position};
use shakmaty::fen::Fen;
use shakmaty::uci::UciMove;


fn fen_upgrade(fen_str: &str, movement_str: &str) -> String {

    let fen: Fen = fen_str.parse().expect("Failed to parse FEN");
    let pos: Chess = fen.into_position(CastlingMode::Standard).expect("Failed to generate position new!");

    let uci_move: UciMove = movement_str.parse().expect("Invalid UCI syntax");
    let movement = uci_move.to_move(&pos).expect("Illegal move for this position");

    let new_pos = pos.play(movement).expect("Failed to play move");
    let new_fen: String = Fen::from_position(&new_pos, EnPassantMode::Legal).to_string();

    new_fen
}

// get the list of valid moves of all pieces for a given FEN position
fn valid_movement_list(fen_str: &str) -> MoveList {
    let fen: Fen = fen_str.parse().expect("Failed to parse FEN");
    let pos: Chess = fen.into_position(CastlingMode::Standard).expect("Failed to generate position new!");

    pos.legal_moves()
}

fn test() -> Result<(), Box<dyn std::error::Error>> {
    let fen: Fen = "r1bqkbnr/ppp2Qpp/2np4/4p3/2B1P3/8/PPPP1PPP/RNB1K1NR b KQkq - 0 4".parse()?;
    let pos: Chess = fen.into_position(CastlingMode::Standard)?;
    println!("Position: {:?}", pos.board());
    
    
    
    Ok(())
}


fn main() {
    test().expect("Test failed");
    let test = fen_upgrade("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
                                    "e2e4");
    
    println!("{}", "-------------");
    println!("{}", test);
    println!("{}", "-------------");

    let valid_moves = valid_movement_list("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 1 1");
    println!("{:?}", valid_moves);

}



