// Rasterize the trusted project fonts at build time. The guest only needs
// glyph metrics and an 8-bit coverage mask, keeping font parsing out of Ring 0.
#include <stdio.h>
#include <stdint.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static unsigned char input[1 << 20];

int main(int argc, char** argv) {
    if (argc != 4) return 1;
    const int sizes[] = {12, 14, 16, 18, 22, 28, 36, 13, 15, 17, 54, 72};
    FILE* out = fopen(argv[3], "wb");
    if (!out) return 1;
    for (unsigned i = 0; i < sizeof(sizes)/sizeof(int); ++i) {
        FILE* f = fopen(argv[i >= 7 && i <= 9 ? 2 : 1], "rb");
        if (!f || !fread(input, 1, sizeof(input), f) || !feof(f)) return 1;
        fclose(f);
        stbtt_fontinfo font;
        if (!stbtt_InitFont(&font, input, 0)) return 1;
        float scale = stbtt_ScaleForMappingEmToPixels(&font, sizes[i]);
        for (int c = 32; c < 127; ++c) {
            int w, h, x, y, advance;
            stbtt_GetCodepointHMetrics(&font, c, &advance, NULL);
            unsigned char* mask = stbtt_GetCodepointBitmap(&font, scale, scale, c, &w, &h, &x, &y);
            int16_t info[] = {w, h, x, y, (int)(advance*scale*64 + 0.5f)};
            fwrite(info, sizeof(info), 1, out);
            if (mask) {
                fwrite(mask, 1, w*h, out);
                stbtt_FreeBitmap(mask, NULL);
            }
        }
    }
    return fclose(out);
}
