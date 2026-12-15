/**
 * @file font_loader.cpp
 * @brief Custom font loading implementation with stb_truetype
 * @author Wexyron Engine
 * @date 2026
 */

// Include cmath first for math functions used by stb_truetype macros
#include <cmath>

// Include stb_truetype implementation
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#define STBTT_ifloor(x)   ((int)std::floor(x))
#define STBTT_iceil(x)    ((int)std::ceil(x))
#define STBTT_sqrt(x)     std::sqrt(x)
#define STBTT_pow(x,y)    std::pow(x,y)
#define STBTT_fmod(x,y)   std::fmod(x,y)
#define STBTT_cos(x)      std::cos(x)
#define STBTT_acos(x)     std::acos(x)
#define STBTT_fabs(x)     std::fabs(x)
#include "stb/stb_truetype.h"

#include "engine/font_loader.hpp"
#include "engine/font_atlas.hpp"
#include <fstream>
#include <vector>
#include <algorithm>
#include <iostream>
#include <filesystem>

namespace font_loader {

FontAtlas loadFont(const FontConfig& config) {
    FontAtlas atlas;
    
    // Read font file
    std::vector<unsigned char> fontData;
    {
        std::ifstream file(config.fontPath, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            std::cerr << "FontLoader: Could not open font file: " << config.fontPath << std::endl;
            return atlas; // Return invalid atlas
        }
        
        std::streamsize size = file.tellg();
        file.seekg(0, std::ios::beg);
        
        fontData.resize(static_cast<size_t>(size));
        if (!file.read(reinterpret_cast<char*>(fontData.data()), size)) {
            std::cerr << "FontLoader: Failed to read font file: " << config.fontPath << std::endl;
            return atlas;
        }
    }
    
    // Initialize font
    stbtt_fontinfo fontInfo;
    int fontOffset = stbtt_GetFontOffsetForIndex(fontData.data(), 0);
    if (fontOffset < 0 || !stbtt_InitFont(&fontInfo, fontData.data(), fontOffset)) {
        std::cerr << "FontLoader: Failed to initialize font from: " << config.fontPath << std::endl;
        return atlas;
    }
    
    // Calculate scale for desired pixel height
    float scale = stbtt_ScaleForPixelHeight(&fontInfo, static_cast<float>(config.fontSize));
    
    // Get font vertical metrics
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&fontInfo, &ascent, &descent, &lineGap);
    atlas.ascent = ascent * scale;
    atlas.descent = descent * scale;
    atlas.lineHeight = (ascent - descent + lineGap) * scale;
    
    // Prepare atlas bitmap
    atlas.width = config.atlasWidth;
    atlas.height = config.atlasHeight;
    atlas.pixels.assign(static_cast<size_t>(atlas.width) * atlas.height, 0);
    
    // Use the simpler BakeFontBitmap API
    std::vector<stbtt_bakedchar> bakedChars(config.numChars);
    int result = stbtt_BakeFontBitmap(fontData.data(), 0, static_cast<float>(config.fontSize),
                                      atlas.pixels.data(), atlas.width, atlas.height,
                                      config.firstChar, config.numChars, bakedChars.data());
    
    if (result <= 0) {
        std::cerr << "FontLoader: Failed to bake font bitmap (result: " << result << ")" << std::endl;
        return atlas;
    }
    
    // Convert baked chars to our GlyphMetrics format
    for (int i = 0; i < config.numChars; ++i) {
        const stbtt_bakedchar& bc = bakedChars[i];
        GlyphMetrics& gm = atlas.metrics[i];
        
        // UV coordinates (0..1)
        gm.x0 = static_cast<float>(bc.x0) / atlas.width;
        gm.y0 = static_cast<float>(bc.y0) / atlas.height;
        gm.x1 = static_cast<float>(bc.x1) / atlas.width;
        gm.y1 = static_cast<float>(bc.y1) / atlas.height;
        
        // Pixel offsets
        gm.xoff = bc.xoff;
        gm.yoff = bc.yoff;
        gm.xadvance = bc.xadvance;
    }
    
    // Normalize the whole font to the built-in font's line height (the 3x5
    // bitmap font drew 5 cells of 8px = 40px per line). Scaling by the line
    // height - not the advance - keeps a tall pixel font like basis33 inside
    // the rows the UI reserves for text; scaling by advance made its glyphs
    // taller than the rows and every line clipped the one above it. The scale
    // is kept on the atlas and applied at draw time, so glyph size, offsets,
    // advance, ascent and line height all scale by the same amount.
    const float kTargetLineHeight = 40.0f;
    atlas.metricsScale = (atlas.lineHeight > 0.0f)
                             ? kTargetLineHeight / atlas.lineHeight
                             : 1.0f;
    
    // Convert single-channel to RGBA (white glyphs with alpha)
    std::vector<unsigned char> rgba(atlas.width * atlas.height * 4);
    for (int y = 0; y < atlas.height; ++y) {
        for (int x = 0; x < atlas.width; ++x) {
            unsigned char alpha = atlas.pixels[y * atlas.width + x];
            size_t idx = static_cast<size_t>(y) * atlas.width * 4 + x * 4;
            rgba[idx + 0] = 255; // R
            rgba[idx + 1] = 255; // G
            rgba[idx + 2] = 255; // B
            rgba[idx + 3] = alpha; // A
        }
    }
    atlas.pixels = std::move(rgba);
    
    atlas.valid = true;
    std::cout << "FontLoader: Successfully loaded font from " << config.fontPath 
              << " (" << atlas.width << "x" << atlas.height << ")" << std::endl;
    
    return atlas;
}

FontAtlas createFallbackFontAtlas() {
    FontAtlas atlas;
    
    // Use the same dimensions as the built-in font_atlas
    atlas.width = fallback::kAtlasW;
    atlas.height = fallback::kAtlasH;
    atlas.pixels.resize(static_cast<size_t>(atlas.width) * atlas.height * 4);
    
    // Build the built-in font atlas (same as font_atlas::buildAtlas)
    std::memset(atlas.pixels.data(), 0, atlas.pixels.size());
    
    for (int g = 0; g < fallback::kGlyphCount; ++g) {
        int px = 0, py = 0;
        // Calculate cell position (same as font_atlas::glyphCell)
        px = (g % fallback::kCols) * (fallback::kCellW + 1);
        py = (g / fallback::kCols) * (fallback::kCellH + 1);
        
        char c = static_cast<char>(32 + g);
        uint16_t pattern = font_atlas::glyphPattern(c);
        
        for (int row = 0; row < fallback::kCellH; ++row) {
            for (int col = 0; col < fallback::kCellW; ++col) {
                int bit = row * fallback::kCellW + col;
                if (!(pattern & (1 << (14 - bit)))) continue;
                
                int x = px + col;
                int y = py + row;
                unsigned char* p = atlas.pixels.data() + (y * atlas.width + x) * 4;
                p[0] = p[1] = p[2] = p[3] = 255;
            }
        }
    }
    
    // Metrics are expressed in atlas texels; the renderer scales them onto the
    // screen by metricsScale. The built-in font drew each 3x5 cell as an 8px
    // pixel, i.e. a 24x40 canvas glyph with a 48px advance (32px cell + 16px
    // spacing), so scale = 8 and the advance is 6 texels (6 * 8 = 48px).
    const float pixelSize = 8.0f;
    atlas.metricsScale = pixelSize;
    atlas.lineHeight = static_cast<float>(fallback::kCellH);  // 5 * 8 = 40px
    atlas.ascent = 0.0f;    // glyph top lands on `y`, like the custom font path
    atlas.descent = 0.0f;
    
    for (int i = 0; i < 96; ++i) { // ASCII 32..127
        GlyphMetrics& gm = atlas.metrics[i];
        
        // Calculate position in atlas (same as font_atlas::glyphCell)
        int px = (i % fallback::kCols) * (fallback::kCellW + 1);
        int py = (i / fallback::kCols) * (fallback::kCellH + 1);
        
        // UV coordinates
        gm.x0 = static_cast<float>(px) / atlas.width;
        gm.y0 = static_cast<float>(py) / atlas.height;
        gm.x1 = static_cast<float>(px + fallback::kCellW) / atlas.width;
        gm.y1 = static_cast<float>(py + fallback::kCellH) / atlas.height;
        
        // Pixel offsets (origin at top-left of glyph cell)
        gm.xoff = 0.0f;
        gm.yoff = 0.0f;
        gm.xadvance = 6.0f;   // 6 * 8 = 48px advance
    }
    
    atlas.valid = true;
    return atlas;
}

bool hasCustomFont(const std::string& path) {
    return std::filesystem::exists(path);
}

FontConfig getDefaultConfig() {
    FontConfig config;
    // Try basis33.ttf first, then basis33.otf
    if (hasCustomFont("assets/fonts/basis33.ttf")) {
        config.fontPath = "assets/fonts/basis33.ttf";
    } else if (hasCustomFont("assets/fonts/basis33.otf")) {
        config.fontPath = "assets/fonts/basis33.otf";
    } else if (hasCustomFont("assets/fonts/basis33.ttc")) {
        config.fontPath = "assets/fonts/basis33.ttc";
    }
    return config;
}

} // namespace font_loader