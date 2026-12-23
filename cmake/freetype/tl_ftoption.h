/* FreeType's default options, minus what the launcher's fonts don't need. The fonts are
 * static TrueType files without bitmaps, colour layers or variations, and are light-hinted
 * by the auto-hinter, so the bytecode interpreter is never used. */
#ifndef TL_FTOPTION_H
#define TL_FTOPTION_H

#include <freetype/config/ftoption.h>

#undef FT_CONFIG_OPTION_USE_LZW
#undef FT_CONFIG_OPTION_POSTSCRIPT_NAMES
#undef FT_CONFIG_OPTION_ADOBE_GLYPH_LIST
#undef FT_CONFIG_OPTION_MAC_FONTS
#undef FT_CONFIG_OPTION_GUESSING_EMBEDDED_RFORK
#undef FT_CONFIG_OPTION_INCREMENTAL
#undef FT_CONFIG_OPTION_SVG
#undef TT_CONFIG_OPTION_EMBEDDED_BITMAPS
#undef TT_CONFIG_OPTION_COLOR_LAYERS
#undef TT_CONFIG_OPTION_BYTECODE_INTERPRETER
#undef TT_CONFIG_OPTION_SUBPIXEL_HINTING
#undef TT_CONFIG_OPTION_GX_VAR_SUPPORT
#undef TT_CONFIG_OPTION_BDF
#undef AF_CONFIG_OPTION_CJK
#undef AF_CONFIG_OPTION_INDIC
#undef AF_CONFIG_OPTION_TT_SIZE_METRICS

#endif
