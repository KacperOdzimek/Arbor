/*
----------------------------------------------------------------
Contents:
This file implements arbor ui system.

----------------------------------------------------------------
Code info:
- arb prefix
- ARBOR_IMPL macro to build
- C11 (MSVC: /std:c11)

----------------------------------------------------------------
Usage: See dedicated documentation
*/

#ifndef ARBOR_H
#define ARBOR_H

// ===========================
// Depedency

#include <stdint.h>
#include <stddef.h>

// ===========================
// Implementation Injections - User define those functions

typedef struct arb_text_data arb_text_data;

// Caret stop - place where a caret may stand, emitted by text layout injection
// Emit a stop at every grapheme boundary of every visual line, including line start and line end (before '\n')
// Sorted by byte, lines top to bottom; Always at least one stop (empty text: byte 0, x 0, y 0)
typedef struct arb_text_stop {
    size_t          byte;       // Byte offset in laid text
    int             x, y;       // Caret top, pixels from text top-left
    int             height;     // Line height pixels
} arb_text_stop;

// Lays out text; Called only when text node is invalidated
// Caret stops are requested only for texts with a selection (out_stops != NULL)
void arb_injection_text_layout(
    const arb_text_data*    text_data,          // Laid text pointer and style
    size_t                  length,             // Peek limit - bytes of text_data->text to lay out, never read past
    int                     width_constrain,    // Given text block width, 0 == unlimited width
    size_t*                 out_count,          // Out count of glyphs
    void**                  out_glyphs,         // Glyphs malloc'ated array, shall be NULL if count == 0
    int*                    out_width,          // Out pixel width of text box
    int*                    out_height,         // Out pixel height of text box
    size_t*                 out_stops_count,    // Out count of caret stops; NULL if not requested
    arb_text_stop**         out_stops           // Caret stops malloc'ated array, see arb_text_stop; NULL if not requested
);

// Clipboard - any data, format is a MIME type: 
// "text/plain;charset=utf-8", "image/png", "application/x-myapp-node", ...
// As for today, Arbor itself uses ARB_CLIPBOARD_TEXT only
#define ARB_CLIPBOARD_TEXT "text/plain;charset=utf-8"

// Puts data on clipboard, data is copied and need not be terminated
// append == 0 replaces clipboard content; append == 1 adds another format of the same content
void arb_injection_clipboard_set(const char* format, const void* data, size_t bytes, int append);

// Clipboard content in MIME format, NULL if not available
// Valid until next clipboard call or arb_cache_update; Text is not guaranteed to be terminated
const void* arb_injection_clipboard_get(const char* format, size_t* bytes);

// Reverts (undo = 1) or reapplies (undo = 0) operation; data is client copy of pushed data, bytes its size
typedef void(arb_undo_func_signature)(size_t bytes, const void* data, char undo);
typedef arb_undo_func_signature* arb_undo_func;

// Pushes operation onto client undo/redo stack; 
// Operations reference their sources; keep them alive while stored
void arb_injection_undo_push(
    arb_undo_func   apply,      // Call with copied data to undo or redo
    const void*     data,       // Payload, valid only during push; Plain bytes - copy to memory of any alignment
    size_t          bytes,      // Payload size
    const void*     source,     // Changed object identity (editor target, slider value); Never dereference
    int             merge       // Same step as previous op - honor only if stack top has same source
);

// ===========================
// Forwards

typedef struct arb_type   arb_type;
typedef struct arb_node   arb_node;
typedef struct arb_cache  arb_cache;

// ===========================
// Layout Length

// Value representing infinte length
// not set to int max, to avoid overflows in implementation
// needs to be increased if you are rendering on a (64+)K screen
#define ARB_INF_LENGTH (64 * 1000)

// Infinitely small flex
// Usefull for spacing that should collapse first
#define ARB_EPS_FLEX (1.0f / 1e9)

// structure representing 1d length
// min  - minimal size element can be rendered with
// max  - maximal size element can be rendered with
// flex - relative grow speed, compared to other elements inside an container (row/column)
// each length object is expected to met:
// min  <= max
// flex >= 0
typedef struct arb_length {
    int   min;  // minimum dimension
    int   max;  // maximum dimension
    float flex; // flex ratio
} arb_length;

// ===========================
// Transformations

typedef struct {float m[3][2];} arb_mat3x2;

static inline arb_mat3x2 arb_mat3x2_identity() {
    return (arb_mat3x2){{
        {1, 0}, {0, 1}, {0, 0}
    }};
}

static inline arb_mat3x2 arb_mat3x2_scale(arb_mat3x2 m, float sx, float sy) {
    m.m[0][0] *= sx; m.m[0][1] *= sy;
    m.m[1][0] *= sx; m.m[1][1] *= sy;
    return m;
}

static inline arb_mat3x2 arb_mat3x2_offset(arb_mat3x2 m, float ox, float oy) {
    m.m[2][0] += ox; m.m[2][1] += oy;
    return m;
}

// ===========================
// Colors

// Basic 32 bit color
typedef struct arb_color {
    unsigned char r, g, b, a;
} arb_color;

// Convert single hex char to value at compile time (for arb hex functions)
#define ARB_HEX_VAL(c) (                            \
    ((c) >= '0' && (c) <= '9') ? ((c)-'0') :        \
    ((c) >= 'a' && (c) <= 'f') ? ((c)-'a'+10) :     \
    ((c) >= 'A' && (c) <= 'F') ? ((c)-'A'+10) : 0   \
)

// Runtime hex to arb_color conversion
// letters case does not matter, '#' prefix is required
// if hex[7] is not '\0', then alpha channel is read, else it is set to FF
// ARB_HEX <- compile time alternative
static inline arb_color arb_hex(const char *hex) {
    arb_color result = {
        (ARB_HEX_VAL(hex[1]) << 4) | ARB_HEX_VAL(hex[2]),
        (ARB_HEX_VAL(hex[3]) << 4) | ARB_HEX_VAL(hex[4]),
        (ARB_HEX_VAL(hex[5]) << 4) | ARB_HEX_VAL(hex[6]),
        0xFF
    };

    if (hex[7] != '\0' && hex[8] != '\0' && hex[9] == '\0')
        result.a = (ARB_HEX_VAL(hex[7]) << 4) | ARB_HEX_VAL(hex[8]);

    return result;
}

// Compile-time arb_color from a "#RRGGBB" or "#RRGGBBAA" string literal.
#define ARB_HEX(s) (arb_color){                                      \
    ((ARB_HEX_VAL((s)[1]) << 4) | ARB_HEX_VAL((s)[2])),              \
    ((ARB_HEX_VAL((s)[3]) << 4) | ARB_HEX_VAL((s)[4])),              \
    ((ARB_HEX_VAL((s)[5]) << 4) | ARB_HEX_VAL((s)[6])),              \
    (sizeof(s) > 8 ? ((ARB_HEX_VAL((s)[7]) << 4) | ARB_HEX_VAL((s)[8])) : 0xFF) \
}

// ===========================
// Input

typedef struct arb_cursor_state {
    int                     left_down,  right_down;
    int                     position_x, position_y;
    float                   scroll_delta;
} arb_cursor_state;

// Keys - printable keys are their uppercase ASCII ('A', '1'), specials below
typedef enum arb_key {
    arb_key_left = 256, arb_key_right, arb_key_up, arb_key_down,
    arb_key_home, arb_key_end, arb_key_backspace, arb_key_delete,
    arb_key_enter, arb_key_tab, arb_key_escape,
} arb_key;

// Modifiers - platform layer maps physical keys to meaning
typedef enum arb_key_mod {
    arb_key_mod_shift    = 1 << 0,
    arb_key_mod_shortcut = 1 << 1,  // Ctrl on Windows/Linux, Cmd on macOS
    arb_key_mod_word     = 1 << 2,  // Ctrl on Windows/Linux, Alt on macOS
} arb_key_mod;

typedef struct arb_key_event {
    uint32_t                key;                // arb_key or uppercase ASCII; 0 for text event
    uint32_t                mods;               // arb_key_mod flags
    const char*             text;               // Text event NULL-terminated utf8, typed characters
} arb_key_event;

typedef struct arb_typewriter_state {
    uint32_t                mods;               // Currently held arb_key_mod flags
    size_t                  events_count;       // Events count
    const arb_key_event*    events;             // Frame key and text events, in order, including key repeats
} arb_typewriter_state;

typedef struct arb_input_state {
    arb_cursor_state        cursor;             // Cursor input
    arb_typewriter_state    typewriter;         // Typewriter input
} arb_input_state;

// ===========================
// Node Layout

typedef struct arb_node_layout_state {
    arb_length  measured_width;     // Desired width  of this node
    arb_length  measured_height;    // Desired height of this node
    int         given_width;        // Received width
    int         given_height;       // Received height
    int         hori_offset;        // Node center horizontal offset from parent center
    int         vert_offset;        // Node center vertical offset from parent center
} arb_node_layout_state;

// ===========================
// Functions Typedefs

typedef struct arb_node_update_func_arguments {
    const arb_cache*                cache;              // Cache, for queries
    const void*                     node_data;          // Node data
    void*                           storage_data;       // Storage data
    int                             resolution_x;       // Resolution width pixels
    int                             resolution_y;       // Resolution height pixels
    float                           delta_time;         // Time in seconds since last frame
    const arb_node_layout_state*    node_state;         // Node layout state for info
    int                             raw_hovered;        // Whether cursor is inside node
    int                             hovered;            // Whether cursor is inside node and no upper node was
    arb_input_state*                mutable;            // State with fields possibly consumed by previous handles
    const arb_input_state*          original;           // Original, untoched state of input
    const arb_input_state*          previous;           // Previous frame original state
} arb_node_update_func_arguments;
typedef void(arb_node_update_func_signature)(const arb_node_update_func_arguments* a);
typedef arb_node_update_func_signature* arb_node_update_func;

typedef struct arb_node_layout_func_arguments {
    const void*                     node_data;          // Node data
    void*                           storage_data;       // Storage data
    int                             resolution_x;       // Resolution width pixels
    int                             resolution_y;       // Resolution height pixels
    float                           delta_time;         // Time in seconds since last frame
    arb_node_layout_state*          node_state;         // Node own state
    size_t                          children_count;     // Node children count
    arb_node_layout_state**         children_states;    // Node children states
} arb_node_layout_func_arguments;
typedef void(arb_node_layout_func_signature)(const arb_node_layout_func_arguments* a);
typedef arb_node_layout_func_signature* arb_node_layout_func;

typedef struct arb_node_transform_func_arguments {
    const void*                     node_data;          // Node data
    void*                           storage_data;       // Storage data
    int                             resolution_x;       // Resolution width pixels
    int                             resolution_y;       // Resolution height pixels
    float                           delta_time;         // Time in seconds since last frame
    arb_mat3x2*                     transform;          // Given transform, can be changed
    const arb_node_layout_state*    layout;             // Node layout state for info
} arb_node_transform_func_arguments;
typedef void(arb_node_transform_func_signature)(const arb_node_transform_func_arguments* a);
typedef arb_node_transform_func_signature* arb_node_transform_func;

// ===========================
// Node Typedefs

typedef struct arb_type {
    // Structure

    // If false, next node in memory will be treated as a single nested child
    // If true, after the node, a sequence of indirect nodes is expected
    // each of them pointing to a container child. See ARB_ELEM helper.
    int array_child;

    // Update Pass

    // First update pass
    // Handles input and logic of nodes
    arb_node_update_func    update;

    // Layout Passes

    // First layout stage
    // Generates desired nodes widths, bottom-up
    // IN:  [children measured width]
    // OUT: [own measured width]
    arb_node_layout_func    width_measure;

    // Second layout stage
    // Generates actuall nodes widths, top-down
    // IN:  [width measurements, own given width]
    // OUT: [children given width]
    arb_node_layout_func    width_distribute;

    // Third layout stage
    // Generates desired nodes widths, bottom-up
    // IN:  [given widths, children measured heights]
    // OUT: [own measured height]
    arb_node_layout_func    height_measure;

    // Fourth layout stage
    // Generates actuall nodes heights, top-down
    // IN:  [given widths, measured heights, own given height]
    // OUT  [children given heights]
    arb_node_layout_func    height_distribute;

    // Fifth layout stage
    // Position nodes on screen, top-down
    // IN:  [all widths and heights]
    // OUT: [node offset from center]
    arb_node_layout_func    position;

    // Rendering Passes

    // First render pass
    // Allow altering children render transforms, top down
    // IN:  [complete layout states, parent render transform]
    // OUT: [own and children render transform]
    arb_node_transform_func transform;
} arb_type;

typedef enum arb_flag {
    arb_flag_none                   = 0,
    arb_flag_variable_data          = 1 << 0,   // This node data = cache variable, see arb_variable_type
    arb_flag_instanced_data         = 1 << 1,   // This node data = instance + offset, prioritized over arb_flag_storaged_data
    arb_flag_storaged_data          = 1 << 2,   // This node data = storage  + offset
    arb_flag_indirected_data        = 1 << 3,   // (After other data flags) This node data = *(node data pointer as double pointer)
    arb_flag_ignore_min_width       = 1 << 4,   // Min width  of this node is set to 0
    arb_flag_ignore_min_height      = 1 << 5,   // Min height of this node is set to 0
    arb_flag_ignore_max_width       = 1 << 6,   // Max width  of this node is set to inf
    arb_flag_ignore_max_height      = 1 << 7,   // Max height of this node is set to inf
    arb_flag_set_max_to_min_width   = 1 << 8,   // Sets max width to min width, after ignore flags
    arb_flag_set_max_to_min_height  = 1 << 9,   // Sets max height to min height, after ignore flags
    arb_flag_clipbox                = 1 << 10,  // Children of this node on render are clipped to this node boundary
    arb_flag_pink_box               = 1 << 11,  // Render pink box in node boundary - for debugging
} arb_flag;

typedef struct arb_node {
    const arb_type* type;   // Node type
    uint32_t        flags;  // arb_flag bitfield
    const void*     data;   // Data pointer; Offset as pointer with offset data flags, read as (size_t)data
} arb_node;

// ===========================
// Predefinied Functions
// Those implement basic box/overlay behavior, used by most nodes

// width = (min = max(children mins), max = max(children max), flex = 1.0f if min != max, else 0)
arb_node_layout_func_signature arb_overlay_width_measure_func;

// children width = parent width, with applied maxes
arb_node_layout_func_signature arb_overlay_width_distribute_func;

// height = (min = max(children mins), max = max(children max), flex = 1.0f if min != max, else 0)
arb_node_layout_func_signature arb_overlay_height_measure_func;

// children height = parent height, with applied maxes
arb_node_layout_func_signature arb_overlay_height_distribute_func;

// centers children inside parent
arb_node_layout_func_signature arb_overlay_position_func;

// Initializes type with arb_overlay functions
#define ARB_TYPE_OVERLAY_INIT \
    .width_measure      = arb_overlay_width_measure_func,       \
    .width_distribute   = arb_overlay_width_distribute_func,    \
    .height_measure     = arb_overlay_height_measure_func,      \
    .height_distribute  = arb_overlay_height_distribute_func

// ===========================
// Architectural Node Types

// Sets instance pointer to own data value
// Data shall be arbitrary pointer (or offset in current instance) to instance structure
// Node identity is [node, instance]; Identity reached twice in a frame is skipped with its subtree
extern const arb_type arb_instance_type;

// Storage type
// Creates an owned storage memory of size uint64(data)
// This storage pointer will be passed to all children functions
// May be used to add mutable state to UI elements (eg. button "pressed" state)
// Storage lives while node is in the tree; Zeroed when node returns after a frame of absence
// State that must survive hiding belongs in client memory (targets)
extern const arb_type arb_storage_type;

// Layout-rebuild gate for the subtree - children layout will only
// be rebuilt if invalidation node was marked with a proper dirty flag
// Nodes appearing, disappearing or changing children count are detected without flag;
// Reordering children that were all present last frame is not - flag the gate
// Data is arb_invalidation_data, single child
extern const arb_type arb_invalidation_type;
typedef enum arb_invalidation_flag {
    arb_invalidation_flag_text              = 63,
    arb_invalidation_flag_width_measure     = 62,
    arb_invalidation_flag_width_distribute  = 60,
    arb_invalidation_flag_height_measure    = 56,
    arb_invalidation_flag_height_distribute = 48,
    arb_invalidation_flag_position          = 32,
    arb_invalidation_flag_none              = 0,
    arb_invalidation_flag_all               = 63,
} arb_invalidation_flag;
typedef struct arb_invalidation_data {
    const arb_invalidation_flag*    flag_always_ptr;        // null-able
    arb_invalidation_flag*          flag_consumable_ptr;    // null-able
} arb_invalidation_data;

// Indirect type
// This type data points to it's single child (may be NULL)
// Can be used with instancing
extern const arb_type arb_indirect_type;

// Variable type
// Usefull for making complex instance trickery; Proceed with caution (or avoid in most cases)
// This node stores it's data to cache-local variable
// Other nodes may pull this pointer as own data pointer with arb_flag_variable_data
// The variable update propagates down-tree only
extern const arb_type arb_variable_type;

// ===========================
// Rendering Node Types

// Adds node depth offset
// Decreasing depth means going 'into' the screen
// Data is arb_depth_data, single childed
extern const arb_type arb_depth_type;
typedef struct arb_depth_data {
    short depth_change;
} arb_depth_data;

// Box render primitive
// Data is arb_box_data, single child
extern const arb_type arb_box_type;
typedef struct arb_box_data {
    arb_color   tint;       // Box color
    const char* image;      // Image name/path, may be NULL
    float       rounding;   // Pixel corner rounding radius
    uint32_t    shader;     // Shader effect index
} arb_box_data;

// Text render primitive
// Data is arb_text_data, single child
extern const arb_type arb_text_type;
typedef struct arb_text_style {
    unsigned int    size;       // Font size
    const char*     font;       // Font name/path
    arb_color       tint;       // Text color modyficator
    uint32_t        shader;     // Shader effect index
} arb_text_style;
// Selection range; anchor == head is a plain caret
typedef struct arb_text_range {
    size_t          anchor;     // Fixed end
    size_t          head;       // Moving end, caret
    int             goal_x;     // Sticky x for vertical moves, -1 if none
} arb_text_range;

// Text selection, drawn over cached text - changing it never invalidates text layout
typedef struct arb_text_selection {
    const arb_text_range*   ranges;         // Sorted, non-overlapping
    size_t                  count;          // Ranges count
    size_t                  offset;         // Ranges position of text[0]; For texts split into segments
    const arb_box_data*     highlight;      // Selected text box; Null-able
    const arb_box_data*     caret;          // Caret box; Null-able
    int                     caret_width;    // Caret pixel width
} arb_text_selection;

typedef struct arb_text_data {
    const arb_text_selection* selection; // Selection; Null-able, only texts with selection can be queried
    const arb_text_style*   style;      // Text style; Must not be NULL
    const char*             text;       // Text pointer
    size_t                  peek;       // Max bytes read from text (stops earlier at '\0'); 0 = unlimited
} arb_text_data;

// Text queries for update functions
// Text is identified by its selection pointer, as rendered last frame
// Positions are in selection ranges space, coordinates in screen pixels

// Caret position nearest to point
size_t arb_text_hit(const arb_cache* cache, const arb_text_selection* selection, int x, int y);

// Caret position `step` caret stops away from pos (0 - pos itself); Out caret rect, Null-able
// Out height is 0 if text was not rendered last frame
size_t arb_text_caret(const arb_cache* cache, const arb_text_selection* selection, size_t pos, int step, int* x, int* y, int* height);

// ===========================
// Layout Node Types

// Layouts children one on another
// The first child is deepest, rendered first
// No data, array children
extern const arb_type arb_overlay_type;

// Padds child inside self
// Data is arb_padding_data, single child
extern const arb_type arb_padding_type;
typedef struct arb_padding_data {
    arb_length left, right, top, bottom;
} arb_padding_data;

// Layouts children in a row, left to right
// Data is arb_row_data, array children
extern const arb_type arb_row_type;
typedef struct arb_row_data {
    float           vertical_align;     // 0 - align top,  0.5 - align center, 1.0 - align bottom, other values also work
    arb_length      spacing;            // spacing between children
} arb_row_data;

// Layouts children in a column, top to down
// Data is arb_column_data, array children
extern const arb_type arb_column_type;
typedef struct arb_column_data {
    float           horizontal_align;   // 0 - align left,  0.5 - align center, 1.0 - align right, other values also work
    arb_length      spacing;            // spacing between children
} arb_column_data;

// During layout, overwrites selected fields with provided values
// Data is arb_sizebox_data, single child
extern const arb_type arb_sizebox_type;
typedef enum arb_sizebox_overwrite_flag {
    arb_sizebox_overwrite_none        = 0,
    arb_sizebox_overwrite_all         = 255,
    arb_sizebox_overwrite_all_width   = 7,
    arb_sizebox_overwrite_all_height  = 56,

    arb_sizebox_overwrite_width_min   = 1 << 0,
    arb_sizebox_overwrite_width_max   = 1 << 1,
    arb_sizebox_overwrite_width_flex  = 1 << 2,

    arb_sizebox_overwrite_height_min  = 1 << 3,
    arb_sizebox_overwrite_height_max  = 1 << 4,
    arb_sizebox_overwrite_height_flex = 1 << 5
} arb_sizebox_overwrite_flag;
typedef struct arb_sizebox_data {
    arb_sizebox_overwrite_flag  flag;
    arb_length                  width;
    arb_length                  height;    
} arb_sizebox_data;

// Align type
// Aligns content in position pass
// Note align is applied inside align node given space
// Therefore align node shall be used with 
// arb_flag_ignore_max_width/height, to gain space to align in
extern const arb_type arb_align_type;
typedef struct arb_align_data {
    float vertical_align;   // 0 - align top,  0.5 - align center, 1.0 - align bottom, other values also work 
    float horizontal_align; // 0 - align left,  0.5 - align center, 1.0 - align right, other values also work
} arb_align_data;

// ===========================
// Input Node Types
// Those can be used to add input, without writing a new node type

// Input handle type
// Sets callback for children cursor input nodes to own data (shall be arb_node_input_func)
extern const arb_type arb_input_handle_type;

// Input input type
// Creates an input box, which will call arb_node_input_func provided by parent handle type
extern const arb_type arb_input_call_type;

// ===========================
// Transform Node Types
// Those can be used to add transforms, without writing a new node type

// Transform handle type
// Sets callback for children transform input nodes to own data (shall be arb_node_transform_func)
extern const arb_type arb_transform_handle_type;

// Cursor input type
// Creates an transform box, which will call arb_node_transform_func provided by parent handle type
extern const arb_type arb_transform_call_type;

// ===========================
// Predefinied Structures

// Instance this with arb_button_data for button structure
// This button tries to fill entire given space (flex = 1, max = inf)
// On events calls callbacks from data if provided
extern const arb_node arb_button_structure[];
typedef void(arb_button_func_signature)(void* payload); 
typedef arb_button_func_signature* arb_button_func;
typedef struct arb_button_style {
    const arb_box_data*         default_style;          // Button style when not touched
    const arb_box_data*         hovered_style;          // Button style when hovered
    const arb_box_data*         pressed_style;          // Button style when pressed
} arb_button_style;
typedef struct arb_button_target {
    arb_button_func             on_clicked;             // On button first pressed button
    arb_button_func             on_released;            // On button release frame
    arb_button_func             on_held;                // Every frame callback, when button pressed
    void*                       payload;                // Pointer passed to arb_button_funcs
} arb_button_target;
typedef struct arb_button_data {
    const arb_button_style*     style;                  // Button style pointer;  Must not be NULL
    const arb_button_target*    target;                 // Button target pointer; Must not be NULL
    const arb_node*             child;                  // Button child, overlay on button
} arb_button_data;

// Instance this with arb_scrollbox_data for vertical scrollbox structure
// This scrollbox will attempt filling entire given space (flex = 1, max = inf)
extern const arb_node arb_vertical_scrollbox_structure[];
// Instance this with arb_scrollbox_data for horizontal scrollbox structure
// This scrollbox will attempt filling entire given space (flex = 1, max = inf)
extern const arb_node arb_horizontal_scrollbox_structure[];
typedef struct arb_scrollbox_style {
    const arb_box_data*             default_style;      // Scrollbox handle style when not touched
    const arb_box_data*             hovered_style;      // Scrollbox handle style when hovered
    const arb_box_data*             pressed_style;      // Scrollbox handle style when pressed
} arb_scrollbox_style;
typedef struct arb_scrollbox_data {
    const arb_scrollbox_style*      style;              // Scrollbox style pointer; Must not be NULL
    const arb_node*                 child;              // Scrollbox scrolled child
} arb_scrollbox_data;

// Instance this with arb_float_slider_data for customizable, scrollable float value fill-slider
// This scrollbox will attempt filling entire given space (flex = 1, max = inf)
extern const arb_node arb_float_slider_structure[];
typedef struct arb_float_slider_style {
    int                             is_vertical;        // If vertical slide vertical, else hortizontal
    int                             is_scroll_disabled; // If true scrolling disabled
    const arb_box_data*             default_style;      // Slider style default
    const arb_box_data*             hovered_style;      // Slider style when hovered
    const arb_box_data*             pressed_style;      // Slider style when pressed
} arb_float_slider_style;
typedef struct arb_float_slider_target {
    float                           min, max;           // Slider range
    float*                          target;             // Slider storage variable
} arb_float_slider_target;
typedef struct arb_float_slider_data {
    const arb_float_slider_style*   style;              // Slider style;  Must not be NULL
    const arb_float_slider_target*  target;             // Slider Target; Must not be NULL
    const arb_node*                 child;              // Slider Child
} arb_float_slider_data;

// Text components
// arb_text_type        - primitive, renders text and arb_text_selection; Base to build components on
// arb_text_view        - static text, not selectable; Static memory
// arb_text_editor      - one selection, linear edits; Static memory
// Planned: advanced view/editor - object context instance (allocating), multiple selections, segmented text

// Instance this with arb_text_view_data for static text
// Text is laid out only when target text pointer or style pointer changes, or target invalid flag is set
extern const arb_node arb_text_view_structure[];
typedef struct arb_text_view_target {
    const char*                 text;               // Displayed 0-terminated text
    arb_invalidation_flag       invalid;            // Consumable; Set to arb_invalidation_flag_text after changing text in place
} arb_text_view_target;
typedef struct arb_text_view_data {
    const arb_text_style*       style;              // Text style; Must not be NULL
    arb_text_view_target*       target;             // Displayed target; Must not be NULL
} arb_text_view_data;

// Instance this with arb_text_editor_data for editable text, eg. file names
// This editor will attempt filling entire given space (flex = 1, max = inf)
// Mouse:    click, drag, shift+click extend, double click word, triple click line
// Keys:     arrows (word mod: words, shortcut: line ends), home/end (shortcut: text ends), shift extends,
//           backspace/delete (word mod: words, shortcut: to line end), enter/tab if multiline,
//           shortcut + A/C/X/V, escape - drop selection
// Undo:     every edit is pushed through arb_injection_undo_push, source = target; Undo/redo keys are handled by client
extern const arb_node arb_text_editor_structure[];
typedef struct arb_text_editor_style {
    const arb_text_style*       text;               // Text style; Must not be NULL
    const arb_box_data*         highlight;          // Selection box; Null-able
    const arb_box_data*         caret;              // Caret box; Null-able
    int                         caret_width;        // Caret width pixels
    int                         multiline;          // If true enter/tab insert, up/down move lines
} arb_text_editor_style;
typedef struct arb_text_editor_target {
    char*                       text;               // Edited 0-terminated text; If growable may start NULL
    size_t                      capacity;           // Text allocation bytes, including terminator
    int                         growable;           // If true text is malloc'ated and arbor reallocs it, else capacity is a limit
    arb_text_range              selection;          // Selection; Kept by editor, placed by undo/redo, may be set by client
    arb_invalidation_flag       invalid;            // Consumable; Set to arb_invalidation_flag_text after changing text in place
} arb_text_editor_target;
typedef struct arb_text_editor_data {
    const arb_text_editor_style* style;             // Style pointer; Must not be NULL
    arb_text_editor_target*     target;             // Edited target; Must not be NULL
} arb_text_editor_data;

// ===========================
// Node Shortcuts

// Shortcut node creation: type, flags, data (pointer, or offset / size integer)
#define ARB_NODE(argtype, argflags, ...) {          \
    .type  = (&argtype),                            \
    .flags = (argflags),                            \
    .data  = (const void*)(__VA_ARGS__)             \
}

// Uniform padding (value, value, flex 0) node
#define ARB_PADD(value) {                           \
    .type  = &arb_padding_type,                     \
    .data  = &(arb_padding_data){                   \
        .top    = {value, value, 0},                \
        .bottom = {value, value, 0},                \
        .left   = {value, value, 0},                \
        .right  = {value, value, 0},                \
    },                                              \
}

// Indirect node shortcut
#define ARB_IDIR(argchild) {                        \
    .type  = &arb_indirect_type,                    \
    .data  = (const void*)(argchild)                \
}

// Instance node shortcut, data
#define ARB_INST(...) {                             \
    .type  = &arb_instance_type,                    \
    .data  = (__VA_ARGS__)                          \
}

// Local indirect to inlined array
#define ARB_ELEM(...) {                             \
    .type  = &arb_indirect_type,                    \
    .data  = (arb_node[]){                          \
        __VA_ARGS__                                 \
    }                                               \
}

// Sentinel value to mark array end
#define ARB_LAST {.type = NULL, .data = NULL}

// ===========================
// Requests

typedef struct arb_text_free_request {
    void*       text_pointer;       // Renderer emitted pointer at text_alloc_request
} arb_text_free_request;

typedef struct arb_text_alloc_request {
    void**      text_pointer_out;   // Storage variable for text handle
    size_t      glyphs_count;       // Text layout injection emitted glyphs count
    void*       glyphs;             // Text layout injection emitted glyphs
} arb_text_alloc_request;

typedef struct arb_clipbox_request {
    arb_mat3x2  transform;          // Clipbox transform
    int         parent;             // Parent clipbox; -1 if none
} arb_clipbox_request;

typedef struct arb_draw_request {
    arb_mat3x2                      transform;      // Drawn box transform
    int                             clip_index;     // Clip index from clipboxes requests, -1 means no clip
    short                           depth_index;    // Depth index
    const arb_node_layout_state*    layout;         // Layout for extra info
    char is_box_not_text;                           // Whether to read union.box or union.text
    union {
        struct {
            arb_box_data    data;                   // Rendered box data
        } box;                                      // Per box data
        struct {
            void**          pointer;                // Text renderer-handle storage variable pointer
            unsigned int    size;                   // Rendered text font size
            const char*     font;                   // Rendered text font name/path
            arb_color       tint;                   // Rendered text color modyficator
            uint32_t        shader;                 // Shader effect index
        } text;                                     // Per text box data
    };
} arb_draw_request;

// ===========================
// Upload Access

typedef struct arb_requests {
    // Resolution UI was layed for
    uint32_t    resolution_x;
    uint32_t    resolution_y;

    // Minimum desired UI
    uint32_t    minimum_x;
    uint32_t    minimum_y;

    // Maximum UI size
    uint32_t    maximum_x;
    uint32_t    maximum_y;

    // Text free requests
    size_t                          text_free_count;
    const arb_text_free_request*    text_free_requests;

    // Text allocation requests
    size_t                          text_alloc_count;
    const arb_text_alloc_request*   text_alloc_requests;

    // Clipboxes requests
    size_t                          clipboxes_count;
    const arb_clipbox_request*      clipboxes_requests;

    // Draws requests
    size_t                          draws_count;
    const arb_draw_request*         draws_requests;
} arb_requests;

// ===========================
// Operation Status

typedef enum arb_status {
    arb_status_okay,
    arb_status_allocation_failed,   // Allocation failed
} arb_status;

// ===========================
// Cache

arb_cache* arb_create_cache();
void arb_free_cache(arb_cache*);

// Function updating UI
// Returns structure allowing access to cache-owned upload/render lists
// The pointers will be valid until arb_cache_update is called again
arb_status arb_cache_update(
    arb_cache*          cache,
    const arb_node*     root,
    int                 resolution_x,
    int                 resolution_y,
    arb_input_state     input_state,
    float               delta_time,
    arb_requests*       out_requests
);

// Can be called before free cache
// To get free text requests, if user
// is willing to clean the glyphs buffer
arb_status arb_cache_free_all_text(
    arb_cache*          cache,
    arb_requests*       out_requests
);

#endif // ARBOR_H

#ifdef ARBOR_IMPL

#include <stdlib.h>
#include <string.h>
#include <setjmp.h>

/* 
    Implementation Notes:
    * last_frame_used values reference; Used to clear hashmap from dead nodes
    0     - empty cell
    1     - imposible value, to force garbage collection on all
    2     - tombstone
    3-255 - rendered at frame of index
    * slot not used in previous frame is revived as new (HASHMAP_SLOT_REVIVE),
        so cache state is reseted every time node disappers from the tree
*/

#define LAST_FRAME_USED_EMPTY      0
#define LAST_FRAME_USED_IMPOSIBLE  1
#define LAST_FRAME_USED_TOMBSTONE  2
#define LAST_FRAME_USED_FIRST      3

// ===========================
// Math helpers

static inline int min_int(int a, int b) { return a < b ? a : b; }
static inline int max_int(int a, int b) { return a < b ? b : a; }

static inline int limit_length(int length, arb_length limits) {
    if (length > limits.max) length = limits.max;
    if (length < limits.min) length = limits.min;
    return length;
}

static inline int limit_length_gain(int current, arb_length limit, int proposed) {
    if (current + proposed < limit.min) return limit.min - current;
    if (current + proposed > limit.max) return limit.max - current;
    return proposed;
}

static inline int is_point_in_transformed_box(arb_mat3x2 t, float px, float py) {
    float a = t.m[0][0]; float c = t.m[0][1];
    float b = t.m[1][0]; float d = t.m[1][1];

    float x = px - t.m[2][0];
    float y = py - t.m[2][1];

    float det = a * d - b * c;
    if (det == 0.0f) return 0;

    float inv_det = 1.0f / det;
    float local_x = (d * x - b * y) * inv_det;
    float local_y = (-c * x + a * y) * inv_det;

    return (local_x >= -1.0f && local_x <= 1.0f && local_y >= -1.0f && local_y <= 1.0f);
}

// ===========================
// Stable sort helper

// Currently implemeted as mergesort
static void stable_sort(void* base, size_t nmemb, size_t size, int (*compar)(const void*, const void*)) {
    if (nmemb < 2) return;

    char *arr = (char*)base;
    char *tmp = malloc(nmemb * size);
    if (!tmp) return;

    for (size_t width = 1; width < nmemb; width *= 2) {
        for (size_t i = 0; i < nmemb; i += 2 * width) {
            size_t l = i;
            size_t m = i + width < nmemb ? i + width : nmemb;
            size_t r = i + 2 * width < nmemb ? i + 2 * width : nmemb;
            size_t p = l, q = m, k = i;

            while (p < m && q < r) {
                if (compar(arr + p * size, arr + q * size) <= 0) memcpy(tmp + k++ * size, arr + p++ * size, size);
                else memcpy(tmp + k++ * size, arr + q++ * size, size);
            }

            while (p < m) memcpy(tmp + k++ * size, arr + p++ * size, size);
            while (q < r) memcpy(tmp + k++ * size, arr + q++ * size, size);
        }

        memcpy(arr, tmp, nmemb * size);
    }

    free(tmp);
    return;
}

// ===========================
// Invalidation Bits

typedef enum invalidation_flag_bit {
    invalidation_flag_bit_text              = 1,
    invalidation_flag_bit_width_measure     = 2,
    invalidation_flag_bit_width_distribute  = 4,
    invalidation_flag_bit_height_measure    = 8,
    invalidation_flag_bit_height_distribute = 16,
    invalidation_flag_bit_position          = 32,
    invalidation_flag_bit_reported          = 64,   // Parent saw node measure
} invalidation_flag_bit;
typedef unsigned char invalidation_mask;

// ===========================
// Cache Object

typedef enum emergency_jump_flag {
    emergency_jump_flag_grow_occured = 1,
    emergency_jump_flag_allocation_failure 
} emergency_jump_flag;

typedef struct node_stable_index {
    const arb_node*         node;
    const void*             instance;
} node_stable_index;

typedef struct cache_slot {
    node_stable_index       key;
    unsigned char           last_frame_used;
    invalidation_mask       clean;              // Passes not requiring rerun; 0 on new slot
    size_t                  flatten_index;      // Position in current flatten tree; Detects identity reached twice
    size_t                  value_child_count;
    arb_node_layout_state   value_state;
} cache_slot;

typedef struct text_cache_slot {
    node_stable_index       key;
    unsigned char           last_frame_used;
    unsigned char           last_frame_rebuild;
    int                     text_width;
    int                     text_height;
    void*                   allocation;
    arb_text_stop*          stops;              // Heap, stable across hashmap grows; Only for selectable texts
    size_t                  stops_count;
} text_cache_slot;

typedef struct storage_cache_slot {
    node_stable_index       key;
    unsigned char           last_frame_used;
    uint64_t                bytes;
    void*                   allocation;
} storage_cache_slot;

typedef struct text_query {
    const arb_text_selection*   selection;  // Identity
    const arb_text_stop*        stops;      // Text cache owned, valid until next text pass
    size_t                      stops_count;
    float                       x, y;       // Text top-left, screen pixels
} text_query;

typedef struct input_box {
    node_stable_index       owner;
    arb_node_update_func    handle;
    cache_slot*             slot;
    const void*             variable;
    storage_cache_slot*     storage;
    int                     clip_index;
    short                   depth_index;
    arb_mat3x2              box_transform;
} input_box;

struct arb_cache {
    // Passes constants
    int                     resolution_x;
    int                     resolution_y;
    unsigned char           frame_index;
    unsigned char           prev_frame_index;

    // Emergency jump to update function
    // Return with emergency_jump_flag flag
    // respective to error class
    jmp_buf                 emergency;

    // Nodes cache hashmap
    size_t                  cache_capacity;
    size_t                  cache_fill;
    cache_slot*             cache_slots;

    // Text cache hashmap
    size_t                  text_cache_capacity;
    size_t                  text_cache_fill;
    text_cache_slot*        text_cache_slots;

    // Storage cache hashmap
    size_t                  storage_cache_capacity;
    size_t                  storage_cache_fill;
    storage_cache_slot*     storage_cache_slots;
    
    // Input boxes dynamic array
    size_t                  input_boxes_capacity;
    size_t                  input_boxes_count;
    input_box*              input_boxes;

    // Text free requests dynamic array
    size_t                  text_free_requests_capacity;
    size_t                  text_free_requests_count;
    arb_text_free_request*  text_free_requests;

    // Text allocs requests dynamic array
    size_t                  text_alloc_requests_capacity;
    size_t                  text_alloc_requests_count;
    arb_text_alloc_request* text_alloc_requests;

    // Draw requests dynamic array
    size_t                  draw_requests_capacity;
    size_t                  draw_requests_count;
    arb_draw_request*       draw_requests;

    // Rendered selectable texts, for update pass queries
    size_t                  text_queries_capacity;
    size_t                  text_queries_count;
    struct text_query*      text_queries;

    // Clipbox requests dynamic array
    size_t                  clipbox_requests_capacity;
    size_t                  clipbox_requests_count;
    arb_clipbox_request*    clipbox_requests;

    // Flatten tree - dfs preorder
    // SoA design; Each array elements capacity >= flatten_tree_capacity; 
    // flatten_tree_capacity is min of all
    size_t                  flatten_tree_capacity;
    size_t                  flatten_tree_count;
    cache_slot**            flatten_tree_slots;
    storage_cache_slot**    flatten_tree_storages;
    const void**            flatten_tree_variables;
    size_t*                 flatten_tree_subtrees;

    // Arena - working stack of passes, any type
    // Grow causes emergency jump, as hashmaps do
    size_t                  arena_capacity;
    size_t                  arena_size;
    char*                   arena;

    // Previous frame cursor state
    arb_input_state         previous_frame_input_state;
};

arb_cache* arb_create_cache() {
    arb_cache* cache = calloc(1, sizeof(arb_cache));
    if (cache) cache->frame_index = LAST_FRAME_USED_FIRST;
    return cache;
}

static void free_cached_text_alloc_requests(arb_cache* cache);
static void text_cache_hashmap_garbage_collect(arb_cache* cache);
static void storage_cache_hashmap_garbage_collect(arb_cache* cache);
static void flatten_tree_cache_free(arb_cache* cache);
void arb_free_cache(arb_cache* cache) {
    if (!cache) return;

    // Free all cached texts and storage by using impossible value
    cache->frame_index = LAST_FRAME_USED_IMPOSIBLE;
    text_cache_hashmap_garbage_collect(cache);
    storage_cache_hashmap_garbage_collect(cache);

    // Free all cached textes
    free_cached_text_alloc_requests(cache);

    free(cache->cache_slots);
    free(cache->text_cache_slots);
    free(cache->storage_cache_slots);
    free(cache->text_free_requests);
    free(cache->text_alloc_requests);
    free(cache->clipbox_requests);
    free(cache->draw_requests);
    free(cache->input_boxes);
    free(cache->text_queries);
    flatten_tree_cache_free(cache);
    free(cache->arena);
    free(cache);
}

// ===========================
// Cache Hashmaps

static uint64_t hash_ptr(const void* p) {
    uint64_t x = (uint64_t)(uintptr_t)p;
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27; x *= 0x94d049bb133111ebULL;
    return (x ^ (x >> 31));
}

static size_t hash_key(node_stable_index key) {
    uint64_t h1 = hash_ptr(key.node);
    uint64_t h2 = hash_ptr(key.instance);
    return (size_t)(h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2)));
}

// Definies three functions:
// void       PREFIX##_hashmap_grow             (arb_cache* cache);
// SLOT_TYPE* PREFIX##_hashmap_get              (arb_cache* cache, node_stable_index key)
// void       PREFIX##_hashmap_garbage_collect  (arb_cache* cache) 
// Define HASHMAP_SLOT_DESTRUCTOR(slot ptr) to set garbage collector slot free method
// Define HASHMAP_SLOT_REVIVE(slot ptr) to reset slot found after a frame of absence
#define DEFINE_HASHMAP_FUNCS(PREFIX, SLOT_TYPE, SLOTS_FIELD, CAP_FIELD, FILL_FIELD) \
\
static SLOT_TYPE* PREFIX##_hashmap_get                                          \
(arb_cache* cache, node_stable_index key);                                      \
\
static void PREFIX##_hashmap_grow(arb_cache* cache) {                           \
    size_t old_cap = cache->CAP_FIELD;                                          \
    SLOT_TYPE* old_slots = cache->SLOTS_FIELD;                                  \
\
    size_t new_cap = old_cap ? old_cap * 2 : 64;                                \
\
    void* new_alloc = calloc(new_cap, sizeof(*cache->SLOTS_FIELD));             \
    if (!new_alloc) longjmp(                                                    \
        cache->emergency, emergency_jump_flag_allocation_failure                \
    );                                                                          \
    cache->SLOTS_FIELD = new_alloc;                                             \
    cache->CAP_FIELD   = new_cap;                                               \
    cache->FILL_FIELD  = 0;                                                     \
\
    for (size_t i = 0; i < old_cap; ++i) {                                      \
        unsigned char time = old_slots[i].last_frame_used;                      \
        if (time == LAST_FRAME_USED_EMPTY ||                                    \
            time == LAST_FRAME_USED_TOMBSTONE) continue;                        \
        SLOT_TYPE* dst = PREFIX##_hashmap_get(cache, old_slots[i].key);         \
        *dst = old_slots[i];                                                    \
    }                                                                           \
\
    free(old_slots);                                                            \
    longjmp(cache->emergency, emergency_jump_flag_grow_occured);                \
}                                                                               \
\
static SLOT_TYPE* PREFIX##_hashmap_get(                                         \
    arb_cache* cache, node_stable_index key                                     \
) {                                                                             \
    if (!cache->CAP_FIELD) PREFIX##_hashmap_grow(cache);                        \
\
    size_t mask = cache->CAP_FIELD - 1;                                         \
    size_t idx  = hash_key(key) & mask;                                         \
\
    for (SLOT_TYPE* tombstone = NULL;;) {                                       \
        SLOT_TYPE* slot = &cache->SLOTS_FIELD[idx];                             \
        unsigned char time = slot->last_frame_used;                             \
\
        if (time == LAST_FRAME_USED_EMPTY) {                                    \
            if (tombstone) slot = tombstone;                                    \
            else if ((cache->FILL_FIELD + 1) * 10 >= cache->CAP_FIELD * 7)      \
                PREFIX##_hashmap_grow(cache);   /* Grow only on insertion */    \
            else cache->FILL_FIELD++;                                           \
            *slot = (SLOT_TYPE){.key = key};                                    \
            slot->last_frame_used = cache->frame_index;                         \
            return slot;                                                        \
        }                                                                       \
\
        if (time == LAST_FRAME_USED_TOMBSTONE) {                                \
            if (!tombstone) tombstone = slot;                                   \
        }                                                                       \
        else if (                                                               \
            slot->key.node == key.node && slot->key.instance == key.instance    \
        ) {                                                                     \
            if (time != cache->frame_index && time != cache->prev_frame_index)  \
                HASHMAP_SLOT_REVIVE(slot);  /* Absent last frame - as new */    \
            slot->last_frame_used = cache->frame_index; return slot;            \
        }                                                                       \
\
        idx = (idx + 1) & mask;                                                 \
    }                                                                           \
}                                                                               \
\
static void PREFIX##_hashmap_garbage_collect(arb_cache* cache) {                \
    for (size_t i = 0; i < cache->CAP_FIELD; i++) {                             \
        SLOT_TYPE*     slot = &cache->SLOTS_FIELD[i];                           \
        unsigned char* time = &slot->last_frame_used;                           \
        if (*time &&                                                            \
            *time != LAST_FRAME_USED_TOMBSTONE    &&                            \
            *time != cache->frame_index                                         \
        ) {                                                                     \
            HASHMAP_SLOT_DESTRUCTOR(slot);                                      \
            *time = LAST_FRAME_USED_TOMBSTONE;                                  \
        }                                                                       \
    }                                                                           \
}

// Cache slots hashmap; Revived slot keeps values, but all passes rerun
#define HASHMAP_SLOT_DESTRUCTOR(slot_ptr)
#define HASHMAP_SLOT_REVIVE(slot_ptr) { slot_ptr->clean = 0; }
DEFINE_HASHMAP_FUNCS(cache, cache_slot, cache_slots, cache_capacity, cache_fill); 
#undef HASHMAP_SLOT_DESTRUCTOR
#undef HASHMAP_SLOT_REVIVE

// Text cache slots hashmaps
static int text_free_request_cache_push(arb_cache*, arb_text_free_request);
#define HASHMAP_SLOT_DESTRUCTOR(slot_ptr) { /* Request client to free allocation, free own stops */                     \
    if (slot_ptr->allocation) text_free_request_cache_push(cache, (arb_text_free_request){.text_pointer = slot_ptr->allocation}); \
    free(slot_ptr->stops); slot_ptr->stops = NULL; slot_ptr->stops_count = 0;                                     \
}

// Revived text is rebuilt; Old allocation is freed by create_text_request
#define HASHMAP_SLOT_REVIVE(slot_ptr) { slot_ptr->last_frame_rebuild = 0; }

DEFINE_HASHMAP_FUNCS(text_cache, text_cache_slot, text_cache_slots, text_cache_capacity, text_cache_fill);
#undef HASHMAP_SLOT_DESTRUCTOR
#undef HASHMAP_SLOT_REVIVE

// Storage cache slots hashmap; Revived storage is zeroed, it may hold pointers copied in a past frame
#define HASHMAP_SLOT_DESTRUCTOR(slot_ptr) \
    { free(slot_ptr->allocation); }
#define HASHMAP_SLOT_REVIVE(slot_ptr) \
    { if (slot_ptr->allocation) memset(slot_ptr->allocation, 0, slot_ptr->bytes); }

DEFINE_HASHMAP_FUNCS(storage_cache, storage_cache_slot, storage_cache_slots, storage_cache_capacity, storage_cache_fill);
#undef HASHMAP_SLOT_DESTRUCTOR
#undef HASHMAP_SLOT_REVIVE

// ===========================
// Cache dynamic arrays

// Definies one function:
// void PREFIX##_cache_push (arb_cache* cache, ELEMENT_TYPE element);
#define DEFINE_DYNAMIC_ARRAY_FUNCS(PREFIX, ELEMENT_TYPE, ARRAY_FIELD, CAP_FIELD, CNT_FIELD)     \
static int PREFIX##_cache_push(arb_cache* cache, ELEMENT_TYPE element) {                        \
    if (cache->CNT_FIELD + 1 > cache->CAP_FIELD) {                                              \
        size_t          new_cap = cache->CAP_FIELD ? cache->CAP_FIELD * 2 : 64;                 \
        ELEMENT_TYPE*   new_arr = realloc(cache->ARRAY_FIELD, new_cap * sizeof(ELEMENT_TYPE));  \
        if (!new_arr)   return - 1;                                                             \
\
        cache->ARRAY_FIELD  = new_arr;                                                          \
        cache->CAP_FIELD    = new_cap;                                                          \
    }                                                                                           \
\
    cache->ARRAY_FIELD[cache->CNT_FIELD] = element;                                             \
    return (int)cache->CNT_FIELD++;                                                             \
}

DEFINE_DYNAMIC_ARRAY_FUNCS(
    text_free_request, arb_text_free_request, text_free_requests, text_free_requests_capacity, text_free_requests_count
);

DEFINE_DYNAMIC_ARRAY_FUNCS(
    text_alloc_request, arb_text_alloc_request, text_alloc_requests, text_alloc_requests_capacity, text_alloc_requests_count
);

DEFINE_DYNAMIC_ARRAY_FUNCS(
    draw_request, arb_draw_request, draw_requests, draw_requests_capacity, draw_requests_count
);

DEFINE_DYNAMIC_ARRAY_FUNCS(
    clipbox_request, arb_clipbox_request, clipbox_requests, clipbox_requests_capacity, clipbox_requests_count
);

DEFINE_DYNAMIC_ARRAY_FUNCS(
    input_box, input_box, input_boxes, input_boxes_capacity, input_boxes_count
);

DEFINE_DYNAMIC_ARRAY_FUNCS(
    text_query, text_query, text_queries, text_queries_capacity, text_queries_count
);

static inline void free_cached_text_alloc_requests(arb_cache* cache) {
    for (size_t i = 0; i < cache->text_alloc_requests_count; i++) {
        free(cache->text_alloc_requests[i].glyphs);
    }
    cache->text_alloc_requests_count = 0;
}
// ===========================
// Cache arena

#define ARENA_ALIGN(bytes) (((bytes) + _Alignof(max_align_t) - 1) & ~(_Alignof(max_align_t) - 1))

// Always emergency jumps
static void arena_grow(arb_cache* cache, size_t bytes) {
    size_t new_cap = cache->arena_capacity ? cache->arena_capacity : 64;
    while (new_cap < bytes) new_cap *= 2;

    char* new_arena = realloc(cache->arena, new_cap);
    if (!new_arena) longjmp(cache->emergency, emergency_jump_flag_allocation_failure);

    cache->arena          = new_arena;
    cache->arena_capacity = new_cap;
    longjmp(cache->emergency, emergency_jump_flag_grow_occured);
}

// Definies two functions:
// ELEMENT_TYPE* PREFIX##_arena_push (arb_cache* cache, size_t count);
// ELEMENT_TYPE* PREFIX##_arena_pop  (arb_cache* cache, size_t count);
// Push may cause emergency jump; Pop returns popped elements, valid until next push
#define DEFINE_ARENA_FUNCS(PREFIX, ELEMENT_TYPE)                                                \
static ELEMENT_TYPE* PREFIX##_arena_push(arb_cache* cache, size_t count) {                      \
    size_t bytes = ARENA_ALIGN(count * sizeof(ELEMENT_TYPE));                                   \
    if (cache->arena_size + bytes > cache->arena_capacity) arena_grow(cache, cache->arena_size + bytes); \
    cache->arena_size += bytes;                                                                 \
    return (ELEMENT_TYPE*)(cache->arena + cache->arena_size - bytes);                           \
}                                                                                               \
static ELEMENT_TYPE* PREFIX##_arena_pop(arb_cache* cache, size_t count) {                       \
    cache->arena_size -= ARENA_ALIGN(count * sizeof(ELEMENT_TYPE));                             \
    return (ELEMENT_TYPE*)(cache->arena + cache->arena_size);                                   \
}

// ===========================
// Cache flatten tree

static void flatten_tree_cache_free(arb_cache* cache) {
    free(cache->flatten_tree_variables);    cache->flatten_tree_variables = NULL;
    free(cache->flatten_tree_slots);        cache->flatten_tree_slots = NULL;
    free(cache->flatten_tree_storages);     cache->flatten_tree_storages = NULL;
    free(cache->flatten_tree_subtrees);     cache->flatten_tree_subtrees = NULL;
    cache->flatten_tree_capacity = 0;       cache->flatten_tree_count = 0;
}

static void flatten_tree_cache_clear(arb_cache* cache) {
    cache->flatten_tree_count = 0;
}

// Subtree is set when node subtree is closed
static void flatten_tree_cache_push(
    arb_cache*              cache,
    cache_slot*             slot,
    storage_cache_slot*     storage,
    const void*             variable
) {
    if (cache->flatten_tree_count >= cache->flatten_tree_capacity) {
        size_t new_cap = cache->flatten_tree_capacity ? cache->flatten_tree_capacity * 2 : 64;

        #define ARRAY_REALLOC(ARRAY) do {                       \
            void* new_ptr = realloc(                            \
                cache->flatten_tree_##ARRAY,                    \
                new_cap * sizeof(*cache->flatten_tree_##ARRAY)  \
            );                                                  \
            if (!new_ptr) longjmp(cache->emergency, emergency_jump_flag_allocation_failure); \
            cache->flatten_tree_##ARRAY = new_ptr;  \
        } while (0)
        ARRAY_REALLOC(variables);
        ARRAY_REALLOC(slots);
        ARRAY_REALLOC(storages);
        ARRAY_REALLOC(subtrees);
        #undef ARRAY_REALLOC

        cache->flatten_tree_capacity = new_cap;
    }

    size_t index = cache->flatten_tree_count;
    cache->flatten_tree_variables[index]= variable;
    cache->flatten_tree_slots[index]    = slot;
    cache->flatten_tree_storages[index] = storage;
    cache->flatten_tree_count++;
}

// ===========================
// Node fields reads

static void* safe_storage_slot_get_allocation(storage_cache_slot* slot);

static inline const void* get_node_data(
    const arb_node* node, const char* instance, const void* variable, storage_cache_slot* storage
) {
    // 1) Dispatch data by source; Offset into missing source is NULL
    const char* base   = NULL;
    size_t      offset = (size_t)node->data;
    if      (node->flags & arb_flag_variable_data)  base = variable;
    else if (node->flags & arb_flag_instanced_data) base = instance;
    else if (node->flags & arb_flag_storaged_data)  base = safe_storage_slot_get_allocation(storage);
    else                                            { base = node->data; offset = 0; }
    const void* data = base ? base + offset : NULL;

    // 2) If indirected, walk one more pointer
    if (node->flags & arb_flag_indirected_data && data) data = *((void**)data); 

    return data;
}

static inline const arb_node* get_node_child(
    const arb_node* node, const char* instance, const void* variable, storage_cache_slot* storage
) {
    if (node->type == &arb_indirect_type) { // If indirect child is pointed by data
        return get_node_data(node, instance, variable, storage);
    }

    // By default next child is next in memory
    const arb_node* next = (node + 1);
    if (next->type == NULL) return NULL;
    return next;
}

// ===========================
// Storage Queries

// Gets slot, always inserts, as storage must always exist for node
// May cause emergency jump
static inline storage_cache_slot* storage_cache_hashmap_get_with_alloc(
    arb_cache* cache, node_stable_index index, const void* variable, storage_cache_slot* storage
) {
    storage_cache_slot* slot = storage_cache_hashmap_get(cache, index);
    uint64_t bytes = (uint64_t)(uintptr_t)(get_node_data(index.node, index.instance, variable, storage));
    if (slot->bytes != bytes) {
        // 0 bytes realloc case
        if (bytes == 0) {
            free(slot->allocation); 
            slot->allocation = 0;
            slot->bytes = 0;
            return slot;
        }

        // shrink or grow case
        void* new_alloc = realloc(slot->allocation, bytes);
        if (!new_alloc) longjmp(cache->emergency, emergency_jump_flag_allocation_failure);

        // 0-initialize new space if grown
        if (bytes > slot->bytes) {
            memset((char*)new_alloc + slot->bytes, 0, bytes - slot->bytes);
        }

        slot->allocation = new_alloc;
        slot->bytes = bytes;
    }
    return slot;
}

static void* safe_storage_slot_get_allocation(storage_cache_slot* slot) {
    if (slot == NULL) return NULL; return slot->allocation;
}

// ===========================
// Text layout generation

static void create_text_request(arb_cache* cache, text_cache_slot* slot, const arb_text_data* tdata) {
    // The text was alredy rebuilt in this frame; Discard to avoid dumb work and memory leak
    // (may happen when same [node, instance] pair is used multiple times in single frame)
    if (slot->last_frame_rebuild == cache->frame_index) return;
    slot->last_frame_rebuild = cache->frame_index;

    if (slot->allocation) { // Request client to free outdated allocation
        text_free_request_cache_push(cache, (arb_text_free_request){.text_pointer = slot->allocation});
    }

    arb_text_alloc_request alloc_req = {0};
    alloc_req.text_pointer_out = &slot->allocation;

    // Peek limit; Stops at terminator
    size_t length;
    if (tdata->peek) { const char* end = memchr(tdata->text, 0, tdata->peek); length = end ? (size_t)(end - tdata->text) : tdata->peek; }
    else length = strlen(tdata->text);

    // Caret stops only for selectable texts - static long texts pay nothing
    int selectable = tdata->selection != NULL;
    free(slot->stops); slot->stops = NULL; slot->stops_count = 0;

    arb_injection_text_layout(
        tdata, length, 0, &alloc_req.glyphs_count, &alloc_req.glyphs, &slot->text_width, &slot->text_height,
        selectable ? &slot->stops_count : NULL, selectable ? &slot->stops : NULL
    );
    if (!slot->stops) slot->stops_count = 0;

    if (alloc_req.glyphs_count && alloc_req.glyphs) {
        if (text_alloc_request_cache_push(cache, alloc_req) != -1) return;
        free(alloc_req.glyphs);
        slot->allocation = NULL; // Old handle was queued for free, do not draw it
    }
    else {
        slot->text_width = 0; slot->text_height = 0;
        slot->allocation = NULL; // Free is pushed, there will be no overwrite by allocation
    }
}

// ===========================
// Update Pass

static void update_pass(
    arb_cache*      cache, 
    arb_input_state input_state, 
    float           delta_time
) {
    // Find out normalized cursor position
    float norm_cursor_x = -1.0f + 2.0f * ((float)input_state.cursor.position_x / cache->resolution_x);
    float norm_cursor_y =  1.0f - 2.0f * ((float)input_state.cursor.position_y / cache->resolution_y);

    // Construct input states
    arb_input_state changable_state = input_state;
    arb_node_update_func_arguments args = {
        .resolution_x   = cache->resolution_x,
        .resolution_y   = cache->resolution_y,
        .cache          = cache,
        .mutable        = &changable_state,
        .original       = &input_state,
        .previous       = &cache->previous_frame_input_state,
        .delta_time     = delta_time
    };

    // Do input callbacks, walking from topmost to deepest
    int ever_was_inside = 0; if (cache->input_boxes_count) for (size_t i = cache->input_boxes_count - 1; ; i--) {
        input_box* ibox = &cache->input_boxes[i];

        int cursor_inside  = is_point_in_transformed_box(ibox->box_transform, norm_cursor_x, norm_cursor_y);
        int clipbox_index = ibox->clip_index; while (clipbox_index != -1) {
            arb_clipbox_request req = cache->clipbox_requests[clipbox_index];
            cursor_inside &= is_point_in_transformed_box(req.transform, norm_cursor_x, norm_cursor_y);
            if (!cursor_inside) break;
            clipbox_index = req.parent;
        }

        args.node_data = get_node_data(
            ibox->owner.node, 
            ibox->owner.instance, 
            ibox->variable, 
            ibox->storage
        );

        args.storage_data = safe_storage_slot_get_allocation(ibox->storage);
        args.node_state   = &ibox->slot->value_state;
        args.hovered     = cursor_inside && !ever_was_inside;
        args.raw_hovered = cursor_inside;

        if (ibox->handle) ibox->handle(&args);
        ever_was_inside |= cursor_inside;
        if (i == 0) break; // break loop at last element
    }

    // Current state in now previous input state; Events are frame-only, do not keep dangling pointer
    cache->previous_frame_input_state = input_state;
    cache->previous_frame_input_state.typewriter.events       = NULL;
    cache->previous_frame_input_state.typewriter.events_count = 0;
}

// ===========================
// Flatten Pass
// Builds dfs preorder flatten tree; Only pass inserting into hashmaps
// Dirtiness is kept in slots clean masks, so redo after emergency jump is safe

typedef struct flatten_frame {
    const arb_node*         node;       // Next sibling to visit
    const void*             instance;   // Instance at node
    const void*             variable;   // Variable at node
    storage_cache_slot*     storage;    // Storage  at node
    size_t                  parent;     // Siblings parent index
    size_t                  count;      // Siblings visited
    invalidation_mask       scope;      // Passes allowed by closest invalidation gate
} flatten_frame;
DEFINE_ARENA_FUNCS(flatten_frame, flatten_frame)

#define FLATTEN_NO_PARENT ((size_t)-1)

static void flatten_pass(
    arb_cache*          cache,
    const arb_node*     root,
    invalidation_mask   forced
) {
    flatten_tree_cache_clear(cache);
    *flatten_frame_arena_push(cache, 1) = (flatten_frame){
        .node = root, .parent = FLATTEN_NO_PARENT, .scope = arb_invalidation_flag_all
    };

    while (cache->arena_size) {
        flatten_frame f = *flatten_frame_arena_pop(cache, 1);

        // Siblings end, close parent subtree
        int array = f.parent != FLATTEN_NO_PARENT && cache->flatten_tree_slots[f.parent]->key.node->type->array_child;
        if (!f.node || (array ? f.node->type != &arb_indirect_type : f.count || !f.node->type)) {
            if (f.parent == FLATTEN_NO_PARENT) continue;
            cache_slot* parent = cache->flatten_tree_slots[f.parent];
            if (parent->value_child_count != f.count) parent->clean = 0;   // Structure changed
            parent->value_child_count = f.count;
            cache->flatten_tree_subtrees[f.parent] = cache->flatten_tree_count - f.parent;
            continue;
        }

        // Identity reached twice in frame is skipped with its subtree; Skipped single child still ends siblings
        const arb_node* node         = f.node++;
        cache_slot*     slot         = cache_hashmap_get(cache, (node_stable_index){node, f.instance});
        int             is_duplicate = slot->flatten_index < cache->flatten_tree_count
            && cache->flatten_tree_slots[slot->flatten_index] == slot;
        if (is_duplicate && !array) f.node = NULL;

        // Continue siblings after node subtree
        f.count += !is_duplicate;
        *flatten_frame_arena_push(cache, 1) = f;
        if (is_duplicate) continue;

        // Visit node
        size_t index = slot->flatten_index = cache->flatten_tree_count;
        flatten_tree_cache_push(cache, slot, f.storage, f.variable);
        slot->clean &= ~(f.scope | forced);

        // Children context
        const void*   data  = get_node_data(node, f.instance, f.variable, f.storage);
        flatten_frame child = {
            get_node_child(node, f.instance, f.variable, f.storage), f.instance, f.variable, f.storage, index, 0, f.scope
        };
        if      (node->type == &arb_instance_type) child.instance = data;
        else if (node->type == &arb_variable_type) child.variable = data;
        else if (node->type == &arb_storage_type)  child.storage  = storage_cache_hashmap_get_with_alloc(cache, slot->key, f.variable, f.storage);
        else if (node->type == &arb_invalidation_type) {
            const arb_invalidation_data* inv = data; child.scope = 0;
            if (inv && inv->flag_always_ptr)     child.scope |= *inv->flag_always_ptr;
            if (inv && inv->flag_consumable_ptr) child.scope |= *inv->flag_consumable_ptr;
            child.scope &= arb_invalidation_flag_all;
        }
        else if (node->type == &arb_text_type && !text_cache_hashmap_get(cache, slot->key)->last_frame_rebuild) {
            slot->clean = 0; // Never built
        }
        *flatten_frame_arena_push(cache, 1) = child;
    }
}

static inline const void* flatten_tree_data(arb_cache* cache, size_t i) {
    const cache_slot* slot = cache->flatten_tree_slots[i];
    return get_node_data(slot->key.node, slot->key.instance, cache->flatten_tree_variables[i], cache->flatten_tree_storages[i]);
}

// ===========================
// Layout Passes
// Linear walks over preorder: bottom-up backward, top-down forward
// Children of i: c = i + 1, stepping by subtree, until i + subtree

DEFINE_ARENA_FUNCS(layout_state, arb_node_layout_state*)
DEFINE_ARENA_FUNCS(int, int)

static void layout_call(arb_cache* cache, size_t i, arb_node_layout_func func, float delta_time) {
    if (!func) return;
    cache_slot*             slot     = cache->flatten_tree_slots[i];
    const size_t*           subtrees = cache->flatten_tree_subtrees;
    arb_node_layout_state** children = layout_state_arena_push(cache, slot->value_child_count);

    arb_node_layout_state** child = children;
    for (size_t c = i + 1; c < i + subtrees[i]; c += subtrees[c]) *child++ = &cache->flatten_tree_slots[c]->value_state;

    func(&(arb_node_layout_func_arguments){
        .node_data          = flatten_tree_data(cache, i),
        .storage_data       = safe_storage_slot_get_allocation(cache->flatten_tree_storages[i]),
        .resolution_x       = cache->resolution_x,
        .resolution_y       = cache->resolution_y,
        .delta_time         = delta_time,
        .node_state         = &slot->value_state,
        .children_count     = slot->value_child_count,
        .children_states    = children
    });
    layout_state_arena_pop(cache, slot->value_child_count);
}

// Text pass, rebuilds dirty texts; On size change marks own measure
static void text_pass(arb_cache* cache) {
    for (size_t i = 0; i < cache->flatten_tree_count; i++) {
        cache_slot* slot = cache->flatten_tree_slots[i];
        if (slot->key.node->type != &arb_text_type || slot->clean & invalidation_flag_bit_text) continue;

        const arb_text_data* tdata = flatten_tree_data(cache, i);
        if (!tdata || !tdata->style || !tdata->text) continue;

        text_cache_slot* text = text_cache_hashmap_get(cache, slot->key);
        int width = text->text_width, height = text->text_height;
        create_text_request(cache, text, tdata);
        if (width == text->text_width && height == text->text_height) continue;

        slot->value_state.measured_width  = (arb_length){text->text_width,  text->text_width,  1.0f};
        slot->value_state.measured_height = (arb_length){text->text_height, text->text_height, 1.0f};
        slot->clean &= ~(arb_invalidation_flag_width_measure | invalidation_flag_bit_reported);
    }
}

// Definies function:
// void PREFIX##_pass(arb_cache* cache, float delta_time)
// Bottom-up; pull children reports -> own function -> flags; On change marks own later passes and report
#define MEASURE_PASS(PREFIX, BIT, FLAG, NEXT_FLAG, FIELD, IGNORE_MIN, IGNORE_MAX, MAX_TO_MIN)    \
static void PREFIX##_pass(arb_cache* cache, float delta_time) {                                 \
    cache_slot** slots = cache->flatten_tree_slots; const size_t* subtrees = cache->flatten_tree_subtrees; \
    for (size_t i = cache->flatten_tree_count; i-- > 0;) {                                      \
        cache_slot* slot = slots[i];                                                            \
        for (size_t c = i + 1; c < i + subtrees[i]; c += subtrees[c]) {                         \
            if (slots[c]->clean & invalidation_flag_bit_reported) continue;                     \
            slots[c]->clean |= invalidation_flag_bit_reported;                                  \
            slot->clean     &= ~FLAG;                                                           \
        }                                                                                       \
        if (slot->clean & BIT) continue;                                                        \
\
        arb_length* own  = &slot->value_state.FIELD;                                            \
        arb_length  prev = *own;                                                                \
        layout_call(cache, i, slot->key.node->type->PREFIX, delta_time);                        \
        if (slot->key.node->flags & IGNORE_MIN) { own->min = 0;              own->flex = 1.0f; } \
        if (slot->key.node->flags & IGNORE_MAX) { own->max = ARB_INF_LENGTH; own->flex = 1.0f; } \
        if (slot->key.node->flags & MAX_TO_MIN) { own->max = own->min; }                        \
        if (memcmp(&prev, own, sizeof prev)) slot->clean &= ~(NEXT_FLAG | invalidation_flag_bit_reported); \
    }                                                                                           \
}

// Definies function:
// void PREFIX##_pass(arb_cache* cache, float delta_time)
// Top-down; clamp own given -> own function; Marks children whose given changed
#define DISTRIBUTE_PASS(PREFIX, BIT, FLAG, GIVEN, MEASURED)                                     \
static void PREFIX##_pass(arb_cache* cache, float delta_time) {                                 \
    cache_slot** slots = cache->flatten_tree_slots; const size_t* subtrees = cache->flatten_tree_subtrees; \
    for (size_t i = 0; i < cache->flatten_tree_count; i++) {                                    \
        cache_slot* slot = slots[i];                                                            \
        if (slot->clean & BIT) continue;                                                        \
        slot->value_state.GIVEN = limit_length(slot->value_state.GIVEN, slot->value_state.MEASURED); \
\
        int* given = int_arena_push(cache, slot->value_child_count), *g = given;                \
        for (size_t c = i + 1; c < i + subtrees[i]; c += subtrees[c]) *g++ = slots[c]->value_state.GIVEN; \
        layout_call(cache, i, slot->key.node->type->PREFIX, delta_time);                        \
        for (size_t c = i + 1; c < i + subtrees[i]; c += subtrees[c]) {                         \
            if (slots[c]->value_state.GIVEN != *given++) slots[c]->clean &= ~FLAG;              \
        }                                                                                       \
        int_arena_pop(cache, slot->value_child_count);                                          \
    }                                                                                           \
}

MEASURE_PASS(
    width_measure, invalidation_flag_bit_width_measure, arb_invalidation_flag_width_measure, arb_invalidation_flag_width_distribute,
    measured_width, arb_flag_ignore_min_width, arb_flag_ignore_max_width, arb_flag_set_max_to_min_width
)

DISTRIBUTE_PASS(
    width_distribute, invalidation_flag_bit_width_distribute, arb_invalidation_flag_width_distribute, given_width, measured_width
)

MEASURE_PASS(
    height_measure, invalidation_flag_bit_height_measure, arb_invalidation_flag_height_measure, arb_invalidation_flag_height_distribute,
    measured_height, arb_flag_ignore_min_height, arb_flag_ignore_max_height, arb_flag_set_max_to_min_height
)

DISTRIBUTE_PASS(
    height_distribute, invalidation_flag_bit_height_distribute, arb_invalidation_flag_height_distribute, given_height, measured_height
)

// Position pass, last layout pass - node is clean after, gates flags are consumed
static void position_pass(arb_cache* cache, float delta_time) {
    for (size_t i = 0; i < cache->flatten_tree_count; i++) {
        cache_slot* slot = cache->flatten_tree_slots[i];
        if (!(slot->clean & invalidation_flag_bit_position)) layout_call(cache, i, slot->key.node->type->position, delta_time);
        slot->clean = arb_invalidation_flag_all | invalidation_flag_bit_reported;

        if (slot->key.node->type != &arb_invalidation_type) continue;
        const arb_invalidation_data* inv = flatten_tree_data(cache, i);
        if (inv && inv->flag_consumable_ptr) *inv->flag_consumable_ptr = arb_invalidation_flag_none;
    }
}

// ===========================
// Render Pass
// Issues rendering of ui primitives, yields input boxes for next update pass

typedef struct render_frame {
    size_t                  next;               // Next sibling index
    size_t                  end;                // Siblings end index
    arb_mat3x2              transform;          // Parent transform
    int                     width, height;      // Parent dimensions
    int                     clip_index;
    short                   depth_index;
    arb_node_update_func    update_handle;
    arb_node_transform_func transform_handle;
} render_frame;
DEFINE_ARENA_FUNCS(render_frame, render_frame)

// Index of last stop with byte <= pos; Prefers later of duplicated (soft wrap) boundary
static size_t stop_find(const arb_text_stop* s, size_t n, size_t pos) {
    size_t lo = 0, hi = n;
    while (lo < hi) { size_t mid = (lo + hi) / 2; if (s[mid].byte <= pos) lo = mid + 1; else hi = mid; }
    return lo ? lo - 1 : 0;
}

// Byte of stop nearest to point, on line containing y (clamped to first/last line)
static size_t stop_hit(const arb_text_stop* s, size_t n, int x, int y) {
    if (!n) return 0;
    size_t line = 0, best = 0; int best_d = -1;
    for (size_t i = 1; i < n; i++) if (s[i].y != s[i - 1].y) { if (s[i].y <= y) line = i; else break; }
    for (size_t i = line; i < n && s[i].y == s[line].y; i++) {
        int d = s[i].x > x ? s[i].x - x : x - s[i].x;
        if (best_d < 0 || d < best_d) { best_d = d; best = i; }
    }
    return s[best].byte;
}

static const text_query* find_text_query(const arb_cache* cache, const arb_text_selection* sel) {
    for (size_t i = 0; sel && i < cache->text_queries_count; i++) {
        if (cache->text_queries[i].selection == sel && cache->text_queries[i].stops_count) return &cache->text_queries[i];
    }
    return NULL;
}

size_t arb_text_hit(const arb_cache* cache, const arb_text_selection* sel, int x, int y) {
    const text_query* q = find_text_query(cache, sel);
    if (!q) return sel ? sel->offset : 0;
    return sel->offset + stop_hit(q->stops, q->stops_count, x - (int)(q->x + 0.5f), y - (int)(q->y + 0.5f));
}

size_t arb_text_caret(const arb_cache* cache, const arb_text_selection* sel, size_t pos, int step, int* x, int* y, int* height) {
    const text_query* q = find_text_query(cache, sel);
    if (x)      *x      = 0;
    if (y)      *y      = 0;
    if (height) *height = 0;
    if (!q) return pos;

    const arb_text_stop* s = q->stops; size_t n = q->stops_count;
    size_t i = stop_find(s, n, pos > sel->offset ? pos - sel->offset : 0), cur = s[i].byte;
    for (; step > 0; step--) { while (i + 1 < n && s[i].byte <= cur) i++; if (s[i].byte <= cur) break; cur = s[i].byte; }
    for (; step < 0; step++) { while (i > 0 && s[i].byte >= cur) i--; if (s[i].byte >= cur) break; cur = s[i].byte; }

    if (x)      *x      = (int)(q->x + 0.5f) + s[i].x;
    if (y)      *y      = (int)(q->y + 0.5f) + s[i].y;
    if (height) *height = s[i].height;
    return sel->offset + s[i].byte;
}

// Pushes box of text-local pixels rect, origin is text top-left in screen pixels
static void push_text_rect(arb_cache* cache, arb_draw_request d, float ox, float oy, int x0, int y0, int x1, int y1) {
    float rx = (float)cache->resolution_x, ry = (float)cache->resolution_y;
    d.transform = (arb_mat3x2){{
        {(x1 - x0) / rx, 0}, {0, (y1 - y0) / ry},
        {2.0f * (ox + (x0 + x1) * 0.5f) / rx - 1.0f, 1.0f - 2.0f * (oy + (y0 + y1) * 0.5f) / ry}
    }};
    draw_request_cache_push(cache, d);
}

// Pushes selection highlight (carets == 0) or carets (carets == 1) of text
static void push_text_selection(
    arb_cache* cache, arb_draw_request d, const arb_text_selection* sel, const arb_text_stop* s, size_t n, float ox, float oy, int carets
) {
    const arb_box_data* style = carets ? sel->caret : sel->highlight;
    if (!style || !s || !n) return;

    d.is_box_not_text = 1;
    d.box.data        = *style;
    size_t lo = sel->offset, hi = lo + s[n - 1].byte;
    for (size_t r = 0; r < sel->count; r++) {
        size_t a = sel->ranges[r].anchor, h = sel->ranges[r].head;
        if (carets) {
            if (h < lo || h > hi) continue;
            const arb_text_stop* c = &s[stop_find(s, n, h - lo)];
            push_text_rect(cache, d, ox, oy, c->x, c->y, c->x + sel->caret_width, c->y + c->height);
            continue;
        }

        size_t b = a < h ? a : h, e = a < h ? h : a;
        if (b == e || e < lo || b > hi) continue;
        b = b > lo ? b - lo : 0; e = (e < hi ? e : hi) - lo;

        // One rect per visual line; Stub marks selected line break
        for (size_t i = stop_find(s, n, b); i < n && s[i].byte <= e;) {
            size_t j = i; while (j + 1 < n && s[j + 1].y == s[i].y && s[j + 1].byte <= e) j++;
            int x0 = s[i].x, x1 = s[j].x;
            if (j + 1 < n && s[j + 1].y != s[i].y && e > s[j].byte) x1 += s[j].height / 3;
            if (x1 > x0) push_text_rect(cache, d, ox, oy, x0, s[i].y, x1, s[i].y + s[i].height);
            i = j + 1;
        }
    }
}

static void render_pass(arb_cache* cache, float delta_time) {
    *render_frame_arena_push(cache, 1) = (render_frame){
        .end            = cache->flatten_tree_count ? 1 : 0,
        .transform      = arb_mat3x2_identity(),
        .width          = cache->resolution_x,
        .height         = cache->resolution_y,
        .clip_index     = -1
    };

    while (cache->arena_size) {
        render_frame f = *render_frame_arena_pop(cache, 1);
        if (f.next >= f.end) continue;

        size_t                 i     = f.next;
        cache_slot*            slot  = cache->flatten_tree_slots[i];
        const arb_node*        node  = slot->key.node;
        const void*            data  = flatten_tree_data(cache, i);
        arb_node_layout_state* state = &slot->value_state;
        storage_cache_slot*    stor  = cache->flatten_tree_storages[i];

        // Continue siblings after node subtree
        f.next += cache->flatten_tree_subtrees[i];
        *render_frame_arena_push(cache, 1) = f;

        // Children frame, change transform based on node's position and scale
        render_frame c = f;
        c.next      = i + 1;
        c.end       = i + cache->flatten_tree_subtrees[i];
        c.width     = state->given_width;
        c.height    = state->given_height;
        c.transform = arb_mat3x2_offset(c.transform, (float)state->hori_offset * 2 / cache->resolution_x, (float)state->vert_offset * 2 / cache->resolution_y);
        c.transform = arb_mat3x2_scale (c.transform, f.width ? (float)c.width / f.width : 0.0f, f.height ? (float)c.height / f.height : 0.0f);

        // Do transform if method provided, then transform call
        arb_node_transform_func_arguments targs = {
            .node_data      = data,
            .storage_data   = safe_storage_slot_get_allocation(stor),
            .resolution_x   = cache->resolution_x,
            .resolution_y   = cache->resolution_y,
            .delta_time     = delta_time,
            .transform      = &c.transform,
            .layout         = state
        };
        if (node->type->transform) node->type->transform(&targs);
        if (node->type == &arb_transform_call_type && f.transform_handle) f.transform_handle(&targs);

        // Push pinkbox request
        arb_draw_request draw = {
            .transform          = c.transform,
            .clip_index         = f.clip_index,
            .depth_index        = f.depth_index,
            .layout             = state,
            .is_box_not_text    = 1,
            .box.data           = (arb_box_data){ .tint = ARB_HEX("#df04ba") }
        };
        if (node->flags & arb_flag_pink_box) draw_request_cache_push(cache, draw);

        // Request box draw
        if (node->type == &arb_box_type && data) {
            draw.box.data = *(const arb_box_data*)data;
            draw_request_cache_push(cache, draw);
        }
        // Request text draw
        else if (node->type == &arb_text_type && data && ((const arb_text_data*)data)->style) {
            const arb_text_data*      tdata = data;
            const arb_text_style*     style = tdata->style;
            text_cache_slot*          text  = text_cache_hashmap_get(cache, slot->key);
            const arb_text_selection* sel   = tdata->selection;
            arb_draw_request          base  = draw;

            // Text top-left = transform(-1, 1) in screen pixels
            const arb_mat3x2* t = &c.transform;
            float ox = (1.0f + (-t->m[0][0] + t->m[1][0] + t->m[2][0])) * 0.5f * cache->resolution_x;
            float oy = (1.0f - (-t->m[0][1] + t->m[1][1] + t->m[2][1])) * 0.5f * cache->resolution_y;

            // Remember text for next update pass queries, draw highlight below text
            if (sel) {
                text_query_cache_push(cache, (text_query){sel, text->stops, text->stops_count, ox, oy});
                push_text_selection(cache, base, sel, text->stops, text->stops_count, ox, oy, 0);
            }

            draw.is_box_not_text = 0;
            draw.text.pointer    = &text->allocation;
            draw.text.size       = style->size;
            draw.text.font       = style->font;
            draw.text.tint       = style->tint;
            draw.text.shader     = style->shader;
            draw_request_cache_push(cache, draw);

            // Carets over text
            if (sel) push_text_selection(cache, base, sel, text->stops, text->stops_count, ox, oy, 1);
        }

        // Yield input boxes
        input_box ibox = {
            .owner          = slot->key,
            .slot           = slot,
            .variable       = cache->flatten_tree_variables[i],
            .storage        = stor,
            .clip_index     = f.clip_index,
            .depth_index    = f.depth_index,
            .box_transform  = c.transform
        };
        if ((ibox.handle = node->type->update)) input_box_cache_push(cache, ibox);
        if ((ibox.handle = node->type == &arb_input_call_type ? f.update_handle : NULL)) input_box_cache_push(cache, ibox);

        // Children context
        if (node->type == &arb_depth_type && data) {
            c.depth_index += ((const arb_depth_data*)data)->depth_change;
        }
        else if (node->type == &arb_input_handle_type) {
            c.update_handle = (arb_node_update_func)data;
        }
        else if (node->type == &arb_transform_handle_type) {
            c.transform_handle = (arb_node_transform_func)data;
        }

        // Clipbox
        if (node->flags & arb_flag_clipbox) c.clip_index = clipbox_request_cache_push(cache, (arb_clipbox_request){
            .transform = c.transform, .parent = f.clip_index
        });

        *render_frame_arena_push(cache, 1) = c;
    }
}

// ===========================
// Sort Helpers

// Helper for draw requests depth sorting : deepest first
static inline int helper_draw_requests_greater_depth(const void* av, const void* bv) {
    const arb_draw_request* a = (const arb_draw_request*)av; 
    const arb_draw_request* b = (const arb_draw_request*)bv;
    if (a->depth_index > b->depth_index) return -1;
    if (a->depth_index < b->depth_index) return 1;
    return 0;
}

// Helper for input boxes depth sorting : deepest first
static inline int helper_input_boxes_greater_depth(const void* av, const void* bv) {
    const input_box* a = (const input_box*)av; 
    const input_box* b = (const input_box*)bv;
    if (a->depth_index > b->depth_index) return -1;
    if (a->depth_index < b->depth_index) return 1;
    return 0;
}

// Helper for free requests compare with qsort
// Have propery that NULL pointer are left at end
static inline int helper_free_requests_compare_value(const void* av, const void* bv) {
    const arb_text_free_request* a = (const arb_text_free_request*)av;
    const arb_text_free_request* b = (const arb_text_free_request*)bv;
    if ((uintptr_t)a->text_pointer > (uintptr_t)b->text_pointer) return -1;
    if ((uintptr_t)a->text_pointer < (uintptr_t)b->text_pointer) return  1;
    return 0;
}

// ===========================
// Cache Update

// Main update function, calls passes
arb_status arb_cache_update(
    arb_cache*          cache,
    const arb_node*     root,
    int                 resolution_x,
    int                 resolution_y,
    arb_input_state     input_state,
    float               delta_time,
    arb_requests*       out_requests
) {
    // Clear output in case of early return
    *out_requests = (arb_requests){0};

    // Nothing to render on empty screen (minimized window); Frame index is kept, so no slot ages
    if (resolution_x <= 0 || resolution_y <= 0) return arb_status_okay;

    // Resolution change forces full relayout
    const invalidation_mask forced = (cache->resolution_x != resolution_x || cache->resolution_y != resolution_y)
        ? arb_invalidation_flag_all : arb_invalidation_flag_none;

    // Emergency fallback
    // May happen when hashmap or arena grows, invalidating all pointers, then we redo everything but first attempt part
    // May happen when allocation failed, then we opt-out
    volatile int redo = 0;
    if (setjmp(cache->emergency) == emergency_jump_flag_allocation_failure) {
        return arb_status_allocation_failed;
    }

    // First attempt - update UI, handle input; Text requests survive redo
    if (!redo) {
        redo = 1;
        free_cached_text_alloc_requests(cache);
        cache->resolution_x                 = resolution_x;
        cache->resolution_y                 = resolution_y;
        cache->text_free_requests_count     = 0;
        update_pass(cache, input_state, delta_time);
    }

    // Init state
    cache->arena_size                   = 0;
    cache->draw_requests_count          = 0;
    cache->clipbox_requests_count       = 0;
    cache->input_boxes_count            = 0;
    cache->text_queries_count           = 0;   // Update pass done with them; Text pass may free stops

    // Generate flat traversal order
    flatten_pass(cache, root, forced);

    // Give root entire screen, will bound to desired at distribute
    arb_node_layout_state empty = {0}, *root_state = cache->flatten_tree_count ? &cache->flatten_tree_slots[0]->value_state : &empty;
    root_state->given_width  = resolution_x;
    root_state->given_height = resolution_y;

    // Relayout UI
    text_pass(cache);
    width_measure_pass(cache, delta_time);
    width_distribute_pass(cache, delta_time);
    height_measure_pass(cache, delta_time);
    height_distribute_pass(cache, delta_time);
    position_pass(cache, delta_time);

    // Render and generate input boxes
    render_pass(cache, delta_time);

    // Sort render requests and input boxes by depth
    stable_sort(cache->draw_requests, cache->draw_requests_count, sizeof(arb_draw_request), helper_draw_requests_greater_depth);
    stable_sort(cache->input_boxes,   cache->input_boxes_count,   sizeof(input_box),        helper_input_boxes_greater_depth);

    // Garbage collect dead cache entries
    // If entry was not used in this frame, mark it free
    // Do every 16 frames not to spend to much time on it
    if (cache->frame_index % 16 == 0) {
        cache_hashmap_garbage_collect(cache);
        text_cache_hashmap_garbage_collect(cache);
        storage_cache_hashmap_garbage_collect(cache);
    }

    // Pick next frame index
    cache->prev_frame_index = cache->frame_index;
    cache->frame_index++; if (cache->frame_index < LAST_FRAME_USED_FIRST) cache->frame_index = LAST_FRAME_USED_FIRST;

    // Remove duplicate text_free_requests - those may appear when two diffent 
    // branches IDIR to same text node (same node ptr, same instance ptr)
    if (cache->text_free_requests_count > 1) qsort(  // Sort to put duplicated together
        cache->text_free_requests, cache->text_free_requests_count, 
        sizeof(arb_text_free_request), helper_free_requests_compare_value
    );
    size_t erased_requests = 0; for (size_t i = 1; i < cache->text_free_requests_count; i++) {
        if (cache->text_free_requests[i-1].text_pointer == cache->text_free_requests[i].text_pointer) {
            cache->text_free_requests[i-1].text_pointer = NULL; erased_requests++;
        }
    }
    if (erased_requests) qsort(  // Sort to put NULLs at the end
        cache->text_free_requests, cache->text_free_requests_count, 
        sizeof(arb_text_free_request), helper_free_requests_compare_value
    );

    // Return upload access
    *out_requests = (arb_requests){
        .resolution_x        = cache->resolution_x,
        .resolution_y        = cache->resolution_y,

        .minimum_x           = root_state->measured_width.min,
        .minimum_y           = root_state->measured_height.min,

        .maximum_x           = root_state->measured_width.max,
        .maximum_y           = root_state->measured_height.max,

        .text_free_count     = cache->text_free_requests_count - erased_requests,
        .text_free_requests  = cache->text_free_requests,

        .text_alloc_count    = cache->text_alloc_requests_count,
        .text_alloc_requests = cache->text_alloc_requests,

        .clipboxes_count     = cache->clipbox_requests_count,
        .clipboxes_requests  = cache->clipbox_requests,

        .draws_count         = cache->draw_requests_count,
        .draws_requests      = cache->draw_requests,
    };

    return arb_status_okay;
}

arb_status arb_cache_free_all_text(
    arb_cache*          cache,
    arb_requests*       out_requests
) {
    // Free all cached texts by using impossible value
    unsigned char frame_index = cache->frame_index;
    cache->text_free_requests_count = 0;
    cache->text_queries_count = 0;  // Stops are freed
    cache->frame_index = LAST_FRAME_USED_IMPOSIBLE;
    text_cache_hashmap_garbage_collect(cache);
    cache->frame_index = frame_index;

    // Return access to text free requests
    *out_requests = (arb_requests){
        .text_free_count    = cache->text_free_requests_count,
        .text_free_requests = cache->text_free_requests
    };

    return arb_status_okay;
}

// ===========================
// Types helper

#define box_behavior_type {                                     \
    .array_child        = 0,                                    \
    .width_measure      = arb_overlay_width_measure_func,       \
    .width_distribute   = arb_overlay_width_distribute_func,    \
    .height_measure     = arb_overlay_height_measure_func,      \
    .height_distribute  = arb_overlay_height_distribute_func,   \
    .position           = arb_overlay_position_func,            \
    .transform          = NULL                                  \
} 

// ===========================
// Instance type
// This type is specially handled in pass implementation
const arb_type arb_instance_type = box_behavior_type;

// ===========================
// Invalidation type
// This type is specially handled in pass implementation
const arb_type arb_invalidation_type = box_behavior_type;

// ===========================
// Overlay Type

void arb_overlay_width_measure_func(const arb_node_layout_func_arguments* args) {
    arb_length own = {0, 0, 0.0f};
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_length child = args->children_states[i]->measured_width;
        own.min  = max_int(own.min, child.min);
        own.max  = max_int(own.max, child.max);
    }

    if (own.min != own.max) own.flex = 1.0f;
    args->node_state->measured_width = own;
}

void arb_overlay_width_distribute_func(const arb_node_layout_func_arguments* args) {
    for (size_t i = 0; i < args->children_count; ++i) {
        args->children_states[i]->given_width = limit_length(args->node_state->given_width, args->children_states[i]->measured_width);
    }
}

void arb_overlay_height_measure_func(const arb_node_layout_func_arguments* args) {
    arb_length own = {0, 0, 0.0f};
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_length child = args->children_states[i]->measured_height;
        own.min  = max_int(own.min, child.min);
        own.max  = max_int(own.max, child.max);
    }

    if (own.min != own.max) own.flex = 1.0f;
    args->node_state->measured_height = own;
}

void arb_overlay_height_distribute_func(const arb_node_layout_func_arguments* args) {
    for (size_t i = 0; i < args->children_count; ++i) {
        args->children_states[i]->given_height = limit_length(args->node_state->given_height, args->children_states[i]->measured_height);
    }
}

void arb_overlay_position_func(const arb_node_layout_func_arguments* args) {
    for (size_t i = 0; i < args->children_count; ++i) {
        args->children_states[i]->hori_offset = 0;
        args->children_states[i]->vert_offset = 0;
    }
}

const arb_type arb_overlay_type = {
    .array_child        = 1,
    .width_measure      = arb_overlay_width_measure_func,
    .width_distribute   = arb_overlay_width_distribute_func,
    .height_measure     = arb_overlay_height_measure_func,
    .height_distribute  = arb_overlay_height_distribute_func,
    .position           = arb_overlay_position_func,
    .transform          = NULL
};

// ===========================
// Depth Type
// This type is specially handled in pass implementation
const arb_type arb_depth_type = box_behavior_type;

// ===========================
// Box Type
// This type is specially handled in pass implementation
const arb_type arb_box_type = box_behavior_type;

// ===========================
// Text type
// This type is specially handled in pass implementation
const arb_type arb_text_type = {0};   // No functions

// ===========================
// Cursor handle type
// This type is specially handled in pass implementation
const arb_type arb_input_handle_type = box_behavior_type;

// ===========================
// Cursor input type
// This type is specially handled in pass implementation
const arb_type arb_input_call_type = box_behavior_type;

// ===========================
// Transform handle type
// This type is specially handled in pass implementation
const arb_type arb_transform_handle_type = box_behavior_type;

// ===========================
// Cursor input type
// This type is specially handled in pass implementation
const arb_type arb_transform_call_type = box_behavior_type;

// ===========================
// Indirect Type
// This type is specially handled in pass implementation
const arb_type arb_indirect_type = box_behavior_type;

// ===========================
// Variable Type
// This type is specially handled in pass implementation
const arb_type arb_variable_type = box_behavior_type;

// ===========================
// Storage Type
// This type is specially handled in pass implementation
const arb_type arb_storage_type = box_behavior_type;

// ===========================
// Align type

static void align_position(const arb_node_layout_func_arguments* args) {
    const arb_align_data* data = args->node_data;

    // Position children in horizontal axis
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_node_layout_state* child = args->children_states[i];
        child->hori_offset = (args->node_state->given_width  - child->given_width)  * (data->horizontal_align - 0.5f);
    }

    // Position children in vertial axis
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_node_layout_state* child = args->children_states[i];
        child->vert_offset = (args->node_state->given_height - child->given_height) * (0.5f - data->vertical_align);
    }
}

const arb_type arb_align_type = {
    ARB_TYPE_OVERLAY_INIT,
    .position = align_position
};

// ===========================
// Padding Type

static inline int padding_distribute_length(
    int* a, arb_length al,
    int* b, arb_length bl,
    int* c, arb_length cl,
    int remaining
) {
    for (int pass = 0; pass < 3 && remaining > 0; pass++) {
        float tf = 0.0f;
        if (*a < al.max) tf += al.flex;
        if (*b < bl.max) tf += bl.flex;
        if (*c < cl.max) tf += cl.flex;
        if (tf <= 0.0f) break;

        int ga = (*a < al.max && al.flex > 0.0f) ? limit_length_gain(*a, al, (int)((float)remaining * al.flex / tf)) : 0;
        int gb = (*b < bl.max && bl.flex > 0.0f) ? limit_length_gain(*b, bl, (int)((float)remaining * bl.flex / tf)) : 0;
        int gc = (*c < cl.max && cl.flex > 0.0f) ? limit_length_gain(*c, cl, (int)((float)remaining * cl.flex / tf)) : 0;

        if (ga + gb + gc == 0) break; // all remaining too small after int cast
        *a += ga; *b += gb; *c += gc;
        remaining -= ga + gb + gc;
    }
    return remaining;
}

static void padding_width_measure(const arb_node_layout_func_arguments* args) {
    const arb_padding_data* data = args->node_data;
    
    int child_min = 0, child_max = 0;
    if (args->children_count > 0) {
        child_min = args->children_states[0]->measured_width.min;
        child_max = args->children_states[0]->measured_width.max;
    }

    int w_min = data->left.min + child_min + data->right.min;
    int w_max = data->left.max + child_max + data->right.max;

    args->node_state->measured_width = (arb_length){
        .min  = w_min,
        .max  = w_max,
        .flex = (w_min != w_max) ? 1.0f : 0.0f,
    };
}

static void padding_width_distribute(const arb_node_layout_func_arguments* args) {
    if (args->children_count == 0) return;
    const arb_padding_data* data = args->node_data;
    arb_node_layout_state* child = args->children_states[0];

    // Give every element its minimum
    int left_w  = data->left.min;
    int right_w = data->right.min;
    int child_w = child->measured_width.min;

    // Divide remaining space, give leftover to child
    int remaining = args->node_state->given_width - left_w - right_w - child_w;
    if (remaining > 0) {
        remaining = padding_distribute_length(
            &left_w, data->left, &right_w, data->right, &child_w, child->measured_width, remaining
        ); child_w += limit_length_gain(child_w, child->measured_width, remaining);
    }

    // Assign child width and position
    child->given_width = child_w;
    child->hori_offset = (left_w - right_w) / 2;
}

static void padding_height_measure(const arb_node_layout_func_arguments* args) {
    const arb_padding_data* data = args->node_data;
    int child_min = 0, child_max = 0;
    if (args->children_count > 0) {
        child_min = args->children_states[0]->measured_height.min;
        child_max = args->children_states[0]->measured_height.max;
    }

    int h_min = data->top.min + child_min + data->bottom.min;
    int h_max = data->top.max + child_max + data->bottom.max;

    args->node_state->measured_height = (arb_length){
        .min  = h_min,
        .max  = h_max,
        .flex = (h_min != h_max) ? 1.0f : 0.0f,
    };
}

static void padding_height_distribute(const arb_node_layout_func_arguments* args) {
    if (args->children_count == 0) return;
    const arb_padding_data* data = args->node_data;
    arb_node_layout_state* child = args->children_states[0];

    // Give every element its minimum
    int top_h    = data->top.min;
    int bottom_h = data->bottom.min;
    int child_h  = child->measured_height.min;

    // Divide remaining space, give leftover to child
    int remaining = args->node_state->given_height - top_h - bottom_h - child_h;
    if (remaining > 0) {
        remaining = padding_distribute_length(
            &top_h, data->top, &bottom_h, data->bottom, &child_h, child->measured_height, remaining
        ); child_h += limit_length_gain(child_h, child->measured_height, remaining);
    }

    // Assign child width and position
    child->given_height = child_h;
    child->vert_offset  = (bottom_h - top_h) / 2;
}

const arb_type arb_padding_type = {
    .array_child        = 0,
    .width_measure      = padding_width_measure,
    .width_distribute   = padding_width_distribute,
    .height_measure     = padding_height_measure,
    .height_distribute  = padding_height_distribute,
    .position           = NULL,
    .transform          = NULL
};

// ===========================
// Sizebox Type

static void sizebox_width_measure(const arb_node_layout_func_arguments* args) {
    const arb_sizebox_data* data = args->node_data;
    arb_overlay_width_measure_func(args);
    if (data->flag & arb_sizebox_overwrite_width_min)   args->node_state->measured_width.min   = data->width.min;
    if (data->flag & arb_sizebox_overwrite_width_max)   args->node_state->measured_width.max   = data->width.max;
    if (data->flag & arb_sizebox_overwrite_width_flex)  args->node_state->measured_width.flex  = data->width.flex;
}

static void sizebox_height_measure(const arb_node_layout_func_arguments* args) {
    const arb_sizebox_data* data = args->node_data;
    arb_overlay_height_measure_func(args);
    if (data->flag & arb_sizebox_overwrite_height_min)  args->node_state->measured_height.min  = data->height.min;
    if (data->flag & arb_sizebox_overwrite_height_max)  args->node_state->measured_height.max  = data->height.max;
    if (data->flag & arb_sizebox_overwrite_height_flex) args->node_state->measured_height.flex = data->height.flex;
}

const arb_type arb_sizebox_type = {
    .array_child        = 0,
    .width_measure      = sizebox_width_measure,
    .width_distribute   = arb_overlay_width_distribute_func,
    .height_measure     = sizebox_height_measure,
    .height_distribute  = arb_overlay_height_distribute_func,
    .position           = arb_overlay_position_func,
    .transform          = NULL
};

// ===========================
// Row Type

static void row_width_measure(const arb_node_layout_func_arguments* args) {
    const arb_row_data* data = (const arb_row_data*)args->node_data;
    arb_length          own  = {0, 0, 0.0f};

    for (size_t i = 0; i < args->children_count; ++i) {
        arb_length child = args->children_states[i]->measured_width;
        own.min += child.min; own.max += child.max;
    }

    size_t spaces = args->children_count ? args->children_count - 1 : 0;
    own.min += spaces * data->spacing.min;

    if (own.max != ARB_INF_LENGTH && data->spacing.max != ARB_INF_LENGTH) own.max += spaces * data->spacing.max;
    else own.max = ARB_INF_LENGTH;

    if (own.min != own.max) own.flex = 1.0f;
    args->node_state->measured_width = own;
}

static void row_width_distribute(const arb_node_layout_func_arguments* args) {
    const arb_row_data* data = (const arb_row_data*)args->node_data;

    // Find spaces count
    size_t spaces_count = args->children_count ? args->children_count - 1 : 0;

    // Minimal pass
    int   used_width = 0;
    float flexsum    = 0.0f;
    int   spacing    = data->spacing.min;
    for (size_t i = 0; i < args->children_count; ++i) {
        flexsum += args->children_states[i]->measured_width.flex;
        args->children_states[i]->given_width = args->children_states[i]->measured_width.min;
        used_width += args->children_states[i]->given_width;
    }
    flexsum += data->spacing.flex;
    used_width += spaces_count * data->spacing.min;

    // Divide extra space
    int left_width = args->node_state->given_width - used_width;
    if (left_width < 0) left_width = 0;
    while (left_width && flexsum > 0.0f) {
        float next_flexsum = 0.0f;
        int   partitioned  = 0;
        
        // add to spacing
        if (spacing < data->spacing.max) {
            int gain = (int)(left_width * (data->spacing.flex / flexsum));
            if (spaces_count) gain /= (int)spaces_count;
            gain = limit_length_gain(spacing, data->spacing, gain);

            spacing     += gain; 
            partitioned += gain * spaces_count;

            if (spacing != data->spacing.max) next_flexsum += data->spacing.flex;
        }

        // add to children
        for (size_t i = 0; i < args->children_count; ++i) {
            arb_length  m = args->children_states[i]->measured_width;
            int* assigned = &args->children_states[i]->given_width;
            if (*assigned == m.max) continue;   // maxed

            int gain = (int)(left_width * (m.flex / flexsum));
            gain = limit_length_gain(*assigned, m, gain);

            *assigned   += gain;
            partitioned += gain;

            if (*assigned != m.max) next_flexsum += m.flex;
        }

        // if failed to divide the space, break
        if (partitioned == 0) break;

        left_width -= partitioned;
        flexsum     = next_flexsum;
    }

    // Position children in horizontal axis
    int cursor_x = -args->node_state->given_width / 2;
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_node_layout_state* child = args->children_states[i];
        cursor_x += child->given_width / 2;
        child->hori_offset = cursor_x;
        cursor_x += child->given_width / 2 + spacing;
    }
}

static void row_position(const arb_node_layout_func_arguments* args) {
    const arb_row_data* data = (const arb_row_data*)args->node_data;

    // Position children in vertial axis
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_node_layout_state* child = args->children_states[i];
        child->vert_offset = (args->node_state->given_height - child->given_height) * (0.5f - data->vertical_align);
    }
}

const arb_type arb_row_type = {
    .array_child        = 1,
    .width_measure      = row_width_measure,
    .width_distribute   = row_width_distribute,
    .height_measure     = arb_overlay_height_measure_func,
    .height_distribute  = arb_overlay_height_distribute_func,
    .position           = row_position,
    .transform          = NULL
};

// ===========================
// Column Type

static void column_height_measure(const arb_node_layout_func_arguments* args) {
    const arb_column_data* data = (const arb_column_data*)args->node_data;
    arb_length             own  = {0, 0, 0.0f};

    for (size_t i = 0; i < args->children_count; ++i) {
        arb_length child = args->children_states[i]->measured_height;
        own.min += child.min; own.max += child.max;
    }

    size_t spaces = args->children_count ? args->children_count - 1 : 0;
    own.min += spaces * data->spacing.min;

    if (own.max != ARB_INF_LENGTH && data->spacing.max != ARB_INF_LENGTH) own.max += spaces * data->spacing.max;
    else own.max = ARB_INF_LENGTH;

    if (own.min != own.max) own.flex = 1.0f;
    args->node_state->measured_height = own;
}

static void column_height_distribute(const arb_node_layout_func_arguments* args) {
    const arb_column_data* data = (const arb_column_data*)args->node_data;

    // Find spaces count
    size_t spaces_count = args->children_count ? args->children_count - 1 : 0;

    // Minimal pass
    int   used_height = 0;
    float flexsum     = 0.0f;
    int   spacing     = data->spacing.min;
    for (size_t i = 0; i < args->children_count; ++i) {
        flexsum += args->children_states[i]->measured_height.flex;
        args->children_states[i]->given_height = args->children_states[i]->measured_height.min;
        used_height += args->children_states[i]->given_height;
    }
    flexsum += data->spacing.flex;
    used_height += spaces_count * data->spacing.min;

    // Divide extra space
    int left_height = args->node_state->given_height - used_height;
    if (left_height < 0) left_height = 0;
    while (left_height && flexsum > 0.0f) {
        float next_flexsum = 0.0f;
        int   partitioned  = 0;

        // add to spacing
        if (spacing < data->spacing.max) {
            int gain = (int)(left_height * (data->spacing.flex / flexsum));
            if (spaces_count) gain /= (int)spaces_count;
            gain = limit_length_gain(spacing, data->spacing, gain);

            spacing     += gain;
            partitioned += gain * spaces_count;

            if (spacing != data->spacing.max) next_flexsum += data->spacing.flex;
        }

        // add to children
        for (size_t i = 0; i < args->children_count; ++i) {
            arb_length  m = args->children_states[i]->measured_height;
            int* assigned = &args->children_states[i]->given_height;
            if (*assigned == m.max) continue;   // maxed

            int gain = (int)(left_height * (m.flex / flexsum));
            gain = limit_length_gain(*assigned, m, gain);

            *assigned   += gain;
            partitioned += gain;

            if (*assigned != m.max) next_flexsum += m.flex;
        }

        // if failed to divide the space, break
        if (partitioned == 0) break;

        left_height -= partitioned;
        flexsum      = next_flexsum;
    }

    // Position children in vertical axis
    int cursor_y = args->node_state->given_height / 2;
    for (size_t i = 0; i < args->children_count; i++) {
        arb_node_layout_state* child = args->children_states[i];
        cursor_y -= child->given_height / 2;
        child->vert_offset = cursor_y;
        cursor_y -= child->given_height / 2 + spacing;
    }
}

static void column_position(const arb_node_layout_func_arguments* args) {
    const arb_column_data* data = (const arb_column_data*)args->node_data;

    // Position children in horizontal axis
    for (size_t i = 0; i < args->children_count; ++i) {
        arb_node_layout_state* child = args->children_states[i];
        child->hori_offset = (args->node_state->given_width  - child->given_width)  * (data->horizontal_align - 0.5f);
    }
}

const arb_type arb_column_type = {
    .array_child        = 1,
    .width_measure      = arb_overlay_width_measure_func,
    .width_distribute   = arb_overlay_width_distribute_func,
    .height_measure     = column_height_measure,
    .height_distribute  = column_height_distribute,
    .position           = column_position,
    .transform          = NULL
};

// ===========================
// Button Structure

typedef struct button_storage {
    int          pressed;
    arb_box_data current;
} button_storage;

static void button_cursor_func(const arb_node_update_func_arguments* args) {
    const arb_button_data*   data   = args->node_data;
    const arb_button_style*  style  = data->style;
    const arb_button_target* target = data->target;
    button_storage*          stor   = args->storage_data;

    arb_cursor_state crr = args->mutable->cursor;
    arb_cursor_state prv = args->previous->cursor;

    char just_pressed  = crr.left_down  && !prv.left_down;
    char just_released = !crr.left_down && prv.left_down;

    if (just_pressed && args->hovered) {  // press started
        stor->pressed = 1;
        stor->current = *style->pressed_style;
        if (target->on_clicked) target->on_clicked(target->payload);
        args->mutable->cursor.left_down = 0;
    }
    else if (crr.left_down && stor->pressed) {    // held
        stor->current = *style->pressed_style;
        if (target->on_held) target->on_held(target->payload);
        args->mutable->cursor.left_down = 0;
    }
    else if (just_released && stor->pressed) {   // released
        stor->pressed = 0;
        if (args->hovered) stor->current = *style->hovered_style;
        else stor->current = *style->default_style;
        if (target->on_released)  target->on_released(target->payload);
    }
    else if (args->hovered) stor->current = *style->hovered_style;    // hover
    else stor->current = *style->default_style;  // idle
}

const arb_node arb_button_structure[] = {
    ARB_NODE(arb_storage_type,       arb_flag_none, sizeof(button_storage)),
    ARB_NODE(arb_input_handle_type, arb_flag_none, button_cursor_func),
    ARB_NODE(arb_input_call_type,   arb_flag_instanced_data, 0),
    ARB_NODE(arb_box_type, arb_flag_storaged_data | arb_flag_ignore_max_width | arb_flag_ignore_max_height, offsetof(button_storage, current)),
    ARB_NODE(arb_indirect_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(arb_button_data, child))
};

// ===========================
// Scrollbox Common

typedef struct scrollbox_storage {
    int position;
    int is_during_drag;
    int handle_drag;
    int display_pixels;
    int content_pixels;
    int last_content_offset;
    arb_box_data current_handle_style;
} scrollbox_storage;

// ===========================
// Vertical Scrollbox

static const float scroll_speed_vertical = 2500;

static void vertical_scrollbox_scroll_cursor_func(const arb_node_update_func_arguments* args) {
    const arb_scrollbox_data* data = args->node_data; scrollbox_storage* stor = args->storage_data;
    if (args->raw_hovered) {
        float pixel_change = args->mutable->cursor.scroll_delta * args->delta_time * scroll_speed_vertical;
        stor->position -= pixel_change;
    }
}

static void vertical_scrollbox_transform_func(const arb_node_transform_func_arguments* args) {
    const arb_scrollbox_data* data = args->node_data; scrollbox_storage* stor = args->storage_data;

    // Calculate offset
    int offset_to_align = -stor->content_pixels / 2;  // start offseting from align - hardcoded top
    int total_offset    = offset_to_align + stor->position;

    // No scrolling needed
    if (stor->content_pixels <= stor->display_pixels) {
        total_offset  = (stor->content_pixels - stor->display_pixels) / 2;
        stor->position = 0;
    } 
    // Clamp
    else {
        int max_offset = (stor->content_pixels - stor->display_pixels) / 2;
        if (total_offset >  max_offset) {
            total_offset = max_offset;
            stor->position = max_offset - offset_to_align;
        }
        if (total_offset < -max_offset) {
            total_offset = -max_offset;
            stor->position = -max_offset - offset_to_align;
        }
    }

    // Offset transform
    *args->transform = arb_mat3x2_offset(*args->transform, 0, 2 * (float)total_offset / args->resolution_y);
    stor->last_content_offset = total_offset;

    // Calculate handle size
    float diplayed_portion = stor->content_pixels ? (float)stor->display_pixels / stor->content_pixels : 0.0f;
    float handle_height    = stor->display_pixels * diplayed_portion;
    if (handle_height > stor->display_pixels) handle_height = stor->display_pixels;
}

static void vertical_scrollbox_position(const arb_node_layout_func_arguments* args) {
    // Do not position child, as it's transform is dynamic not static
    // Ensure static offset is 0
    arb_overlay_position_func(args);

    // Probe height
    scrollbox_storage* stor = args->storage_data;
    stor->display_pixels = args->node_state->given_height;
    stor->content_pixels = args->children_count ? args->children_states[0]->given_height : 0;
}

// Special type to offset content and probe height given and measured
static const arb_type vertical_scrollbox_scroller_type = {
    ARB_TYPE_OVERLAY_INIT,
    .position   = vertical_scrollbox_position,
    .transform  = vertical_scrollbox_transform_func
};

static void vertical_scrollbox_handle_transform_func(const arb_node_transform_func_arguments* args) {
    scrollbox_storage* stor = args->storage_data;

    if (!stor->content_pixels) {
        *args->transform = (arb_mat3x2){0}; return;
    }

    // Find handle height as a fraction of displayed height
    float visible_fraction = (float)stor->display_pixels / stor->content_pixels;
    if (visible_fraction > 1.0f) visible_fraction = 1.0f; // clamp

    // Find handle height
    int height = stor->display_pixels * visible_fraction;
    if (height > stor->content_pixels) height = stor->content_pixels;

    // Position handle
    int handle_offset = 0;
    if (visible_fraction >= 1.0f) {
        handle_offset = 0;
    }
    else {
        // Find current lerp alpha of content between ends
        float begin = (stor->content_pixels - stor->display_pixels) / 2;
        float end   = -begin;
        float alpha = (stor->last_content_offset - begin) / (end -  begin);

        // Apply alpha to handle movement
        begin = -(stor->display_pixels / 2) + (height / 2);
        end   = -begin;
        handle_offset = begin + (end - begin) * alpha;
    }

    // Find vertical scale
    float sy = (float)height / stor->display_pixels;

    // Apply to transform
    *args->transform = arb_mat3x2_offset(*args->transform, 0, 2 * (float)handle_offset / args->resolution_y);
    *args->transform = arb_mat3x2_scale(*args->transform, 1, sy);
}

static void vertical_scrollbox_handle_cursor_func(const arb_node_update_func_arguments* args) {
    const arb_scrollbox_data*  data  = args->node_data; 
    const arb_scrollbox_style* style = data->style;
    scrollbox_storage*         stor  = args->storage_data;

    // Reset style
    stor->current_handle_style = *style->default_style;

    // Set style to hovered if hovered
    if (args->hovered) stor->current_handle_style = *style->hovered_style;

    // Scroll by draging handle
    int left_pressed = args->mutable->cursor.left_down;
    if (left_pressed) {
        int cursor_y = args->mutable->cursor.position_y;
        if (stor->is_during_drag) {                            // Was dragged
            int pixels_change = stor->handle_drag - cursor_y;  // Calculate pixel movement within handle
            float ratio = stor->display_pixels ? (float)stor->content_pixels / stor->display_pixels : 0.0f;
            pixels_change = (int)(pixels_change * ratio);

            stor->position -= pixels_change;
            stor->current_handle_style = *style->pressed_style;

            stor->handle_drag = cursor_y;
            args->mutable->cursor.left_down = 0;   // Consume left click
        }
        else if (args->hovered) {
            int c_left_pressed = args->mutable->cursor.left_down;
            int p_left_pressed = args->previous->cursor.left_down;
            if (!(c_left_pressed && !p_left_pressed)) return; // Avoid accidental drag, require new click inside handle    
            stor->is_during_drag = 1;
            stor->handle_drag = cursor_y;
            args->mutable->cursor.left_down = 0;   // Consume left click
        }
    }
    else stor->is_during_drag = 0;
}

// Special type to apply handle transform and receive cursor events
static const arb_type vertical_scrollbox_handle_type = {
    ARB_TYPE_OVERLAY_INIT,
    .transform  = vertical_scrollbox_handle_transform_func,
    .update     = vertical_scrollbox_handle_cursor_func
};

const arb_node vertical_scrollbox_main_body[] = {
    // Align node
    ARB_NODE(arb_align_type, arb_flag_ignore_max_height, &(arb_align_data){
        .horizontal_align = 0,
        .vertical_align   = 0
    }),
    // Scroller node, data = scrollbox data itself
    ARB_NODE(vertical_scrollbox_scroller_type, arb_flag_instanced_data | arb_flag_ignore_min_height, 0),
    ARB_NODE(arb_indirect_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(arb_scrollbox_data, child))
};

const arb_node vertical_scrollbox_handle[] = {
    // Require handle width
    ARB_NODE(arb_sizebox_type, arb_flag_none, &(arb_sizebox_data){
        .flag  = arb_sizebox_overwrite_all_width,
        .width = {16, 16, 1}
    }),
    // Handle node, data = scrollbox data itself
    ARB_NODE(vertical_scrollbox_handle_type, arb_flag_instanced_data, 0),
    // Handle visual
    ARB_NODE(
        arb_box_type,
        arb_flag_storaged_data | arb_flag_ignore_max_width | arb_flag_ignore_max_height,
        offsetof(scrollbox_storage, current_handle_style)
    ),
    ARB_LAST
};

const arb_node arb_vertical_scrollbox_structure[] = {
    // Storage for state
    ARB_NODE(arb_storage_type, arb_flag_none, sizeof(scrollbox_storage)),
    // Clipbox
    ARB_NODE(arb_box_type, arb_flag_clipbox | arb_flag_ignore_min_height, &(arb_box_data){.tint = {0, 0, 0, 0}}),
    // Scroll input
    ARB_NODE(arb_input_handle_type, arb_flag_none, vertical_scrollbox_scroll_cursor_func),
    ARB_NODE(arb_input_call_type, arb_flag_instanced_data, 0), // Call with scrollbox data
    // Row - content/handle
    ARB_NODE(arb_row_type, arb_flag_none, &(arb_row_data){
        .spacing        = {16, ARB_INF_LENGTH, ARB_EPS_FLEX},
        .vertical_align = 0.5
    }),
    ARB_IDIR(vertical_scrollbox_main_body),
    ARB_IDIR(vertical_scrollbox_handle),
    ARB_LAST
};

// ===========================
// Horizontal Scrollbox

static const float scroll_speed_horizontal = 3500;

static void horizontal_scrollbox_scroll_cursor_func(const arb_node_update_func_arguments* args) {
    const arb_scrollbox_data* data = args->node_data; scrollbox_storage* stor = args->storage_data;
    if (args->raw_hovered) {
        float pixel_change = args->mutable->cursor.scroll_delta * args->delta_time * scroll_speed_horizontal;
        stor->position += pixel_change;
    }
}

static void horizontal_scrollbox_transform_func(const arb_node_transform_func_arguments* args) {
    scrollbox_storage* stor = args->storage_data;

    // Calculate offset
    int offset_to_align = stor->content_pixels / 2;  // start offseting from align - hardcoded left
    int total_offset    = offset_to_align + stor->position;

    // No scrolling needed
    if (stor->content_pixels <= stor->display_pixels) {
        total_offset  = 0;
        stor->position = 0;
    } 
    // Clamp
    else {
        int max_offset = (stor->content_pixels - stor->display_pixels) / 2;
        if (total_offset >  max_offset) {
            total_offset = max_offset;
            stor->position = max_offset - offset_to_align;
        }
        if (total_offset < -max_offset) {
            total_offset = -max_offset;
            stor->position = -max_offset - offset_to_align;
        }
    }

    // Offset transform
    *args->transform = arb_mat3x2_offset(*args->transform, 2 * (float)total_offset / args->resolution_x, 0);
    stor->last_content_offset = total_offset;

    // Calculate handle size
    float diplayed_portion = stor->content_pixels ? (float)stor->display_pixels / stor->content_pixels : 0.0f;
    float handle_width     = stor->display_pixels * diplayed_portion;
    if (handle_width > stor->display_pixels) handle_width = stor->display_pixels;
}

static void horizontal_scrollbox_position(const arb_node_layout_func_arguments* args) {
    // Do not position child, as it's transform is dynamic not static
    // Ensure static offset is 0
    arb_overlay_position_func(args);

    // Probe width
    scrollbox_storage* stor = args->storage_data;
    stor->display_pixels = args->node_state->given_width;
    stor->content_pixels = args->children_count ? args->children_states[0]->given_width : 0;
}

// Special type to offset content and probe width given and measured
static const arb_type horizontal_scrollbox_scroller_type = {
    ARB_TYPE_OVERLAY_INIT,
    .position   = horizontal_scrollbox_position,
    .transform  = horizontal_scrollbox_transform_func
};

static void horizontal_scrollbox_handle_transform_func(const arb_node_transform_func_arguments* args) {
    scrollbox_storage* stor = args->storage_data;

    if (!stor->content_pixels) {
        *args->transform = (arb_mat3x2){0}; return;
    }

    // Find handle width as a fraction of displayed width
    float visible_fraction = (float)stor->display_pixels / stor->content_pixels;
    if (visible_fraction > 1.0f) visible_fraction = 1.0f; // clamp

    // Find handle width
    int width = stor->display_pixels * visible_fraction;
    if (width > stor->content_pixels) width = stor->content_pixels;

    // Position handle
    int handle_offset = 0;
    if (visible_fraction >= 1.0f) {
        handle_offset = 0;
    }
    else {
        // Find current lerp alpha of content between ends
        float begin = (stor->content_pixels - stor->display_pixels) / 2;
        float end   = -begin;
        float alpha = (stor->last_content_offset - begin) / (end -  begin);

        // Apply alpha to handle movement
        begin = -(stor->display_pixels / 2) + (width / 2);
        end   = -begin;
        handle_offset = begin + (end - begin) * alpha;
    }

    // Find horizontal scale
    float sx = (float)width / stor->display_pixels;

    // Apply to transform
    *args->transform = arb_mat3x2_offset(*args->transform, 2 * (float)handle_offset / args->resolution_x, 0);
    *args->transform = arb_mat3x2_scale(*args->transform, sx, 1);
}

static void horizontal_scrollbox_handle_cursor_func(const arb_node_update_func_arguments* args) {
    const arb_scrollbox_data*   data  = args->node_data; 
    const arb_scrollbox_style*  style = data->style;
    scrollbox_storage*          stor  = args->storage_data;

    // Reset style
    stor->current_handle_style = *style->default_style;

    // Set style to hovered if hovered
    if (args->hovered) stor->current_handle_style = *style->hovered_style;

    // Scroll by draging handle
    int left_pressed = args->mutable->cursor.left_down;
    if (left_pressed) {
        int cursor_x = args->mutable->cursor.position_x;
        if (stor->is_during_drag) {                            // Was dragged
            int pixels_change = stor->handle_drag - cursor_x;  // Calculate pixel movement within handle
            float ratio = stor->display_pixels ? (float)stor->content_pixels / stor->display_pixels : 0.0f;
            pixels_change = (int)(pixels_change * ratio);

            stor->position += pixels_change;
            stor->current_handle_style = *style->pressed_style;

            stor->handle_drag = cursor_x;
            args->mutable->cursor.left_down = 0;   // Consume left click
        }
        else if (args->hovered) {
            int c_left_pressed = args->mutable->cursor.left_down;
            int p_left_pressed = args->previous->cursor.left_down;
            if (!(c_left_pressed && !p_left_pressed)) return; // Avoid accidental drag, require new click inside handle    
            stor->is_during_drag = 1;
            stor->handle_drag = cursor_x;
            args->mutable->cursor.left_down = 0;   // Consume left click
        }
    }
    else stor->is_during_drag = 0;
}

// Special type to apply handle transform and receive cursor events
static const arb_type horizontal_scrollbox_handle_type = {
    ARB_TYPE_OVERLAY_INIT,
    .transform  = horizontal_scrollbox_handle_transform_func,
    .update     = horizontal_scrollbox_handle_cursor_func
};

const arb_node horizontal_scrollbox_main_body[] = {
    // Align node
    ARB_NODE(arb_align_type, arb_flag_ignore_max_width, &(arb_align_data){
        .horizontal_align = 0,
        .vertical_align   = 0
    }),
    // Scroller node, data = scrollbox data itself
    ARB_NODE(horizontal_scrollbox_scroller_type, arb_flag_instanced_data | arb_flag_ignore_min_width, 0),
    ARB_NODE(arb_indirect_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(arb_scrollbox_data, child))
};

const arb_node horizontal_scrollbox_handle[] = {
    // Require handle height
    ARB_NODE(arb_sizebox_type, arb_flag_none, &(arb_sizebox_data){
        .flag   = arb_sizebox_overwrite_all_height,
        .height = {16, 16, 1}
    }),
    // Handle node, data = scrollbox data itself
    ARB_NODE(horizontal_scrollbox_handle_type, arb_flag_instanced_data, 0),
    // Handle visual
    ARB_NODE(
        arb_box_type,
        arb_flag_storaged_data | arb_flag_ignore_max_width | arb_flag_ignore_max_height,
        offsetof(scrollbox_storage, current_handle_style)
    ),
    ARB_LAST
};

const arb_node arb_horizontal_scrollbox_structure[] = {
    // Storage for state
    ARB_NODE(arb_storage_type, arb_flag_none, sizeof(scrollbox_storage)),
    // Clipbox
    ARB_NODE(arb_box_type, arb_flag_clipbox | arb_flag_ignore_min_width, &(arb_box_data){.tint = {0, 0, 0, 0}}),
    // Scroll input
    ARB_NODE(arb_input_handle_type, arb_flag_none, horizontal_scrollbox_scroll_cursor_func),
    ARB_NODE(arb_input_call_type, arb_flag_instanced_data, 0), // Call with scrollbox data
    // Column - content/handle
    ARB_NODE(arb_column_type, arb_flag_none, &(arb_column_data){
        .spacing          = {16, ARB_INF_LENGTH, ARB_EPS_FLEX},
        .horizontal_align = 0.5
    }),
    ARB_IDIR(horizontal_scrollbox_main_body),
    ARB_IDIR(horizontal_scrollbox_handle),
    ARB_LAST
};

// ===========================
// Float Slider

typedef struct float_slider_storage {
    int          is_during_drag;
    int          last_drag_pixel;  // Raw cursor pixel (x or y, per axis) at last processed frame of the drag
    arb_box_data current_style;
} float_slider_storage;

#define FLOAT_SLIDER_SCROLL_SPEED 0.6f  // fraction of (max-min) per second, per unit scroll_delta
static void float_slider_cursor_func(const arb_node_update_func_arguments* args) {
    const arb_float_slider_data*   dat = args->node_data;
    const arb_float_slider_style*  stl = dat->style;
    const arb_float_slider_target* tar = dat->target;
    float_slider_storage*          str = args->storage_data;

    int pixel_pos = stl->is_vertical ? args->mutable->cursor.position_y : args->mutable->cursor.position_x;

    // Scroll wheel nudges value while hovered, independent of drag/click state
    if (!stl->is_scroll_disabled && args->hovered && dat->target && 
        tar->max > tar->min && args->mutable->cursor.scroll_delta != 0.0f
    ) {
        float value_delta = 
            args->mutable->cursor.scroll_delta * args->delta_time
            * FLOAT_SLIDER_SCROLL_SPEED * (tar->max - tar->min);

        float new_value = *tar->target + value_delta;
        if (new_value < tar->min) new_value = tar->min;
        if (new_value > tar->max) new_value = tar->max;
        *tar->target = new_value;

        args->mutable->cursor.scroll_delta = 0.0f; // consume, don't leak to nodes underneath
    }

    int c_left_down = args->mutable->cursor.left_down;
    int p_left_down = args->previous->cursor.left_down;

    if (!c_left_down) {
        str->is_during_drag = 0;
        str->current_style  = args->hovered ? *stl->hovered_style : *stl->default_style;
        return;
    }

    if (!str->is_during_drag) {
        if (!(c_left_down && !p_left_down) || !args->hovered) return;
        str->is_during_drag  = 1;
        str->last_drag_pixel = pixel_pos;
        str->current_style   = *stl->pressed_style;
        args->mutable->cursor.left_down = 0;
        return;
    }

    str->current_style = *stl->pressed_style;

    if (dat->target && tar->max > tar->min) {
        int axis_extent = stl->is_vertical ? args->node_state->given_height : args->node_state->given_width;
        if (axis_extent > 0) {
            int   pixel_delta  = pixel_pos - str->last_drag_pixel;
            float signed_delta = (float)(stl->is_vertical ? -pixel_delta : pixel_delta);
            float value_delta  = signed_delta * (tar->max - tar->min) / (float)axis_extent;

            float new_value = *tar->target + value_delta;
            if (new_value < tar->min) new_value = tar->min;
            if (new_value > tar->max) new_value = tar->max;
            *tar->target = new_value;
        }
    }

    str->last_drag_pixel = pixel_pos;
    args->mutable->cursor.left_down = 0;
}

static void float_slider_transform_func(const arb_node_transform_func_arguments* args) {
    const arb_float_slider_data*   dat = args->node_data;
    const arb_float_slider_style*  stl = dat->style;
    const arb_float_slider_target* tar = dat->target;

    float percent = 0.0f;
    if (tar->max > tar->min && dat->target) {
        percent = (*tar->target - tar->min) / (tar->max - tar->min);
        if (percent < 0.0f) percent = 0.0f;
        if (percent > 1.0f) percent = 1.0f;
    }

    if (stl->is_vertical) {
        // Anchor at bottom edge, fill upward with value
        float extent    = (float)args->layout->given_height;
        float offset_px = (percent - 1.0f) * extent * 0.5f;
        *args->transform = arb_mat3x2_scale (*args->transform, 1.0f, percent);
        *args->transform = arb_mat3x2_offset(*args->transform, 0.0f, 2.0f * offset_px / (float)args->resolution_y);
    } else {
        // Anchor at left edge, fill rightward with value
        float extent    = (float)args->layout->given_width;
        float offset_px = (percent - 1.0f) * extent * 0.5f;
        *args->transform = arb_mat3x2_scale (*args->transform, percent, 1.0f);
        *args->transform = arb_mat3x2_offset(*args->transform, 2.0f * offset_px / (float)args->resolution_x, 0.0f);
    }
}

static const arb_node float_slider_fill[] = {
    // Transform fill according to percent
    ARB_NODE(arb_transform_handle_type, arb_flag_none, float_slider_transform_func),
    ARB_NODE(arb_transform_call_type, arb_flag_instanced_data, 0),
    // Fill box taking all dim
    ARB_NODE(
        arb_box_type,
        arb_flag_ignore_max_width | arb_flag_ignore_max_height | arb_flag_storaged_data,
        offsetof(float_slider_storage, current_style)
    ),
    ARB_LAST
};

const arb_node arb_float_slider_structure[] = {
    // Push storage
    ARB_NODE(arb_storage_type, arb_flag_none, sizeof(float_slider_storage)),
    // Input field taking entire slider space (possibly bigger than the value box)
    ARB_NODE(arb_input_handle_type, arb_flag_none, float_slider_cursor_func),
    ARB_NODE(arb_input_call_type, arb_flag_ignore_max_width | arb_flag_ignore_max_height | arb_flag_instanced_data, 0),
    // Fill below, child above; Child is not scaled with fill
    ARB_NODE(arb_overlay_type, arb_flag_none, 0),
    ARB_IDIR(float_slider_fill),
    ARB_NODE(arb_indirect_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(arb_float_slider_data, child)),
    ARB_LAST
};

// ===========================
// Text View

typedef struct text_view_storage {
    arb_text_data           text_data;
    arb_invalidation_data   invalidation;
} text_view_storage;

static void text_view_update(const arb_node_update_func_arguments* args) {
    const arb_text_view_data* dat = args->node_data;
    text_view_storage*        st  = args->storage_data;
    if (!dat || !dat->target || !st) return;

    arb_text_view_target* tar = dat->target;
    if (st->text_data.text != tar->text || st->text_data.style != dat->style) tar->invalid |= arb_invalidation_flag_text;
    st->text_data    = (arb_text_data){ .style = dat->style, .text = tar->text };
    st->invalidation = (arb_invalidation_data){ .flag_consumable_ptr = &tar->invalid };
}

// Childless - zero size box, so its update never blocks hover of nodes below
static const arb_type text_view_sync_type = {
    .update = text_view_update
};

static const arb_node text_view_sync[] = {
    // Fills storage from instance
    ARB_NODE(text_view_sync_type, arb_flag_instanced_data, 0),
    ARB_LAST
};

static const arb_node text_view_text[] = {
    // Gate - text is rebuilt only on target change
    ARB_NODE(arb_invalidation_type, arb_flag_storaged_data, offsetof(text_view_storage, invalidation)),
    ARB_NODE(arb_text_type, arb_flag_storaged_data, offsetof(text_view_storage, text_data)),
    ARB_LAST
};

const arb_node arb_text_view_structure[] = {
    ARB_NODE(arb_storage_type, arb_flag_none, sizeof(text_view_storage)),
    ARB_NODE(arb_overlay_type, arb_flag_none, 0),
    ARB_IDIR(text_view_sync),
    ARB_IDIR(text_view_text),
    ARB_LAST
};

// ===========================
// Text Editor
// One selection, linear buffer - edits are memmove

#define TEXT_EDITOR_INITIAL_CAPACITY    16      // Bytes of first growable target allocation
#define TEXT_EDITOR_MULTI_CLICK_TIME    0.4f    // Max seconds between clicks of a multi-click
#define TEXT_EDITOR_MULTI_CLICK_RADIUS  4       // Max pixels cursor moves between clicks of a multi-click
#define TEXT_EDITOR_BLINK_PERIOD        1.0f    // Caret blink cycle seconds; Caret visible in first half

// Caret motion units
typedef enum text_editor_motion {
    text_editor_motion_char,                    // Grapheme with current layout, else code point
    text_editor_motion_word,                    // Run of same byte class
    text_editor_motion_line_edge,               // Visual line start or end
    text_editor_motion_vertical,                // Line above or below, at goal x
    text_editor_motion_doc,                     // Text start or end
} text_editor_motion;

// Edit kinds; Edits of same kind in a row merge into one undo step
typedef enum text_editor_edit {
    text_editor_edit_none,                      // Not mergeable, ends a run
    text_editor_edit_type,                      // Typed text
    text_editor_edit_erase,                     // Backspace, delete
} text_editor_edit;

// Byte classes for word motion and double click; Non-ascii counts as word
typedef enum byte_class {
    byte_class_space,                           // Space and control bytes
    byte_class_word,                            // Letters, digits, '_', non-ascii
    byte_class_punct,                           // Other printable ascii
} byte_class;

typedef struct text_editor_storage {
    int                     is_focused;         // Receives keyboard, draws caret and highlight
    int                     is_dragging;        // Press continues as selection drag
    int                     click_count;        // Clicks in current multi-click: 1 caret, 2 word, 3+ line
    text_editor_edit        last_edit;          // Kind of last edit, for undo merging
    int                     is_merging;         // Current edit merges into previous undo step
    float                   click_timer;        // Seconds since last click
    float                   blink_timer;        // Seconds into blink period
    int                     click_x, click_y;   // Last click cursor pixels
    arb_text_selection      selection;          // Child text selection; Identity for text queries
    arb_text_data           text_data;          // Child text data
    arb_invalidation_data   invalidation;       // Child gate, consumes target invalid flag
} text_editor_storage;

// Selection ends in byte order
static inline size_t text_range_min(arb_text_range r) { return r.anchor < r.head ? r.anchor : r.head; }
static inline size_t text_range_max(arb_text_range r) { return r.anchor < r.head ? r.head : r.anchor; }

// Whether byte continues an utf8 sequence
static inline int is_utf8_continuation(char c) { return ((unsigned char)c & 0xC0) == 0x80; }

// Clamps pos to len, then moves it back to code point start
static size_t utf8_snap(const char* text, size_t len, size_t pos) {
    if (pos > len) pos = len;
    while (pos > 0 && pos < len && is_utf8_continuation(text[pos])) pos--;
    return pos;
}

static byte_class classify_byte(char c) {
    unsigned char b = (unsigned char)c;
    if (b <= ' ') return byte_class_space;
    if (b >= 0x80 || b == '_' || (b >= '0' && b <= '9') || ((b | 32) >= 'a' && (b | 32) <= 'z')) return byte_class_word;
    return byte_class_punct;
}

// Ensures room for need bytes, terminator included; Grows growable targets
static int text_editor_target_reserve(arb_text_editor_target* tar, size_t need) {
    if (need <= tar->capacity)  return 1;
    if (!tar->growable)         return 0;

    size_t capacity = tar->capacity > TEXT_EDITOR_INITIAL_CAPACITY ? tar->capacity : TEXT_EDITOR_INITIAL_CAPACITY;
    while (capacity < need) capacity *= 2;

    char* grown = realloc(tar->text, capacity);
    if (!grown) return 0;
    tar->text = grown; tar->capacity = capacity;
    return 1;
}

// Replaces [at, at + rm) with s[0, n); Room must be reserved
static void text_editor_target_replace(arb_text_editor_target* tar, size_t* len, size_t at, size_t rm, const char* s, size_t n) {
    memmove(tar->text + at + n, tar->text + at + rm, *len - at - rm + 1);
    memcpy(tar->text + at, s, n);
    *len = *len - rm + n;
    tar->invalid |= arb_invalidation_flag_text;
}

// Undo payload of a text edit; Followed by removed bytes, then inserted bytes
typedef struct text_editor_undo_op {
    arb_text_editor_target* target;             // Edited target, also undo source
    size_t                  at;                 // Edit byte position
    size_t                  removed;            // Removed bytes count
    size_t                  inserted;           // Inserted bytes count
} text_editor_undo_op;

// Undo: inserted bytes back to removed; Redo: removed back to inserted; Skipped if text diverged
static void text_editor_undo_apply(size_t bytes, const void* data, char undo) {
    // Validate payload
    text_editor_undo_op op;
    if (bytes < sizeof op) return;
    memcpy(&op, data, sizeof op);
    if (bytes != sizeof op + op.removed + op.inserted) return;

    arb_text_editor_target* tar = op.target;
    if (!tar || !tar->text) return;

    // Pick direction
    const char* removed  = (const char*)data + sizeof op;
    const char* inserted = removed + op.removed;
    const char* now      = undo ? inserted    : removed;
    const char* then     = undo ? removed     : inserted;
    size_t      now_n    = undo ? op.inserted : op.removed;
    size_t      then_n   = undo ? op.removed  : op.inserted;

    // Replace if text still holds expected bytes
    size_t len = strlen(tar->text);
    if (op.at + now_n > len || memcmp(tar->text + op.at, now, now_n)) return;   // Text diverged
    if (!text_editor_target_reserve(tar, len - now_n + then_n + 1))     return;   // No room, keep text intact
    text_editor_target_replace(tar, &len, op.at, now_n, then, then_n);
    tar->selection = (arb_text_range){.anchor = undo ? op.at : op.at + then_n, .head = op.at + then_n, .goal_x = -1};
}

// Pushes undo op replacing rm[0, rm_n) at position with ins[0, ins_n)
static void text_editor_undo_push(
    arb_text_editor_target* tar,
    size_t                  at,
    const char*             rm,
    size_t                  rm_n,
    const char*             ins,
    size_t                  ins_n,
    int                     is_merging
) {
    size_t bytes = sizeof(text_editor_undo_op) + rm_n + ins_n;
    char*  data  = malloc(bytes);
    if (!data) return;

    // Payload: op, removed bytes, inserted bytes
    text_editor_undo_op op = {.target = tar, .at = at, .removed = rm_n, .inserted = ins_n};
    memcpy(data,                    &op, sizeof op);
    memcpy(data + sizeof op,        rm,  rm_n);
    memcpy(data + sizeof op + rm_n, ins, ins_n);

    arb_injection_undo_push(text_editor_undo_apply, data, bytes, tar, is_merging);
    free(data);
}

// Replaces [at, at + rm) with s[0, n), pushing undo; Returns inserted bytes
// Insert is truncated at utf8 boundary if buffer can not hold it
static size_t text_editor_replace(
    const text_editor_storage*  stor,
    arb_text_editor_target*     tar,
    size_t*                     len,
    size_t                      at,
    size_t                      rm,
    const char*                 s,
    size_t                      n
) {
    // Truncate to room left
    size_t kept = *len - rm;
    if (!text_editor_target_reserve(tar, kept + n + 1)) {
        n = tar->capacity > kept + 1 ? tar->capacity - kept - 1 : 0;
        while (n && is_utf8_continuation(s[n])) n--;
    }
    if (!rm && !n) return 0;

    text_editor_undo_push(tar, at, tar->text + at, rm, s, n, stor->is_merging);
    text_editor_target_replace(tar, len, at, rm, s, n);
    return n;
}

// Replaces selection with s[0, n), caret after it
static void text_editor_insert(
    const text_editor_storage*  stor,
    arb_text_editor_target*     tar,
    size_t*                     len,
    const char*                 s,
    size_t                      n
) {
    size_t begin    = text_range_min(tar->selection);
    size_t end      = text_range_max(tar->selection);
    size_t inserted = text_editor_replace(stor, tar, len, begin, end - begin, s, n);
    tar->selection  = (arb_text_range){.anchor = begin + inserted, .head = begin + inserted, .goal_x = -1};
}

// Starts edit of kind; Same kind as last edit merges into its undo step
static void text_editor_begin_edit(text_editor_storage* stor, text_editor_edit kind) {
    stor->is_merging = kind != text_editor_edit_none && kind == stor->last_edit;
    stor->last_edit  = kind;
}

// Position after motion from pos; Uses laid caret stops (graphemes, visual lines) when layout is current, bytes otherwise
// Vertical motion reads and sets target goal x
static size_t text_editor_find_position(
    const arb_cache*            cache,
    const text_editor_storage*  stor,
    arb_text_editor_target*     tar,
    size_t                      len,
    size_t                      pos,
    text_editor_motion          motion,
    int                         dir
) {
    const arb_text_selection* sel  = &stor->selection;
    const char*               text = tar->text;

    // Caret rect; Zero height when stops are stale - text changed since last layout
    int x, y, height;
    arb_text_caret(cache, sel, pos, 0, &x, &y, &height);
    if (tar->invalid & invalidation_flag_bit_text) height = 0;

    switch (motion) {
        case text_editor_motion_char: {
            size_t p = height ? arb_text_caret(cache, sel, pos, dir, NULL, NULL, NULL) : pos;
            if (dir > 0 ? p > pos : p < pos) { pos = p; break; }

            // Stops did not move - step one code point
            if (dir > 0)      { if (pos < len) do pos++; while (pos < len && is_utf8_continuation(text[pos])); }
            else if (pos > 0) { do pos--; while (pos > 0 && is_utf8_continuation(text[pos])); }
        } break;

        case text_editor_motion_word: {
            // Skip spaces, then run of one class
            if (dir > 0) {
                while (pos < len && classify_byte(text[pos]) == byte_class_space) pos++;
                byte_class c = pos < len ? classify_byte(text[pos]) : byte_class_space;
                while (pos < len && classify_byte(text[pos]) == c) pos++;
            }
            else {
                while (pos > 0 && classify_byte(text[pos - 1]) == byte_class_space) pos--;
                byte_class c = pos ? classify_byte(text[pos - 1]) : byte_class_space;
                while (pos > 0 && classify_byte(text[pos - 1]) == c) pos--;
            }
        } break;

        case text_editor_motion_line_edge: {
            if      (height)  pos = arb_text_hit(cache, sel, dir > 0 ? ARB_INF_LENGTH : -ARB_INF_LENGTH, y);
            else if (dir > 0) while (pos < len && text[pos] != '\n') pos++;
            else              while (pos > 0 && text[pos - 1] != '\n') pos--;
        } break;

        case text_editor_motion_vertical: {
            if (!height) { pos = dir > 0 ? len : 0; break; }
            int* goal_x = &tar->selection.goal_x;
            if (*goal_x < 0) *goal_x = x > 0 ? x : 0;

            // Hit line above or below at goal x; No line further - go to text end
            size_t p = arb_text_hit(cache, sel, *goal_x, dir < 0 ? y - 1 : y + height);
            int    p_y;
            arb_text_caret(cache, sel, p, 0, NULL, &p_y, NULL);
            pos = p_y == y ? (dir < 0 ? 0 : len) : p;
        } break;

        case text_editor_motion_doc: { pos = dir > 0 ? len : 0; } break;
    }
    return utf8_snap(text, len, pos);
}

// Moves caret by motion; Without extend, horizontal char move collapses selection to its side
static void text_editor_move_caret(
    const arb_cache*            cache,
    text_editor_storage*        stor,
    arb_text_editor_target*     tar,
    size_t                      len,
    text_editor_motion          motion,
    int                         dir,
    int                         is_extending
) {
    arb_text_range* r        = &tar->selection;
    int             collapse = !is_extending && motion == text_editor_motion_char && r->anchor != r->head;
    size_t          pos      = collapse
        ? (dir < 0 ? text_range_min(*r) : text_range_max(*r))
        : text_editor_find_position(cache, stor, tar, len, r->head, motion, dir);

    if (motion != text_editor_motion_vertical) r->goal_x = -1;
    r->head = pos;
    if (!is_extending) r->anchor = pos;
    stor->last_edit = text_editor_edit_none;
}

// Erases selection, or span of motion when selection is empty
static void text_editor_erase(
    const arb_cache*            cache,
    text_editor_storage*        stor,
    arb_text_editor_target*     tar,
    size_t*                     len,
    text_editor_motion          motion,
    int                         dir
) {
    arb_text_range* r = &tar->selection;
    if (r->anchor == r->head) r->head = text_editor_find_position(cache, stor, tar, *len, r->head, motion, dir);
    text_editor_begin_edit(stor, text_editor_edit_erase);
    text_editor_insert(stor, tar, len, "", 0);
}

// Copies s[0, n) without control bytes; '\n' '\t' are dropped if typed, kept if multiline, else turned to spaces
// Returns malloc'ated copy, NULL on allocation failure
static char* text_editor_filter(const char* s, size_t n, int is_multiline, int is_typed, size_t* out_n) {
    char* out = malloc(n + 1);
    if (!out) return NULL;

    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n' || c == '\t') { if (!is_typed) out[w++] = is_multiline ? (char)c : ' '; }
        else if (c >= 0x20 && c != 0x7F) out[w++] = (char)c;   // Not C0 control, not DEL
    }
    *out_n = w;
    return out;
}

// Puts selected text on clipboard
static void text_editor_copy(const arb_text_editor_target* tar) {
    size_t begin = text_range_min(tar->selection);
    size_t end   = text_range_max(tar->selection);
    if (begin != end) arb_injection_clipboard_set(ARB_CLIPBOARD_TEXT, tar->text + begin, end - begin, 0);
}

// Replaces selection with filtered clipboard text
static void text_editor_paste(text_editor_storage* stor, arb_text_editor_target* tar, size_t* len, int is_multiline) {
    size_t      clip_n = 0;
    const char* clip   = arb_injection_clipboard_get(ARB_CLIPBOARD_TEXT, &clip_n);
    if (!clip) return;

    size_t n;
    char*  filtered = text_editor_filter(clip, clip_n, is_multiline, 0, &n);
    if (!filtered) return;

    text_editor_begin_edit(stor, text_editor_edit_none);
    text_editor_insert(stor, tar, len, filtered, n);
    free(filtered);
}

// Replaces selection with typed text; Each word starts a new undo step
static void text_editor_insert_typed(text_editor_storage* stor, arb_text_editor_target* tar, size_t* len, const char* text) {
    size_t n;
    char*  filtered = text_editor_filter(text, strlen(text), 0, 1, &n);
    if (filtered && n) {
        if (filtered[0] == ' ') stor->last_edit = text_editor_edit_none;
        text_editor_begin_edit(stor, text_editor_edit_type);
        text_editor_insert(stor, tar, len, filtered, n);
    }
    free(filtered);
}

// Handles press, drag, shift click and multi-click; Consumes left button when handled
static void text_editor_handle_mouse(
    text_editor_storage*                    stor,
    const arb_node_update_func_arguments*   args,
    const arb_text_editor_style*            stl,
    arb_text_editor_target*                 tar,
    size_t                                  len
) {
    const char*      text = tar->text;
    arb_cursor_state crr  = args->mutable->cursor;
    arb_cursor_state org  = args->original->cursor;
    arb_cursor_state prv  = args->previous->cursor;

    // Fresh press on editor, or drag continuing one
    int is_pressed = crr.left_down && !prv.left_down && args->hovered;
    int is_dragged = !is_pressed && stor->is_dragging && org.left_down;
    if (!org.left_down) stor->is_dragging = 0;
    if (!is_pressed && !is_dragged) return;

    args->mutable->cursor.left_down = 0;
    stor->blink_timer = 0;
    stor->last_edit   = text_editor_edit_none;

    // Drag or shift click - move head only
    size_t hit = utf8_snap(text, len, arb_text_hit(args->cache, &stor->selection, crr.position_x, crr.position_y));
    if (is_dragged || (args->original->typewriter.mods & arb_key_mod_shift)) {
        tar->selection.head   = hit;
        tar->selection.goal_x = -1;
        stor->is_dragging     = 1;
        return;
    }

    // Count clicks close in time and space
    int dx          = crr.position_x - stor->click_x;
    int dy          = crr.position_y - stor->click_y;
    int is_repeated = stor->click_count && stor->click_timer < TEXT_EDITOR_MULTI_CLICK_TIME
        && dx * dx + dy * dy < TEXT_EDITOR_MULTI_CLICK_RADIUS * TEXT_EDITOR_MULTI_CLICK_RADIUS;
    stor->click_count = is_repeated ? stor->click_count + 1 : 1;
    stor->click_timer = 0;
    stor->click_x     = crr.position_x;
    stor->click_y     = crr.position_y;

    // Select by click count: caret, word, line (everything if single line)
    size_t begin = hit, end = hit;
    if (stor->click_count == 2) {
        size_t     p = hit < len || !hit ? hit : hit - 1;
        byte_class c = p < len ? classify_byte(text[p]) : byte_class_space;
        begin = end = p;
        while (begin > 0 && text[begin - 1] != '\n' && classify_byte(text[begin - 1]) == c) begin--;
        while (end < len && text[end]       != '\n' && classify_byte(text[end])       == c) end++;
    }
    else if (stor->click_count >= 3 && stl->multiline) {
        while (begin > 0 && text[begin - 1] != '\n') begin--;
        while (end < len && text[end]       != '\n') end++;
        if (end < len) end++;
    }
    else if (stor->click_count >= 3) { begin = 0; end = len; }

    tar->selection    = (arb_text_range){.anchor = begin, .head = end, .goal_x = -1};
    stor->is_dragging = stor->click_count == 1;
}

// Handles frame key and text events; Focused editor consumes keyboard
static void text_editor_handle_keys(
    text_editor_storage*                    stor,
    const arb_node_update_func_arguments*   args,
    const arb_text_editor_style*            stl,
    arb_text_editor_target*                 tar,
    size_t*                                 len
) {
    const arb_cache*            cache = args->cache;
    const arb_typewriter_state* kb    = &args->mutable->typewriter;
    for (size_t i = 0; i < kb->events_count; i++) {
        const arb_key_event* e = &kb->events[i];
        stor->blink_timer = 0;

        // Text event
        if (!e->key) { if (e->text) text_editor_insert_typed(stor, tar, len, e->text); continue; }

        // Modifiers pick motion units
        int is_extending = (e->mods & arb_key_mod_shift)    != 0;
        int is_shortcut  = (e->mods & arb_key_mod_shortcut) != 0;
        text_editor_motion step = e->mods & arb_key_mod_word ? text_editor_motion_word
                                : is_shortcut                ? text_editor_motion_line_edge
                                :                              text_editor_motion_char;
        text_editor_motion vert = !stl->multiline || is_shortcut ? text_editor_motion_doc : text_editor_motion_vertical;
        text_editor_motion edge = is_shortcut ? text_editor_motion_doc : text_editor_motion_line_edge;

        // Shortcuts
        if (is_shortcut) switch (e->key) {
            case 'A': {
                tar->selection  = (arb_text_range){.anchor = 0, .head = *len, .goal_x = -1};
                stor->last_edit = text_editor_edit_none;
            } continue;
            case 'C': { text_editor_copy(tar); } continue;
            case 'X': {
                text_editor_copy(tar);
                text_editor_begin_edit(stor, text_editor_edit_none);
                text_editor_insert(stor, tar, len, "", 0);
            } continue;
            case 'V': { text_editor_paste(stor, tar, len, stl->multiline); } continue;
        }

        // Motions and edits
        switch (e->key) {
            case arb_key_left:      { text_editor_move_caret(cache, stor, tar, *len, step, -1, is_extending); } break;
            case arb_key_right:     { text_editor_move_caret(cache, stor, tar, *len, step, +1, is_extending); } break;
            case arb_key_up:        { text_editor_move_caret(cache, stor, tar, *len, vert, -1, is_extending); } break;
            case arb_key_down:      { text_editor_move_caret(cache, stor, tar, *len, vert, +1, is_extending); } break;
            case arb_key_home:      { text_editor_move_caret(cache, stor, tar, *len, edge, -1, is_extending); } break;
            case arb_key_end:       { text_editor_move_caret(cache, stor, tar, *len, edge, +1, is_extending); } break;
            case arb_key_backspace: { text_editor_erase(cache, stor, tar, len, step, -1); } break;
            case arb_key_delete:    { text_editor_erase(cache, stor, tar, len, step, +1); } break;
            case arb_key_enter: {
                if (!stl->multiline) break;
                text_editor_begin_edit(stor, text_editor_edit_none);
                text_editor_insert(stor, tar, len, "\n", 1);
            } break;
            case arb_key_tab: {
                if (!stl->multiline) break;
                text_editor_begin_edit(stor, text_editor_edit_type);
                text_editor_insert(stor, tar, len, "\t", 1);
            } break;
            case arb_key_escape:    { tar->selection.anchor = tar->selection.head; } break;
        }
    }
    args->mutable->typewriter.events_count = 0;
}

static void text_editor_update(const arb_node_update_func_arguments* args) {
    const arb_text_editor_data* dat  = args->node_data;
    text_editor_storage*        stor = args->storage_data;
    if (!dat || !dat->target || !dat->style || !stor) return;

    const arb_text_editor_style* stl = dat->style;
    arb_text_editor_target*      tar = dat->target;

    // Growable target may start without buffer
    if (!tar->text && tar->growable) {
        tar->text = calloc(1, TEXT_EDITOR_INITIAL_CAPACITY);
        if (tar->text) tar->capacity = TEXT_EDITOR_INITIAL_CAPACITY;
    }

    // Focus on fresh press reaching this editor, lose it on any other press
    arb_cursor_state crr = args->mutable->cursor;
    arb_cursor_state org = args->original->cursor;
    arb_cursor_state prv = args->previous->cursor;
    if (org.left_down && !prv.left_down) stor->is_focused = crr.left_down && args->hovered;
    if (!stor->is_focused) stor->last_edit = text_editor_edit_none;    // Typing after refocus starts a new undo step

    // Edit while focused
    if (stor->is_focused && tar->text) {
        size_t len = strlen(tar->text);
        tar->selection.anchor = utf8_snap(tar->text, len, tar->selection.anchor);
        tar->selection.head   = utf8_snap(tar->text, len, tar->selection.head);

        stor->click_timer += args->delta_time;
        stor->blink_timer += args->delta_time;
        while (stor->blink_timer >= TEXT_EDITOR_BLINK_PERIOD) stor->blink_timer -= TEXT_EDITOR_BLINK_PERIOD;

        text_editor_handle_mouse(stor, args, stl, tar, len);
        text_editor_handle_keys (stor, args, stl, tar, &len);
    }
    else stor->is_dragging = 0;

    // Fill storage for children: selection, text, gate
    if (stor->text_data.text != tar->text || stor->text_data.style != stl->text) tar->invalid |= arb_invalidation_flag_text;
    stor->selection = (arb_text_selection){
        .ranges      = &tar->selection,
        .count       = 1,
        .highlight   = stor->is_focused ? stl->highlight : NULL,
        .caret       = stor->is_focused && stor->blink_timer < TEXT_EDITOR_BLINK_PERIOD * 0.5f ? stl->caret : NULL,
        .caret_width = stl->caret_width,
    };
    stor->text_data    = (arb_text_data){.selection = &stor->selection, .style = stl->text, .text = tar->text};
    stor->invalidation = (arb_invalidation_data){.flag_consumable_ptr = &tar->invalid};
}

static const arb_type text_editor_type = {
    ARB_TYPE_OVERLAY_INIT,
    .position = arb_overlay_position_func,
    .update   = text_editor_update
};

const arb_node arb_text_editor_structure[] = {
    ARB_NODE(arb_storage_type, arb_flag_none, sizeof(text_editor_storage)),
    // Input taking entire given space, fills storage from instance
    ARB_NODE(text_editor_type, arb_flag_ignore_max_width | arb_flag_ignore_max_height | arb_flag_instanced_data, 0),
    // Gate - only edits rebuild text, selection is drawn over cache
    ARB_NODE(arb_invalidation_type, arb_flag_storaged_data, offsetof(text_editor_storage, invalidation)),
    // Text at top-left of editor
    ARB_NODE(arb_align_type, arb_flag_ignore_max_width | arb_flag_ignore_max_height, &(arb_align_data){
        .horizontal_align = 0,
        .vertical_align   = 0
    }),
    ARB_NODE(arb_text_type, arb_flag_storaged_data, offsetof(text_editor_storage, text_data)),
    ARB_LAST
};

#endif