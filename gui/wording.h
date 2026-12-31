// Engine numbers and time controls put into words. Kept free of graphics code so the unit tests can check them.
#ifndef CHESS_FROM_SCRATCH_WORDING_H
#define CHESS_FROM_SCRATCH_WORDING_H

#include <string>

// Who is better and by how much, from white's score in centipawns: "Even", "White is slightly better", "Black is
// winning", "White mates in 3".
std::string verdictText(int whiteScore);

// "5+3" for five minutes and three seconds a move, as players write it; "1:30+0" when the minutes aren't whole.
std::string clockName(int initialMs, int incrementMs);

// "5 minutes each, plus 3 seconds a move".
std::string clockDescription(int initialMs, int incrementMs);

#endif // CHESS_FROM_SCRATCH_WORDING_H
