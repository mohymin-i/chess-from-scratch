// Lets the app use chess fonts from before Unicode, of which there are many.
#ifndef CHESS_FROM_SCRATCH_FONT_ENCODING_H
#define CHESS_FROM_SCRATCH_FONT_ENCODING_H

#include <string>

// Older chess fonts are often "symbol" fonts, or label their characters for old Macs only, which the font library
// passes over. This relabels the character table in `data` as Unicode if it's the only kind there is, so the font can
// be used. Changes nothing in other fonts, or in data that isn't a font.
void acceptOldEncodings(std::string& data);

#endif // CHESS_FROM_SCRATCH_FONT_ENCODING_H
