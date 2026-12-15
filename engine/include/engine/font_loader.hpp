/**
 * @file font_loader.hpp
 * @brief Custom font loading system with fallback to built-in font atlas
 * @author Wexyron Engine
 * @date 2026
 */

#ifndef FONT_LOADER_HPP
#define FONT_LOADER_HPP

#include <string>
#include <vector>
#include <cstdint>
#include <memory>

namespace font_loader {

/// Glyph metrics for a single character in the font atlas
struct GlyphMetrics {
    float x0, y0, x1, y1;    // Atlas UV coordinates (0..1)
    float xoff, yoff;        // Pixel offset from cursor position
    float xadvance;          // Cursor advance after this glyph
};

/// Font atlas data containing the texture and glyph metrics
struct FontAtlas {
    int width = 0;                           // Atlas texture width
    int height = 0;                          // Atlas texture height
    std::vector<unsigned char> pixels;       // RGBA pixel data (width * height * 4)
    GlyphMetrics metrics[96];                // Metrics for ASCII 32..127 (96 chars)
    float lineHeight = 0.0f;                 // Line height in pixels
    float ascent = 0.0f;                     // Ascent in pixels
    float descent = 0.0f;                    // Descent in pixels (negative)
    float metricsScale = 1.0f;               // Scale factor to normalize to old font system (48px advance at scale=1)
    bool valid = false;                      // True if atlas was successfully created
};

/// Font loading configuration
struct FontConfig {
    std::string fontPath = "assets/fonts/basis33.ttf";  // Path to TTF/OTF font file
    int fontSize = 40;                                  // Font size in pixels (baked, then scaled to the built-in line height)
    int atlasWidth = 1024;                              // Atlas texture width
    int atlasHeight = 1024;                             // Atlas texture height
    int firstChar = 32;                                 // First character to bake (ASCII 32 = space)
    int numChars = 96;                                  // Number of characters to bake (32..127)
    int oversampleX = 2;                                // Horizontal oversampling for quality
    int oversampleY = 2;                                // Vertical oversampling for quality
    int padding = 2;                                    // Padding between glyphs
};

/// Load a custom font from file and generate a font atlas
/// @param config Font loading configuration
/// @return FontAtlas with texture data and glyph metrics, or invalid atlas on failure
FontAtlas loadFont(const FontConfig& config = {});

/// Create a fallback font atlas using the built-in 3x5 bitmap font
/// This matches the original font_atlas.hpp exactly for pixel-perfect fallback
FontAtlas createFallbackFontAtlas();

/// Check if a custom font file exists at the given path
bool hasCustomFont(const std::string& path = "assets/fonts/basis33.ttf");

/// Get the default font configuration
FontConfig getDefaultConfig();

/// Font atlas texture format (matches font_atlas.hpp conventions)
namespace fallback {
    inline constexpr int kCellW = 3;
    inline constexpr int kCellH = 5;
    inline constexpr int kCols = 16;
    inline constexpr int kRows = 7;
    inline constexpr int kAtlasW = kCols * (kCellW + 1);
    inline constexpr int kAtlasH = kRows * (kCellH + 1);
    inline constexpr int kGlyphCount = 98; // ASCII 32..127
}

} // namespace font_loader

#endif // FONT_LOADER_HPP