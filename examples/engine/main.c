/*
----------------------------------------------------------------
Contents:
This file implements an example OpenGL 4.3 host for Arbor: window, input, text layout, clipboard, undo and rendering.
Link it with an example that defines main_structure and the example callbacks below.

----------------------------------------------------------------
Code info:
- OpenGL 4.3 core, GLFW 3.3 or newer, glad loader
- stb_truetype and stb_image for fonts and images

----------------------------------------------------------------
Notes:
- Example host, not a production renderer: atlases never evict, slots are a fixed pool, fonts and images load on first use
- Glyphs live only on the GPU: one SSBO pool, written per text allocation; Growth copies it GPU-side
- Per-frame buffers are orphaned and refilled, so the CPU never waits on the frame the GPU is still drawing
- Clipboxes are inverted on CPU, so fragments test them with one 2x3 multiply each
- Texture slots must match the fragment shader's tex_samplers[] length; Fonts and the image atlas share them
- Text box spans whole lines: line k occupies [k * line, (k + 1) * line), so descenders and carets stay inside
*/

#include "thirdparty/glad.h"
#include <GLFW/glfw3.h>

#include "arbor/arbor.h"
#include "thirdparty/stb_truetype.h"
#include "thirdparty/stb_image.h"

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

// ===========================
// Example Specific

// UI tree to render, provided by the example linked against this engine
extern arb_node main_structure[];

// Example callbacks
void initial_size(int* width, int* height);
void init(void);
void frame(void);
void term(void);

// ===========================
// Configuration

#define ENGINE_WINDOW_TITLE             "Arbor UI - GL Host"
#define ENGINE_GL_VERSION_MAJOR         4
#define ENGINE_GL_VERSION_MINOR         3

#define ENGINE_DEFAULT_FONT_PATH        "assets/roboto.ttf"
#define ENGINE_FONT_BAKE_PIXEL_HEIGHT   64.0f
#define ENGINE_FONT_ATLAS_SIZE          2048
#define ENGINE_FONT_SDF_PADDING         5
#define ENGINE_FONT_SDF_ONEDGE          128
#define ENGINE_FONT_SDF_DISTANCE_SCALE  64.0f
#define ENGINE_FONT_TAB_SPACES          4

#define ENGINE_IMAGE_ATLAS_SIZE         2048
#define ENGINE_ATLAS_GUTTER             1           // Empty pixels around each packed rect

#define ENGINE_VERTEX_SHADER_PATH       "shaders/shader.vert"
#define ENGINE_FRAGMENT_SHADER_PATH     "shaders/shader.frag"
#define ENGINE_MAX_TEXTURE_SLOTS        16          // Must match tex_samplers[] in the fragment shader

#define ENGINE_GLYPH_POOL_INITIAL       4096        // Glyphs
#define ENGINE_STREAM_INITIAL_BYTES     4096
#define ENGINE_ARRAY_INITIAL            256
#define ENGINE_MAX_DELTA_TIME           0.1f        // Seconds; Long stalls do not jump animations
#define ENGINE_MAX_KEY_EVENTS           256

// ===========================
// GPU Objects
// Mirrors of the shader std430 structs

typedef struct uv_2d {
    float       min_x, min_y;       // Rectangle left-down corner
    float       max_x, max_y;       // Rectangle right-up corner
} uv_2d;

// Quad instance: draw item, and glyph if it's text
typedef struct gpu_instance {
    int         item;               // Draw item index
    int         glyph;              // Glyph pool index, -1 for box
} gpu_instance;

typedef struct gpu_draw_item {
    arb_mat3x2  transform;          // Box transform
    uv_2d       atlas_position;     // Texture region
    int         texture_index;      // 0 no texture, -(slot + 1) font, slot + 1 image
    int         clipbox_index;      // -1 no clipbox
    uint32_t    shader_index;       // Passed through for custom effects
    int         rounding_pixel;     // Box corner rounding radius
    float       r, g, b, a;         // Tint
} gpu_draw_item;

typedef struct gpu_clipbox {
    arb_mat3x2  inverse;            // Normalized coordinates to clipbox local [-1, 1]
    int         parent;             // Parent clipbox, -1 if none
    int         padding;            // std430 struct stride is 32
} gpu_clipbox;

// Glyph quad in pixels from text box bottom-left, y up; Resolution changes do not invalidate it
typedef struct gpu_glyph {
    uv_2d       atlas_position;     // Font atlas region
    float       off_x, off_y;       // Quad left and top
    float       size_x, size_y;     // Quad size
} gpu_glyph;

// std430 strides; Struct sizes must match them
typedef char assert_instance_size [(sizeof(gpu_instance)  ==  8) ? 1 : -1];
typedef char assert_draw_item_size[(sizeof(gpu_draw_item) == 72) ? 1 : -1];
typedef char assert_clipbox_size  [(sizeof(gpu_clipbox)   == 32) ? 1 : -1];
typedef char assert_glyph_size    [(sizeof(gpu_glyph)     == 32) ? 1 : -1];

// Streamed SSBO, orphaned every upload
typedef struct gpu_stream {
    GLuint      buffer;
    size_t      capacity;           // Bytes
} gpu_stream;

// ===========================
// Host Objects

// Shelf packer for atlases
typedef struct shelf_packer {
    int         size;               // Square atlas side
    int         x, y;               // Pen
    int         row_height;         // Tallest rect of current row
} shelf_packer;

typedef struct font_glyph {
    uint32_t    codepoint;
    int         index;              // stb glyph index, for kerning
    uv_2d       uv;                 // Atlas region, zero for empty glyphs
    float       off_x, off_y;       // Bake pixels from pen to quad top-left, y down
    float       size_x, size_y;     // Bake pixels
    float       advance;            // Bake pixels
} font_glyph;

typedef struct font_atlas {
    char*           key;            // Font path, owned
    uint64_t        hash;           // Key hash, compared before key
    int             slot;           // Texture slot
    GLuint          texture;
    stbtt_fontinfo  info;
    unsigned char*  ttf;            // Font file, referenced by info
    float           bake_scale;     // stb scale for ENGINE_FONT_BAKE_PIXEL_HEIGHT
    int             ascent, descent, line_gap;  // Unscaled vertical metrics
    shelf_packer    packer;
    font_glyph*     glyphs;
    size_t          glyph_count, glyph_capacity;
    uint32_t*       table;          // Codepoint hash table: glyph index + 1, 0 empty
    size_t          table_capacity;
} font_atlas;

typedef struct cached_image {
    char*       key;                // Image path, owned
    uint64_t    hash;               // Key hash, compared before key
    uv_2d       uv;                 // Atlas region
} cached_image;

typedef struct image_atlas {
    int             slot;           // Texture slot, -1 if atlas disabled
    GLuint          texture;
    shelf_packer    packer;
    cached_image*   images;
    size_t          count, capacity;
} image_atlas;

// Glyph pool block, in glyphs
typedef struct glyph_block {
    size_t      offset;
    size_t      count;
} glyph_block;

// Text renderer handle given to arbor
typedef struct text_allocation {
    size_t      offset;             // Glyph pool index
    size_t      count;              // Glyphs
} text_allocation;

// GPU-only glyph storage with first-fit free list
typedef struct glyph_pool {
    GLuint          buffer;
    size_t          capacity;       // Glyphs
    glyph_block*    free_blocks;    // Sorted by offset, adjacent blocks merged
    size_t          free_count, free_capacity;
} glyph_pool;

// ===========================
// Internal State

// Window
static GLFWwindow*      g_window;
static arb_cache*       g_cache;
static float            g_scroll_x, g_scroll_y;
static int              g_pressed_left, g_pressed_right;   // Presses since last frame - a click within one frame still lands

// Keyboard events of current frame, in arrival order; Text events point into g_key_text
static arb_key_event    g_key_events[ENGINE_MAX_KEY_EVENTS];
static char             g_key_text[ENGINE_MAX_KEY_EVENTS][5];
static size_t           g_key_events_count;

// Last window size limits pushed to GLFW, in framebuffer pixels
static arb_requests     g_applied_limits;
static int              g_applied_limits_valid;

// Rendering
static GLuint           g_program;
static GLint            g_loc_resolution_width, g_loc_resolution_height;
static GLuint           g_vao;
static gpu_stream       g_instances_stream, g_draw_items_stream, g_clipboxes_stream;
static int              g_next_texture_slot;
static int              g_inited;

// Frame arrays, kept between frames
static gpu_instance*    g_instances;    static size_t g_instances_capacity;
static gpu_draw_item*   g_draw_items;   static size_t g_draw_items_capacity;
static gpu_clipbox*     g_clipboxes;    static size_t g_clipboxes_capacity;

// Resources
static font_atlas*      g_fonts;        static size_t g_font_count, g_font_capacity;
static image_atlas      g_images = {.slot = -1};
static glyph_pool       g_glyphs;

// ===========================
// Helpers

// Grows array to hold count elements; Doubles from ENGINE_ARRAY_INITIAL; Returns 0 on allocation failure
static int array_reserve(void** array, size_t* capacity, size_t count, size_t size) {
    if (count <= *capacity) return 1;
    size_t new_capacity = *capacity ? *capacity : ENGINE_ARRAY_INITIAL;
    while (new_capacity < count) new_capacity *= 2;

    void* grown = realloc(*array, new_capacity * size);
    if (!grown) return 0;
    *array = grown; *capacity = new_capacity;
    return 1;
}

// FNV-1a
static uint64_t hash_string(const char* s) {
    uint64_t h = 0xcbf29ce484222325ULL;
    while (*s) { h ^= (unsigned char)*s++; h *= 0x100000001b3ULL; }
    return h;
}

static char* local_strdup(const char* s) {
    size_t bytes = strlen(s) + 1;
    char*  copy  = malloc(bytes);
    if (copy) memcpy(copy, s, bytes);
    return copy;
}

static char* read_file_content(const char* path) {
    FILE* file = fopen(path, "rb");
    if (!file) { fprintf(stderr, "ERROR: Could not open file: %s\n", path); return NULL; }

    char* buffer = NULL;
    long  length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length >= 0 && fseek(file, 0, SEEK_SET) == 0 && (buffer = malloc((size_t)length + 1))) {
        buffer[fread(buffer, 1, (size_t)length, file)] = '\0';
    }
    else fprintf(stderr, "ERROR: Could not read file: %s\n", path);

    fclose(file);
    return buffer;
}

// Decodes one code point, never reading at or past end; Invalid or cut sequence is U+FFFD of one byte
static uint32_t decode_utf8(const char** p, const char* end) {
    const unsigned char* s     = (const unsigned char*)*p;
    size_t               avail = (size_t)(end - *p);
    uint32_t             cp;
    size_t               bytes;

    if      (s[0] < 0x80)           { cp = s[0];        bytes = 1; }
    else if ((s[0] & 0xE0) == 0xC0) { cp = s[0] & 0x1F; bytes = 2; }
    else if ((s[0] & 0xF0) == 0xE0) { cp = s[0] & 0x0F; bytes = 3; }
    else if ((s[0] & 0xF8) == 0xF0) { cp = s[0] & 0x07; bytes = 4; }
    else { *p += 1; return 0xFFFD; }

    if (bytes > avail) { *p += 1; return 0xFFFD; }
    for (size_t i = 1; i < bytes; i++) {
        if ((s[i] & 0xC0) != 0x80) { *p += 1; return 0xFFFD; }
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    *p += bytes;
    return cp;
}

// Places w x h rect with gutter; Returns 0 when atlas is full
static int shelf_pack(shelf_packer* packer, int w, int h, int* out_x, int* out_y) {
    int gw = w + 2 * ENGINE_ATLAS_GUTTER, gh = h + 2 * ENGINE_ATLAS_GUTTER;
    if (packer->x + gw > packer->size) { packer->x = 0; packer->y += packer->row_height; packer->row_height = 0; }
    if (packer->y + gh > packer->size || gw > packer->size) return 0;

    *out_x = packer->x + ENGINE_ATLAS_GUTTER;
    *out_y = packer->y + ENGINE_ATLAS_GUTTER;
    packer->x += gw;
    if (gh > packer->row_height) packer->row_height = gh;
    return 1;
}

// Atlas region of packed rect; Texture rows go down, uv v goes up, so v of the rect bottom is min
static uv_2d packed_uv(int x, int y, int w, int h, int size) {
    float s = (float)size;
    return (uv_2d){x / s, (y + h) / s, (x + w) / s, y / s};
}

static int allocate_texture_slot(void) {
    return g_next_texture_slot < ENGINE_MAX_TEXTURE_SLOTS ? g_next_texture_slot++ : -1;
}

// Creates atlas texture bound to its own slot unit, so updates never disturb other slots
static GLuint create_atlas_texture(int slot, GLint format, int size) {
    GLuint texture;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0 + (GLenum)slot);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format, size, size, 0, (GLenum)format, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

// ===========================
// Font System

static font_glyph* font_find_glyph(const font_atlas* font, uint32_t codepoint) {
    if (!font->table_capacity) return NULL;
    size_t mask = font->table_capacity - 1;
    for (size_t i = (codepoint * 2654435761u) & mask;; i = (i + 1) & mask) {
        uint32_t entry = font->table[i];
        if (!entry) return NULL;
        if (font->glyphs[entry - 1].codepoint == codepoint) return &font->glyphs[entry - 1];
    }
}

// Appends glyph and indexes it; Table is kept under 70% fill
static font_glyph* font_add_glyph(font_atlas* font, font_glyph glyph) {
    if (!array_reserve((void**)&font->glyphs, &font->glyph_capacity, font->glyph_count + 1, sizeof *font->glyphs)) return NULL;

    if ((font->glyph_count + 1) * 10 >= font->table_capacity * 7) {
        size_t    capacity = font->table_capacity ? font->table_capacity * 2 : ENGINE_ARRAY_INITIAL;
        uint32_t* table    = calloc(capacity, sizeof *table);
        if (!table) return NULL;
        for (size_t g = 0; g < font->glyph_count; g++) {
            size_t i = (font->glyphs[g].codepoint * 2654435761u) & (capacity - 1);
            while (table[i]) i = (i + 1) & (capacity - 1);
            table[i] = (uint32_t)g + 1;
        }
        free(font->table);
        font->table = table; font->table_capacity = capacity;
    }

    size_t mask = font->table_capacity - 1, i = (glyph.codepoint * 2654435761u) & mask;
    while (font->table[i]) i = (i + 1) & mask;
    font->table[i] = (uint32_t)++font->glyph_count;
    font->glyphs[font->glyph_count - 1] = glyph;
    return &font->glyphs[font->glyph_count - 1];
}

// Cached glyph of codepoint; Bakes SDF on first use; Missing codepoints are cached as '?'
static font_glyph* font_get_glyph(font_atlas* font, uint32_t codepoint) {
    font_glyph* found = font_find_glyph(font, codepoint);
    if (found) return found;

    int index = stbtt_FindGlyphIndex(&font->info, (int)codepoint);
    if (!index && codepoint != '?') {
        font_glyph* fallback = font_get_glyph(font, '?');
        if (!fallback) return NULL;
        font_glyph copy = *fallback;
        copy.codepoint  = codepoint;
        return font_add_glyph(font, copy);
    }

    font_glyph glyph = {.codepoint = codepoint, .index = index};
    int advance, lsb;
    stbtt_GetGlyphHMetrics(&font->info, index, &advance, &lsb);
    glyph.advance = advance * font->bake_scale;
    if (stbtt_IsGlyphEmpty(&font->info, index)) return font_add_glyph(font, glyph);

    // Bake SDF into atlas; Full atlas leaves glyph invisible, cached so it is not retried
    int w, h, xoff, yoff, x, y;
    unsigned char* sdf = stbtt_GetGlyphSDF(
        &font->info, font->bake_scale, index, ENGINE_FONT_SDF_PADDING, ENGINE_FONT_SDF_ONEDGE, ENGINE_FONT_SDF_DISTANCE_SCALE,
        &w, &h, &xoff, &yoff
    );
    if (sdf && shelf_pack(&font->packer, w, h, &x, &y)) {
        glActiveTexture(GL_TEXTURE0 + (GLenum)font->slot);
        glBindTexture(GL_TEXTURE_2D, font->texture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RED, GL_UNSIGNED_BYTE, sdf);
        glyph.uv     = packed_uv(x, y, w, h, font->packer.size);
        glyph.off_x  = (float)xoff;
        glyph.off_y  = (float)yoff;
        glyph.size_x = (float)w;
        glyph.size_y = (float)h;
    }
    else if (sdf) fprintf(stderr, "WARNING: Font atlas full for %s\n", font->key);
    stbtt_FreeSDF(sdf, font->info.userdata);
    return font_add_glyph(font, glyph);
}

// Font of path, loaded on first use; NULL or empty path is the default font
static font_atlas* get_or_load_font(const char* path) {
    if (!path || !path[0]) path = ENGINE_DEFAULT_FONT_PATH;

    uint64_t hash = hash_string(path);
    for (size_t i = 0; i < g_font_count; i++) {
        if (g_fonts[i].hash == hash && !strcmp(g_fonts[i].key, path)) return &g_fonts[i];
    }

    // 1) Parse
    font_atlas font = {.hash = hash, .ttf = (unsigned char*)read_file_content(path)};
    if (!font.ttf) return NULL;
    if (!stbtt_InitFont(&font.info, font.ttf, stbtt_GetFontOffsetForIndex(font.ttf, 0))) {
        fprintf(stderr, "WARNING: Failed to parse font: %s\n", path);
        free(font.ttf); return NULL;
    }

    // 2) Reserve entry and slot
    font.key  = local_strdup(path);
    font.slot = font.key && array_reserve((void**)&g_fonts, &g_font_capacity, g_font_count + 1, sizeof *g_fonts) ? allocate_texture_slot() : -1;
    if (font.slot < 0) {
        fprintf(stderr, "WARNING: Cannot load font, out of texture slots or memory: %s\n", path);
        free(font.key); free(font.ttf); return NULL;
    }

    // 3) Metrics and atlas
    font.bake_scale  = stbtt_ScaleForPixelHeight(&font.info, ENGINE_FONT_BAKE_PIXEL_HEIGHT);
    font.packer.size = ENGINE_FONT_ATLAS_SIZE;
    font.texture     = create_atlas_texture(font.slot, GL_RED, ENGINE_FONT_ATLAS_SIZE);
    stbtt_GetFontVMetrics(&font.info, &font.ascent, &font.descent, &font.line_gap);

    g_fonts[g_font_count] = font;
    return &g_fonts[g_font_count++];
}

static void shutdown_fonts(void) {
    for (size_t i = 0; i < g_font_count; i++) {
        glDeleteTextures(1, &g_fonts[i].texture);
        free(g_fonts[i].ttf);
        free(g_fonts[i].glyphs);
        free(g_fonts[i].table);
        free(g_fonts[i].key);
    }
    free(g_fonts);
    g_fonts = NULL; g_font_count = g_font_capacity = 0;
}

// ===========================
// Image System

static void init_images(void) {
    g_images.slot = allocate_texture_slot();
    if (g_images.slot < 0) { fprintf(stderr, "WARNING: No free texture slots left, image atlas disabled\n"); return; }
    g_images.packer.size = ENGINE_IMAGE_ATLAS_SIZE;
    g_images.texture     = create_atlas_texture(g_images.slot, GL_RGBA, ENGINE_IMAGE_ATLAS_SIZE);
}

static void shutdown_images(void) {
    if (g_images.texture) glDeleteTextures(1, &g_images.texture);
    for (size_t i = 0; i < g_images.count; i++) free(g_images.images[i].key);
    free(g_images.images);
    g_images = (image_atlas){.slot = -1};
}

// Image of path, packed on first use; Failures are not cached, they warn on every use
static const cached_image* get_or_load_image(const char* path) {
    if (g_images.slot < 0) return NULL;

    uint64_t hash = hash_string(path);
    for (size_t i = 0; i < g_images.count; i++) {
        if (g_images.images[i].hash == hash && !strcmp(g_images.images[i].key, path)) return &g_images.images[i];
    }

    int w, h, channels, x, y;
    unsigned char* pixels = stbi_load(path, &w, &h, &channels, 4);
    if (!pixels) { fprintf(stderr, "WARNING: Failed to load image: %s\n", path); return NULL; }

    cached_image image = {.key = local_strdup(path), .hash = hash};
    int is_stored = image.key && array_reserve((void**)&g_images.images, &g_images.capacity, g_images.count + 1, sizeof image)
        && shelf_pack(&g_images.packer, w, h, &x, &y);
    if (is_stored) {
        glActiveTexture(GL_TEXTURE0 + (GLenum)g_images.slot);
        glBindTexture(GL_TEXTURE_2D, g_images.texture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        image.uv = packed_uv(x, y, w, h, g_images.packer.size);
        g_images.images[g_images.count++] = image;
    }
    else { fprintf(stderr, "WARNING: Image atlas full, cannot fit: %s\n", path); free(image.key); }

    stbi_image_free(pixels);
    return is_stored ? &g_images.images[g_images.count - 1] : NULL;
}

// ===========================
// Glyph Pool

static void init_glyph_pool(void) {
    glGenBuffers(1, &g_glyphs.buffer);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, g_glyphs.buffer);
    glBufferData(GL_SHADER_STORAGE_BUFFER, ENGINE_GLYPH_POOL_INITIAL * sizeof(gpu_glyph), NULL, GL_DYNAMIC_DRAW);
    g_glyphs.capacity = ENGINE_GLYPH_POOL_INITIAL;

    if (!array_reserve((void**)&g_glyphs.free_blocks, &g_glyphs.free_capacity, 1, sizeof(glyph_block))) return;
    g_glyphs.free_blocks[0] = (glyph_block){0, g_glyphs.capacity};
    g_glyphs.free_count     = 1;
}

static void shutdown_glyph_pool(void) {
    glDeleteBuffers(1, &g_glyphs.buffer);
    free(g_glyphs.free_blocks);
    g_glyphs = (glyph_pool){0};
}

// Returns range to free list, merging with neighbours; On allocation failure the range is lost
static void glyph_pool_free(size_t offset, size_t count) {
    if (!count) return;

    // First block after range
    size_t lo = 0, hi = g_glyphs.free_count;
    while (lo < hi) { size_t mid = (lo + hi) / 2; if (g_glyphs.free_blocks[mid].offset < offset) lo = mid + 1; else hi = mid; }

    glyph_block* blocks     = g_glyphs.free_blocks;
    int          joins_prev = lo > 0                  && blocks[lo - 1].offset + blocks[lo - 1].count == offset;
    int          joins_next = lo < g_glyphs.free_count && offset + count == blocks[lo].offset;

    if (joins_prev && joins_next) {
        blocks[lo - 1].count += count + blocks[lo].count;
        memmove(&blocks[lo], &blocks[lo + 1], (--g_glyphs.free_count - lo) * sizeof *blocks);
    }
    else if (joins_prev) blocks[lo - 1].count += count;
    else if (joins_next) { blocks[lo].offset = offset; blocks[lo].count += count; }
    else {
        if (!array_reserve((void**)&g_glyphs.free_blocks, &g_glyphs.free_capacity, g_glyphs.free_count + 1, sizeof *blocks)) return;
        blocks = g_glyphs.free_blocks;
        memmove(&blocks[lo + 1], &blocks[lo], (g_glyphs.free_count++ - lo) * sizeof *blocks);
        blocks[lo] = (glyph_block){offset, count};
    }
}

// Grows pool so its tail block holds count glyphs; Old content is copied GPU-side
static int glyph_pool_grow(size_t count) {
    const glyph_block* last = g_glyphs.free_count ? &g_glyphs.free_blocks[g_glyphs.free_count - 1] : NULL;
    size_t tail     = last && last->offset + last->count == g_glyphs.capacity ? last->count : 0;
    size_t capacity = g_glyphs.capacity;
    while (capacity - g_glyphs.capacity + tail < count) capacity *= 2;

    GLuint buffer;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    glBufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)(capacity * sizeof(gpu_glyph)), NULL, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_COPY_READ_BUFFER, g_glyphs.buffer);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, (GLsizeiptr)(g_glyphs.capacity * sizeof(gpu_glyph)));
    glDeleteBuffers(1, &g_glyphs.buffer);

    size_t old_capacity = g_glyphs.capacity;
    g_glyphs.buffer     = buffer;
    g_glyphs.capacity   = capacity;
    glyph_pool_free(old_capacity, capacity - old_capacity);
    return g_glyphs.free_count && g_glyphs.free_blocks[g_glyphs.free_count - 1].count >= count;
}

// Uploads glyphs into a first-fit range; Returns its offset, SIZE_MAX on failure
static size_t glyph_pool_alloc(size_t count, const gpu_glyph* glyphs) {
    size_t b = 0;
    while (b < g_glyphs.free_count && g_glyphs.free_blocks[b].count < count) b++;
    if (b == g_glyphs.free_count) {
        if (!glyph_pool_grow(count)) return SIZE_MAX;
        b = g_glyphs.free_count - 1;
    }

    glyph_block* block  = &g_glyphs.free_blocks[b];
    size_t       offset = block->offset;
    block->offset += count;
    block->count  -= count;
    if (!block->count) memmove(block, block + 1, (--g_glyphs.free_count - b) * sizeof *block);

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, g_glyphs.buffer);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, (GLintptr)(offset * sizeof(gpu_glyph)), (GLsizeiptr)(count * sizeof(gpu_glyph)), glyphs);
    return offset;
}

// ===========================
// Text Layout, Clipboard & Undo

void arb_injection_text_layout(
    const arb_text_data*    text_data,
    size_t                  length,
    int                     width_constrain,
    size_t*                 out_count,
    void**                  out_glyphs,
    int*                    out_width,
    int*                    out_height,
    size_t*                 out_stops_count,
    arb_text_stop**         out_stops
) {
    (void)width_constrain;
    *out_count = 0; *out_glyphs = NULL;
    *out_width = 0; *out_height = 0;
    if (out_stops) { *out_stops = NULL; *out_stops_count = 0; }

    font_atlas* font = text_data->text ? get_or_load_font(text_data->style->font) : NULL;
    if (!font) return;

    // Upper bounds: a glyph per byte, a stop per byte plus text start
    gpu_glyph*     glyphs = length ? malloc(length * sizeof *glyphs) : NULL;
    arb_text_stop* stops  = out_stops ? malloc((length + 1) * sizeof *stops) : NULL;
    if ((length && !glyphs) || (out_stops && !stops)) { free(glyphs); free(stops); return; }

    // Scales: font units to pixels, bake pixels to pixels; Whole pixel lines, so carets never drift from glyphs
    const float scale       = stbtt_ScaleForPixelHeight(&font->info, (float)text_data->style->size);
    const float bake_to_px  = (float)text_data->style->size / ENGINE_FONT_BAKE_PIXEL_HEIGHT;
    const float ascent      = font->ascent * scale;
    const int   line        = (int)(ascent - font->descent * scale + font->line_gap * scale + 0.5f);
    const char* text        = text_data->text;
    const char* end         = text + length;

    // 1) Lay glyphs top-down, y down from text top; Flipped to y up once height is known
    size_t      glyph_count = 0, stop_count = 0;
    int         lines       = 1;
    float       pen_x       = 0.0f, width = 0.0f;
    int         prev_index  = 0;
    if (stops) stops[stop_count++] = (arb_text_stop){0, 0, 0, line};
    for (const char* p = text; p < end;) {
        uint32_t cp = decode_utf8(&p, end);
        if (cp == '\n') {
            if (pen_x > width) width = pen_x;
            pen_x = 0.0f; prev_index = 0;
            if (stops) stops[stop_count++] = (arb_text_stop){(size_t)(p - text), 0, lines * line, line};
            lines++;
            continue;
        }

        const font_glyph* g = font_get_glyph(font, cp == '\t' ? ' ' : cp);
        if (g) {
            if (prev_index) pen_x += stbtt_GetGlyphKernAdvance(&font->info, prev_index, g->index) * scale;
            if (g->size_x > 0.0f) glyphs[glyph_count++] = (gpu_glyph){
                .atlas_position = g->uv,
                .off_x          = pen_x + g->off_x * bake_to_px,
                .off_y          = (lines - 1) * line + ascent + g->off_y * bake_to_px,
                .size_x         = g->size_x * bake_to_px,
                .size_y         = g->size_y * bake_to_px,
            };
            pen_x     += g->advance * bake_to_px * (cp == '\t' ? ENGINE_FONT_TAB_SPACES : 1);
            prev_index = g->index;
        }
        if (stops) stops[stop_count++] = (arb_text_stop){(size_t)(p - text), (int)(pen_x + 0.5f), (lines - 1) * line, line};
    }
    if (pen_x > width) width = pen_x;

    // 2) Flip glyph tops to y up from text bottom
    const int height = lines * line;
    for (size_t i = 0; i < glyph_count; i++) glyphs[i].off_y = height - glyphs[i].off_y;

    *out_width  = (int)ceilf(width);
    *out_height = height;
    *out_count  = glyph_count;
    *out_glyphs = glyph_count ? glyphs : NULL;
    if (!glyph_count) free(glyphs);
    if (stops) { *out_stops = stops; *out_stops_count = stop_count; }
}

// Clipboard through GLFW - text only; Other MIME formats need per-OS code
void arb_injection_clipboard_set(const char* format, const void* data, size_t bytes, int append) {
    if (strcmp(format, ARB_CLIPBOARD_TEXT)) { if (!append) glfwSetClipboardString(g_window, ""); return; }
    char* copy = malloc(bytes + 1);     // GLFW wants a terminated string
    if (!copy) return;
    memcpy(copy, data, bytes);
    copy[bytes] = '\0';
    glfwSetClipboardString(g_window, copy);
    free(copy);
}

const void* arb_injection_clipboard_get(const char* format, size_t* bytes) {
    if (strcmp(format, ARB_CLIPBOARD_TEXT)) return NULL;
    const char* text = glfwGetClipboardString(g_window);
    if (!text || !text[0]) return NULL;
    *bytes = strlen(text);
    return text;
}

// Undo stack - client side of arb_injection_undo_push
// Entries keep payloads in one growing pool; Entry with merge set belongs to the step before it
// Applications push their own operations through the same function (own apply, own source)

typedef struct undo_entry {
    arb_undo_func   apply;
    size_t          offset, bytes;  // Payload in pool
    const void*     source;
    int             merge;
} undo_entry;

static undo_entry*  g_undo_entries;     static size_t g_undo_entries_capacity;
static size_t       g_undo_top, g_undo_count;           // Applied entries; All entries, redo above top
static char*        g_undo_pool;        static size_t g_undo_pool_capacity;

void arb_injection_undo_push(arb_undo_func apply, const void* data, size_t bytes, const void* source, int merge) {
    size_t offset = g_undo_top ? g_undo_entries[g_undo_top - 1].offset + g_undo_entries[g_undo_top - 1].bytes : 0;
    if (!array_reserve((void**)&g_undo_entries, &g_undo_entries_capacity, g_undo_top + 1, sizeof *g_undo_entries)) return;
    if (!array_reserve((void**)&g_undo_pool, &g_undo_pool_capacity, offset + bytes, 1))                             return;

    memcpy(g_undo_pool + offset, data, bytes);
    merge = merge && g_undo_top > 0 && g_undo_entries[g_undo_top - 1].source == source;   // Never glue onto another source
    g_undo_entries[g_undo_top] = (undo_entry){apply, offset, bytes, source, merge};
    g_undo_count = ++g_undo_top;    // New operation drops redo
}

// Undo: newest entry first, whole step; Redo: oldest first, whole step
static void undo_step(int redo) {
    if (!redo) {
        while (g_undo_top) {
            undo_entry* e = &g_undo_entries[--g_undo_top];
            e->apply(e->bytes, g_undo_pool + e->offset, 1);
            if (!e->merge) break;
        }
        return;
    }
    if (g_undo_top == g_undo_count) return;
    do {
        undo_entry* e = &g_undo_entries[g_undo_top++];
        e->apply(e->bytes, g_undo_pool + e->offset, 0);
    } while (g_undo_top < g_undo_count && g_undo_entries[g_undo_top].merge);
}

static void shutdown_undo(void) {
    free(g_undo_entries); g_undo_entries = NULL; g_undo_entries_capacity = 0;
    free(g_undo_pool);    g_undo_pool    = NULL; g_undo_pool_capacity    = 0;
    g_undo_top = g_undo_count = 0;
}

// ===========================
// Input

static void push_key_event(uint32_t key, uint32_t mods, const char* text, size_t text_bytes) {
    if (g_key_events_count >= ENGINE_MAX_KEY_EVENTS) return;
    size_t i = g_key_events_count++;
    g_key_events[i] = (arb_key_event){.key = key, .mods = mods};
    if (!text) return;
    memcpy(g_key_text[i], text, text_bytes);
    g_key_text[i][text_bytes] = '\0';
    g_key_events[i].text      = g_key_text[i];
}

// Platform meaning of modifiers: shortcut - Ctrl/Cmd, word jumps - Ctrl/Alt
static uint32_t arb_mods_from_glfw(int glfw_mods) {
    uint32_t mods = 0;
    if (glfw_mods & GLFW_MOD_SHIFT) mods |= arb_key_mod_shift;
#ifdef __APPLE__
    if (glfw_mods & GLFW_MOD_SUPER) mods |= arb_key_mod_shortcut;
    if (glfw_mods & GLFW_MOD_ALT)   mods |= arb_key_mod_word;
#else
    // Windows reports AltGr as Ctrl+Alt - typing 'ą' must not act as Ctrl+A
    if ((glfw_mods & GLFW_MOD_CONTROL) && !(glfw_mods & GLFW_MOD_ALT)) mods |= arb_key_mod_shortcut | arb_key_mod_word;
#endif
    return mods;
}

// Currently held modifiers, for shift+click
static uint32_t held_mods(void) {
    #define HELD(k) (glfwGetKey(g_window, k) == GLFW_PRESS)
    int glfw_mods = 0;
    if (HELD(GLFW_KEY_LEFT_SHIFT)   || HELD(GLFW_KEY_RIGHT_SHIFT))   glfw_mods |= GLFW_MOD_SHIFT;
    if (HELD(GLFW_KEY_LEFT_CONTROL) || HELD(GLFW_KEY_RIGHT_CONTROL)) glfw_mods |= GLFW_MOD_CONTROL;
    if (HELD(GLFW_KEY_LEFT_ALT)     || HELD(GLFW_KEY_RIGHT_ALT))     glfw_mods |= GLFW_MOD_ALT;
    if (HELD(GLFW_KEY_LEFT_SUPER)   || HELD(GLFW_KEY_RIGHT_SUPER))   glfw_mods |= GLFW_MOD_SUPER;
    #undef HELD
    return arb_mods_from_glfw(glfw_mods);
}

static void scroll_callback(GLFWwindow* window, double x, double y) {
    (void)window;
    g_scroll_x += (float)x;
    g_scroll_y += (float)y;
}

static void mouse_button_callback(GLFWwindow* window, int button, int action, int mods) {
    (void)window; (void)mods;
    if (action != GLFW_PRESS) return;
    if (button == GLFW_MOUSE_BUTTON_LEFT)  g_pressed_left  = 1;
    if (button == GLFW_MOUSE_BUTTON_RIGHT) g_pressed_right = 1;
}

static void char_callback(GLFWwindow* window, unsigned int cp) {
    (void)window;
    char   utf8[4];
    size_t bytes;
    if      (cp < 0x80)    { utf8[0] = (char)cp; bytes = 1; }
    else if (cp < 0x800)   { utf8[0] = (char)(0xC0 | (cp >> 6));  utf8[1] = (char)(0x80 | (cp & 0x3F)); bytes = 2; }
    else if (cp < 0x10000) { utf8[0] = (char)(0xE0 | (cp >> 12)); utf8[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); utf8[2] = (char)(0x80 | (cp & 0x3F)); bytes = 3; }
    else {
        utf8[0] = (char)(0xF0 | (cp >> 18));         utf8[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        utf8[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); utf8[3] = (char)(0x80 | (cp & 0x3F)); bytes = 4;
    }
    push_key_event(0, 0, utf8, bytes);
}

static void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods) {
    (void)window;
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;

    uint32_t k = 0;
    switch (key) {
        case GLFW_KEY_LEFT:      { k = arb_key_left;      } break;
        case GLFW_KEY_RIGHT:     { k = arb_key_right;     } break;
        case GLFW_KEY_UP:        { k = arb_key_up;        } break;
        case GLFW_KEY_DOWN:      { k = arb_key_down;      } break;
        case GLFW_KEY_HOME:      { k = arb_key_home;      } break;
        case GLFW_KEY_END:       { k = arb_key_end;       } break;
        case GLFW_KEY_BACKSPACE: { k = arb_key_backspace; } break;
        case GLFW_KEY_DELETE:    { k = arb_key_delete;    } break;
        case GLFW_KEY_ENTER: case GLFW_KEY_KP_ENTER: { k = arb_key_enter; } break;
        case GLFW_KEY_TAB:       { k = arb_key_tab;       } break;
        case GLFW_KEY_ESCAPE:    { k = arb_key_escape;    } break;
        default: {
            // Printable keys by current layout (GLFW codes are US positions), so Ctrl+Z works on AZERTY too
            const char* name = glfwGetKeyName(key, scancode);
            if (name && name[0] && !name[1] && (unsigned char)name[0] < 0x80) {
                k = (uint32_t)(name[0] >= 'a' && name[0] <= 'z' ? name[0] - 'a' + 'A' : name[0]);
            }
            else if (key >= GLFW_KEY_SPACE && key <= GLFW_KEY_GRAVE_ACCENT) k = (uint32_t)key;
        } break;
    }
    uint32_t m = arb_mods_from_glfw(mods);

    // Undo and redo belong to the application, not to the focused widget
    if ((m & arb_key_mod_shortcut) && k == 'Z') { undo_step(m & arb_key_mod_shift ? 1 : 0); return; }
    if ((m & arb_key_mod_shortcut) && k == 'Y') { undo_step(1); return; }

    if (k) push_key_event(k, m, NULL, 0);
}

// Arbor reports limits in framebuffer pixels, GLFW takes screen coordinates; They differ on HiDPI
// 0 or UINT32_MAX means no limit
static void apply_window_size_limits(const arb_requests* access) {
    if (g_applied_limits_valid &&
        access->minimum_x == g_applied_limits.minimum_x && access->minimum_y == g_applied_limits.minimum_y &&
        access->maximum_x == g_applied_limits.maximum_x && access->maximum_y == g_applied_limits.maximum_y) return;

    int win_w, win_h, fb_w, fb_h;
    glfwGetWindowSize(g_window, &win_w, &win_h);
    glfwGetFramebufferSize(g_window, &fb_w, &fb_h);
    float sx = (fb_w > 0 && win_w > 0) ? (float)win_w / fb_w : 1.0f;
    float sy = (fb_h > 0 && win_h > 0) ? (float)win_h / fb_h : 1.0f;

    #define LIMIT(v, s) ((v) && (v) != UINT32_MAX ? (int)((v) * (s) + 0.5f) : GLFW_DONT_CARE)
    int min_w = LIMIT(access->minimum_x, sx), min_h = LIMIT(access->minimum_y, sy);
    int max_w = LIMIT(access->maximum_x, sx), max_h = LIMIT(access->maximum_y, sy);
    #undef LIMIT

    // GLFW rejects min > max; Maximum wins
    if (min_w != GLFW_DONT_CARE && max_w != GLFW_DONT_CARE && min_w > max_w) min_w = max_w;
    if (min_h != GLFW_DONT_CARE && max_h != GLFW_DONT_CARE && min_h > max_h) min_h = max_h;
    glfwSetWindowSizeLimits(g_window, min_w, min_h, max_w, max_h);

    g_applied_limits       = *access;
    g_applied_limits_valid = 1;
}

// ===========================
// Rendering

static GLuint compile_shader(GLenum type, const char* path) {
    char* source = read_file_content(path);
    if (!source) return 0;

    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, (const char* const*)&source, NULL);
    glCompileShader(shader);
    free(source);

    GLint success;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success) return shader;

    GLchar log[1024];
    glGetShaderInfoLog(shader, sizeof log, NULL, log);
    fprintf(stderr, "ERROR: Shader compilation failed in %s\n%s\n", path, log);
    glDeleteShader(shader);
    return 0;
}

static GLuint load_shaders(const char* vertex_path, const char* fragment_path) {
    GLuint vertex   = compile_shader(GL_VERTEX_SHADER,   vertex_path);
    GLuint fragment = compile_shader(GL_FRAGMENT_SHADER, fragment_path);
    GLuint program  = 0;

    if (vertex && fragment) {
        program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);

        GLint success;
        glGetProgramiv(program, GL_LINK_STATUS, &success);
        if (!success) {
            GLchar log[1024];
            glGetProgramInfoLog(program, sizeof log, NULL, log);
            fprintf(stderr, "ERROR: Shader linking failed\n%s\n", log);
            glDeleteProgram(program);
            program = 0;
        }
    }

    glDeleteShader(vertex);
    glDeleteShader(fragment);
    return program;
}

// Orphans stream buffer and fills it, then binds it to binding point
static void stream_upload(gpu_stream* stream, GLuint binding, const void* data, size_t bytes) {
    if (!stream->capacity || bytes > stream->capacity) {
        size_t capacity = stream->capacity ? stream->capacity : ENGINE_STREAM_INITIAL_BYTES;
        while (capacity < bytes) capacity *= 2;
        stream->capacity = capacity;
    }

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, stream->buffer);
    glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)stream->capacity, NULL, GL_STREAM_DRAW);
    if (bytes) glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)bytes, data);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding, stream->buffer);
}

// Inverse of clipbox transform; Degenerate clipbox maps every point outside, so it clips everything
static arb_mat3x2 clipbox_inverse(arb_mat3x2 t) {
    float a = t.m[0][0], c = t.m[0][1], b = t.m[1][0], d = t.m[1][1];
    float det = a * d - b * c;
    if (det == 0.0f) return (arb_mat3x2){{{0, 0}, {0, 0}, {2, 2}}};

    float ia = d / det, ib = -b / det, ic = -c / det, id = a / det;
    float tx = t.m[2][0], ty = t.m[2][1];
    return (arb_mat3x2){{{ia, ic}, {ib, id}, {-(ia * tx + ib * ty), -(ic * tx + id * ty)}}};
}

// Applies text requests: frees first, a node may free and allocate in one frame
static void process_text_requests(const arb_requests* access) {
    for (size_t i = 0; i < access->text_free_count; i++) {
        text_allocation* alloc = access->text_free_requests[i].text_pointer;
        if (!alloc) continue;
        glyph_pool_free(alloc->offset, alloc->count);
        free(alloc);
    }

    for (size_t i = 0; i < access->text_alloc_count; i++) {
        const arb_text_alloc_request* req   = &access->text_alloc_requests[i];
        text_allocation*              alloc = malloc(sizeof *alloc);
        size_t                        offset = alloc ? glyph_pool_alloc(req->glyphs_count, req->glyphs) : SIZE_MAX;
        if (offset == SIZE_MAX) { free(alloc); alloc = NULL; }
        else *alloc = (text_allocation){offset, req->glyphs_count};
        *req->text_pointer_out = alloc;
    }
}

// Converts draw requests to draw items and quad instances; Returns instances count
static size_t build_draws(const arb_requests* access) {
    size_t instances = 0;
    if (!array_reserve((void**)&g_draw_items, &g_draw_items_capacity, access->draws_count, sizeof *g_draw_items)) return 0;
    if (!array_reserve((void**)&g_instances,  &g_instances_capacity,  access->draws_count, sizeof *g_instances))  return 0;

    for (size_t i = 0; i < access->draws_count; i++) {
        const arb_draw_request* req  = &access->draws_requests[i];
        gpu_draw_item*          item = &g_draw_items[i];
        *item = (gpu_draw_item){.transform = req->transform, .clipbox_index = req->clip_index, .atlas_position = {0, 0, 1, 1}};

        // Box: one quad, optional image region
        if (req->is_box_not_text) {
            const arb_box_data* box   = &req->box.data;
            const cached_image* image = box->image ? get_or_load_image(box->image) : NULL;
            item->shader_index   = box->shader;
            item->rounding_pixel = (int)box->rounding;
            item->r = box->tint.r / 255.0f; item->g = box->tint.g / 255.0f; item->b = box->tint.b / 255.0f; item->a = box->tint.a / 255.0f;
            if (image) { item->texture_index = g_images.slot + 1; item->atlas_position = image->uv; }
            g_instances[instances++] = (gpu_instance){(int)i, -1};
            continue;
        }

        // Text: one quad per glyph of its pool range; Font was loaded by layout
        const text_allocation* alloc = *req->text.pointer;
        const font_atlas*      font  = get_or_load_font(req->text.font);
        item->shader_index = req->text.shader;
        item->r = req->text.tint.r / 255.0f; item->g = req->text.tint.g / 255.0f; item->b = req->text.tint.b / 255.0f; item->a = req->text.tint.a / 255.0f;
        if (!alloc || !font) continue;

        item->texture_index = -(font->slot + 1);
        if (!array_reserve((void**)&g_instances, &g_instances_capacity, instances + alloc->count, sizeof *g_instances)) break;
        for (size_t g = 0; g < alloc->count; g++) g_instances[instances++] = (gpu_instance){(int)i, (int)(alloc->offset + g)};
    }
    return instances;
}

static void draw_frame(const arb_requests* access, int width, int height) {
    process_text_requests(access);

    // Clipboxes, inverted for fragment tests
    if (!array_reserve((void**)&g_clipboxes, &g_clipboxes_capacity, access->clipboxes_count, sizeof *g_clipboxes)) return;
    for (size_t i = 0; i < access->clipboxes_count; i++) {
        g_clipboxes[i] = (gpu_clipbox){clipbox_inverse(access->clipboxes_requests[i].transform), access->clipboxes_requests[i].parent, 0};
    }
    size_t instances = build_draws(access);

    // Upload frame data
    stream_upload(&g_instances_stream,  0, g_instances,  instances * sizeof *g_instances);
    stream_upload(&g_draw_items_stream, 1, g_draw_items, access->draws_count * sizeof *g_draw_items);
    stream_upload(&g_clipboxes_stream,  3, g_clipboxes,  access->clipboxes_count * sizeof *g_clipboxes);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, g_glyphs.buffer);

    // State is set every frame, example frame() callbacks may touch it
    glViewport(0, 0, width, height);
    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glUseProgram(g_program);
    glUniform1ui(g_loc_resolution_width,  (GLuint)width);
    glUniform1ui(g_loc_resolution_height, (GLuint)height);
    for (size_t f = 0; f < g_font_count; f++) { glActiveTexture(GL_TEXTURE0 + (GLenum)g_fonts[f].slot); glBindTexture(GL_TEXTURE_2D, g_fonts[f].texture); }
    if (g_images.slot >= 0) { glActiveTexture(GL_TEXTURE0 + (GLenum)g_images.slot); glBindTexture(GL_TEXTURE_2D, g_images.texture); }

    if (instances) {
        glBindVertexArray(g_vao);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)instances);
        glBindVertexArray(0);
    }
}

// ===========================
// Engine Lifecycle

static void term_main(void);

static void init_main(void) {
    if (!glfwInit()) { fprintf(stderr, "ERROR: Failed to init GLFW. Exiting.\n"); exit(EXIT_FAILURE); }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, ENGINE_GL_VERSION_MAJOR);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, ENGINE_GL_VERSION_MINOR);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    int width, height; initial_size(&width, &height);
    g_window = glfwCreateWindow(width, height, ENGINE_WINDOW_TITLE, NULL, NULL);
    if (!g_window) { fprintf(stderr, "ERROR: Failed to create window. Exiting.\n"); glfwTerminate(); exit(EXIT_FAILURE); }

    glfwMakeContextCurrent(g_window);
    glfwSwapInterval(1);    // Vsync - the loop does not spin faster than the display
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) { fprintf(stderr, "ERROR: Failed to load OpenGL. Exiting.\n"); glfwTerminate(); exit(EXIT_FAILURE); }
    glfwSetScrollCallback(g_window, scroll_callback);
    glfwSetMouseButtonCallback(g_window, mouse_button_callback);
    glfwSetCharCallback(g_window, char_callback);
    glfwSetKeyCallback(g_window, key_callback);
    g_inited = 1;

    // GPU objects
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenVertexArrays(1, &g_vao);
    glGenBuffers(1, &g_instances_stream.buffer);
    glGenBuffers(1, &g_draw_items_stream.buffer);
    glGenBuffers(1, &g_clipboxes_stream.buffer);
    init_glyph_pool();
    init_images();

    // Default font loads eagerly, so a bad path fails at startup
    if (!get_or_load_font(ENGINE_DEFAULT_FONT_PATH)) { fprintf(stderr, "ERROR: Failed to load default font. Exiting.\n"); term_main(); exit(EXIT_FAILURE); }

    g_program = load_shaders(ENGINE_VERTEX_SHADER_PATH, ENGINE_FRAGMENT_SHADER_PATH);
    if (!g_program) { fprintf(stderr, "ERROR: Failed to load shaders. Exiting.\n"); term_main(); exit(EXIT_FAILURE); }
    g_loc_resolution_width  = glGetUniformLocation(g_program, "resolution_width");
    g_loc_resolution_height = glGetUniformLocation(g_program, "resolution_height");

    g_cache = arb_create_cache();
    if (!g_cache) { fprintf(stderr, "ERROR: Failed to create UI cache. Exiting.\n"); term_main(); exit(EXIT_FAILURE); }
}

static void frame_main(void) {
    glfwPollEvents();

    // Minimized - wait for events instead of spinning; Typed events are kept for the next frame
    int width, height; glfwGetFramebufferSize(g_window, &width, &height);
    if (width <= 0 || height <= 0) { glfwWaitEvents(); return; }

    // Measured frame time
    static double last_time;
    double now   = glfwGetTime();
    float  delta = last_time > 0.0 ? (float)(now - last_time) : 0.0f;
    last_time    = now;
    if (delta > ENGINE_MAX_DELTA_TIME) delta = ENGINE_MAX_DELTA_TIME;

    // Cursor, scaled to framebuffer pixels (they differ on HiDPI)
    double cursor_x, cursor_y; glfwGetCursorPos(g_window, &cursor_x, &cursor_y);
    int win_w, win_h; glfwGetWindowSize(g_window, &win_w, &win_h);
    if (win_w > 0) cursor_x *= (double)width  / win_w;
    if (win_h > 0) cursor_y *= (double)height / win_h;

    arb_input_state input = {
        .cursor = {
            .left_down               = g_pressed_left  || glfwGetMouseButton(g_window, GLFW_MOUSE_BUTTON_LEFT)  == GLFW_PRESS,
            .right_down              = g_pressed_right || glfwGetMouseButton(g_window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS,
            .position_x              = (int)cursor_x,
            .position_y              = (int)cursor_y,
            .scroll_delta            = g_scroll_y,
            .scroll_delta_horizontal = g_scroll_x,
        },
        .typewriter = {
            .mods         = held_mods(),
            .events_count = g_key_events_count,
            .events       = g_key_events
        }
    };

    // Update UI; On allocation failure last frame is presented again
    arb_requests access;
    if (arb_cache_update(g_cache, main_structure, width, height, input, delta, &access) == arb_status_okay) {
        apply_window_size_limits(&access);
        draw_frame(&access, width, height);
        glfwSwapBuffers(g_window);
    }
    else fprintf(stderr, "WARNING: UI update failed, out of memory\n");

    g_scroll_x = g_scroll_y = 0.0f;
    g_pressed_left = g_pressed_right = 0;
    g_key_events_count = 0;
}

static void term_main(void) {
    if (!g_inited) return;

    // Text handles are host memory - collect free requests before the cache goes
    if (g_cache) {
        arb_requests access;
        arb_cache_free_all_text(g_cache, &access);
        process_text_requests(&access);
        arb_free_cache(g_cache);
        g_cache = NULL;
    }

    glDeleteProgram(g_program);
    glDeleteVertexArrays(1, &g_vao);
    glDeleteBuffers(1, &g_instances_stream.buffer);
    glDeleteBuffers(1, &g_draw_items_stream.buffer);
    glDeleteBuffers(1, &g_clipboxes_stream.buffer);
    shutdown_undo();
    shutdown_glyph_pool();
    shutdown_fonts();
    shutdown_images();
    free(g_instances);  g_instances  = NULL; g_instances_capacity  = 0;
    free(g_draw_items); g_draw_items = NULL; g_draw_items_capacity = 0;
    free(g_clipboxes);  g_clipboxes  = NULL; g_clipboxes_capacity  = 0;

    glfwTerminate();
    g_inited = 0;
}

int main(void) {
    init_main(); init();
    while (!glfwWindowShouldClose(g_window)) { frame(); frame_main(); }
    term(); term_main();
    return 0;
}

// ===========================
// Implementation Building

#define ARBOR_IMPL
#include "arbor/arbor.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "thirdparty/stb_truetype.h"

#define STB_IMAGE_IMPLEMENTATION
#include "thirdparty/stb_image.h"