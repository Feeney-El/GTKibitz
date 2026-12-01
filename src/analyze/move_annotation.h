#pragma once

#include <string>

// Move quality annotations shown both inline in the move list and on the destination square.
enum class MoveAnnotation {
    None = 0,
    Brilliant,   // !! ($3)
    Great,       // !  ($1)
    Interesting, // !? ($5)
    Inaccuracy,  // ?! ($6)
    Mistake,     // ?  ($2)
    Blunder,     // ?? ($4)
};

inline const char* move_annotation_icon_path(MoveAnnotation ann) {
    switch (ann) {
    case MoveAnnotation::Brilliant:
        return "static/annotations/lichess/brilliant.svg";
    case MoveAnnotation::Great:
        return "static/annotations/lichess/good.svg";
    case MoveAnnotation::Interesting:
        return "static/annotations/lichess/interesting.svg";
    case MoveAnnotation::Inaccuracy:
        return "static/annotations/lichess/inaccuracy.svg";
    case MoveAnnotation::Mistake:
        return "static/annotations/lichess/mistake.svg";
    case MoveAnnotation::Blunder:
        return "static/annotations/lichess/blunder.svg";
    case MoveAnnotation::None:
        break;
    }
    return nullptr;
}

inline const char* move_annotation_symbol(MoveAnnotation ann) {
    switch (ann) {
    case MoveAnnotation::Brilliant: return "!!";
    case MoveAnnotation::Great: return "!";
    case MoveAnnotation::Interesting: return "!?";
    case MoveAnnotation::Inaccuracy: return "?!";
    case MoveAnnotation::Mistake: return "?";
    case MoveAnnotation::Blunder: return "??";
    case MoveAnnotation::None: break;
    }
    return "";
}

inline MoveAnnotation move_annotation_from_nag(int nag) {
    switch (nag) {
    case 3: return MoveAnnotation::Brilliant;
    case 1: return MoveAnnotation::Great;
    case 5: return MoveAnnotation::Interesting;
    case 6: return MoveAnnotation::Inaccuracy;
    case 2: return MoveAnnotation::Mistake;
    case 4: return MoveAnnotation::Blunder;
    default: return MoveAnnotation::None;
    }
}

inline MoveAnnotation move_annotation_from_suffix(const std::string& suffix) {
    if (suffix == "!!") return MoveAnnotation::Brilliant;
    if (suffix == "!") return MoveAnnotation::Great;
    if (suffix == "!?") return MoveAnnotation::Interesting;
    if (suffix == "?!") return MoveAnnotation::Inaccuracy;
    if (suffix == "?") return MoveAnnotation::Mistake;
    if (suffix == "??") return MoveAnnotation::Blunder;
    return MoveAnnotation::None;
}
