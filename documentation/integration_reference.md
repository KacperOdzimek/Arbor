# Arbor UI — Integration Reference

This document specifies how a host application drives Arbor, supplies the
functions Arbor needs from it, and consumes its output. A complete OpenGL
4.3 host is available in `examples/engine/main.c`, with its shaders in
`examples/shaders`.

## 1. Transforms

UI element placement is described using the `arb_mat3x2` type: a 3x3
homogeneous transform matrix with its lower row omitted, since it is always
`[0, 0, 1]`. The type is laid out to match the GLSL `mat3x2` ABI and can be
uploaded to the GPU directly, without conversion.

The identity matrix:

```
1 0 0
0 1 0
[cut]
```

represents a box spanning the entire screen. All other UI element transforms
are derived from this root transform through a sequence of translation and
scale operations. `arb_mat3x2_identity`, `arb_mat3x2_offset` and
`arb_mat3x2_scale` are provided for this.

The vertical axis is Y+: increasing the vertical offset (matrix column 3, row 2) moves content upward.

## 2. Cache

Node layout and measurement state is stored inside an `arb_cache`:

```c
arb_cache* arb_create_cache();
void arb_free_cache(arb_cache*);
```

`arb_create_cache` returns `NULL` if allocation fails.

The cache is advanced once per frame with:

```c
arb_status arb_cache_update(
    arb_cache*          cache,
    const arb_node*     root,
    int                 resolution_x,
    int                 resolution_y,
    arb_input_state     input_state,
    float               delta_time,
    arb_requests*       out_requests
);
```

- **root** — the top node of the UI tree for this cache.
- **resolution_x** / **resolution_y** — the screen size in pixels. If either
  is `<= 0` (e.g. a minimized window), nothing is updated and
  `out_requests` is empty.
- **input_state** — the frame's input, see *Input*.
- **delta_time** — time in seconds since the last frame, passed to every
  node callback.
- **out_requests** — receives the frame's requests, see *Upload Access*.

```c
typedef enum arb_status {
    arb_status_okay,
    arb_status_allocation_failed,   // Allocation failed
} arb_status;
```

On `arb_status_allocation_failed`, the update was aborted and
`out_requests` is empty; the host may present its previous frame again.

```c
arb_status arb_cache_free_all_text(
    arb_cache*          cache,
    arb_requests*       out_requests
);
```

`arb_cache_free_all_text` returns, in `out_requests`, a free request for
every text allocation the cache holds; all other fields are empty. Text is
laid out again on the next update. `arb_free_cache` releases text without
reporting it, so call `arb_cache_free_all_text` first if the host needs to
release the GPU side of the text.

## 3. Input

```c
typedef struct arb_input_state {
    arb_cursor_state        cursor;             // Cursor input
    arb_typewriter_state    typewriter;         // Typewriter input
} arb_input_state;

typedef struct arb_cursor_state {
    int                     left_down,  right_down;
    int                     position_x, position_y;
    float                   scroll_delta;               // Vertical wheel; Positive scrolls toward content start (up)
    float                   scroll_delta_horizontal;    // Horizontal wheel or tilt; Positive scrolls toward content start (left)
} arb_cursor_state;
```

`position_x`/`position_y` are pixels from the top-left corner of the screen,
in the same pixels as the resolution (scale them on HiDPI displays). Scroll
deltas are the wheel movement of this frame.

```c
typedef struct arb_typewriter_state {
    uint32_t                mods;               // Currently held arb_key_mod flags
    size_t                  events_count;       // Events count
    const arb_key_event*    events;             // Frame key and text events, in order, including key repeats
} arb_typewriter_state;

typedef struct arb_key_event {
    uint32_t                key;                // arb_key or uppercase ASCII; 0 for text event
    uint32_t                mods;               // arb_key_mod flags
    const char*             text;               // Text event NULL-terminated utf8, typed characters
} arb_key_event;
```

1. A *key event* has `key` set: printable keys are their uppercase ASCII
   (`'A'`, `'1'`), and special keys are `arb_key` values (`arb_key_left`,
   `arb_key_backspace`, `arb_key_enter`, ...), starting at `256`.
2. A *text event* has `key == 0` and `text` pointing to the typed
   characters as terminated UTF-8.
3. Modifiers describe meaning, not physical keys. The platform layer maps
   them: `arb_key_mod_shortcut` is Ctrl on Windows/Linux and Cmd on macOS;
   `arb_key_mod_word` is Ctrl on Windows/Linux and Alt on macOS.
4. Events only need to stay valid during the `arb_cache_update` call.

## 4. Multithreading & Synchronization

`arb_cache` owns all mutable UI state: layout results, text GPU handles and
storage blocks all live inside the cache instance.

- A single `arb_cache` is not internally synchronized. Concurrent calls to
  `arb_cache_update` on the same cache, or concurrent access to a
  previously returned `arb_requests` from another thread, is undefined
  behavior. The host must serialize all access to a given cache — for
  example, by confining a cache to a single thread, or by guarding it with
  an external lock.
- Independent `arb_cache` instances do not share state and can be updated
  concurrently on separate threads without synchronization against each
  other, as long as the host's injection functions (see *Text Layout*,
  *Clipboard* and *Undo*) are safe to call concurrently.
- Arbor is only internally hermetic: it guarantees consistency of the state
  it owns (the cache), not of anything reached through it. Instance
  pointers, update and transform callbacks, button callbacks and injection
  functions all execute synchronously during `arb_cache_update`, but if any
  of them read or write application-owned state (for example, a payload
  pointed to by `arb_button_target`, or a global counter incremented by
  `on_clicked`), the host is responsible for synchronizing that state
  itself. Arbor's guarantees stop at the boundary of the cache; anything a
  callback touches outside it is the host's concern.

## 5. Upload Access

```c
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
```

`minimum_*`/`maximum_*` are the root node's measured size, usable as window
size limits.

The `arb_requests` returned from `arb_cache_update` contains pointers into render lists owned by the cache.
These pointers must not be freed by the caller, but may be read.
They remain valid only until the next call to `arb_cache_update` on the same cache — after that call, all previously returned pointers are invalidated and must not be dereferenced.

Each `arb_cache_update` call is expected to be followed by, in order:

1. Free GPU resources for `text_free_requests`.
2. Allocate GPU resources for and upload `text_alloc_requests`.
3. Upload `clipboxes_requests` and `draws_requests`.
4. Issue rendering.

Arbor does not mandate a specific renderer architecture beyond this
ordering. Section 13 documents a valid implementation approach.

## 6. Text Layout

```c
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
```

This injection function must be implemented by the host application. It is
called only when a text node needs layout. It must return a
`malloc`-allocated array of laid-out glyphs, in an application-defined
structure suited to the host's rendering system. Arbor takes ownership of
the array and releases it with `free` on the next update.

- **length** — the number of bytes of `text_data->text` to lay out. The text
  is not necessarily terminated within `length`, so the function must never
  read past it.
- **width_constrain** — the width to wrap the text block to, `0` for
  unlimited.

> The current implementation always passes `width_constrain = 0`, so text
> is never wrapped by Arbor.

If no glyphs are returned, the text is treated as 0×0.

An example of glyph structure:

```c
typedef struct gpu_glyph {
    uv_2d   atlas_position;     // Font texture region
    float   off_x,  off_y;      // Top left offset
    float   size_x, size_y;     // Pixel size
} gpu_glyph;
```

Glyphs must be defined in pixel space. This is required so that already
laid-out, unwrapped text remains valid across a window resize.

### 6.1 Caret Stops

Caret stops are requested only for texts with a selection (`out_stops` is
not `NULL`). They are what text selection drawing and the
`arb_text_hit`/`arb_text_caret` queries work on.

```c
typedef struct arb_text_stop {
    size_t          byte;       // Byte offset in laid text
    int             x, y;       // Caret top, pixels from text top-left
    int             height;     // Line height pixels
} arb_text_stop;
```

1. A stop must be emitted at every grapheme boundary of every visual line,
   including the line start and the line end (before `'\n'`).
2. Stops must be sorted by `byte`, with lines from top to bottom.
3. There must always be at least one stop; an empty text has one at byte
   `0`, `x = 0`, `y = 0`.
4. The array is `malloc`-allocated; Arbor takes ownership of it.

Unlike glyph offsets, stop coordinates are measured from the text's
top-left corner, with y growing down.

## 7. Text GPU Allocation

Storage of per-text-node GPU buffer handles is the responsibility of
`arb_cache`. Following a cache update, the host may receive
`arb_text_alloc_request` entries:

```c
typedef struct arb_text_alloc_request {
    void**      text_pointer_out;   // Storage variable for text handle
    size_t      glyphs_count;       // Text layout injection emitted glyphs count
    void*       glyphs;             // Text layout injection emitted glyphs
} arb_text_alloc_request;
```

`glyphs` is the array previously returned by `arb_injection_text_layout`,
and is therefore in the application-defined glyph format. `text_pointer_out`
points at a `void*` slot owned by the cache, reserved to hold the
renderer-side handle for this text allocation.

A minimal handling loop:

```c
for req in access.text_alloc_requests:
    *req.text_pointer_out = gpu_create_buffer(req.glyphs_count * sizeof(glyph))
    gpu_upload(*req.text_pointer_out, req.glyphs)
```

An implementation may instead subpartition a single shared glyph buffer:

```c
for req in access.text_alloc_requests:
    *req.text_pointer_out = find_suitable_partition(buffer, req.glyphs_count)
    gpu_upload_partition(buffer, *req.text_pointer_out, req.glyphs)
```

## 8. Text GPU Free

When a text allocation becomes outdated or unused and the cache reclaims
it, the host receives an `arb_text_free_request`:

```c
typedef struct arb_text_free_request {
    void*       text_pointer;       // Renderer emitted pointer at text_alloc_request
} arb_text_free_request;
```

`text_pointer` is the same value the host previously wrote when handling the
corresponding `arb_text_alloc_request`. The host is responsible for
releasing the associated buffer or partition:

```c
for req in access.text_free_requests:
    gpu_free_buffer(req.text_pointer);
    // or
    free_partition(req.text_pointer);
```

## 9. Clipboxes

```c
typedef struct arb_clipbox_request {
    arb_mat3x2  transform;          // Clipbox transform
    int         parent;             // Parent clipbox; -1 if none
} arb_clipbox_request;
```

Clipboxes may be stored in a single SSBO. Draw requests reference clipboxes
by index `[0, clipboxes_count)`. Clipboxes nest: `parent` is the index of
the enclosing clipbox, and content is visible only inside its clipbox and
every parent up the chain.

## 10. Draw Items

```c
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
```

Each entry describes a single draw call. Draw requests are pre-sorted in
drawing order, see *Depth*. `layout` is the drawn node's layout state,
for sizes in pixels (e.g. to scale rounding); it is valid as long as the
requests are.

For text draw requests (`is_box_not_text == 0`), `text.pointer` is the same
storage slot populated during the corresponding `arb_text_alloc_request`,
and can be dereferenced to retrieve the buffer/partition handle for
rendering. It holds `NULL` for a text with no glyphs. The style fields are
copied from the node's `arb_text_style`.

Text selection highlights and carets arrive as ordinary box requests:
highlights just before their text, carets just after it.

## 11. Clipboard

```c
#define ARB_CLIPBOARD_TEXT "text/plain;charset=utf-8"

void arb_injection_clipboard_set(const char* format, const void* data, size_t bytes, int append);
const void* arb_injection_clipboard_get(const char* format, size_t* bytes);
```

These injection functions must be implemented by the host application.
Clipboard data may be of any format, identified by a MIME type; Arbor
itself currently uses only `ARB_CLIPBOARD_TEXT`.

- **arb_injection_clipboard_set** — puts `bytes` bytes of `data` on the
  clipboard. The data is not terminated and must be copied. `append == 0`
  replaces the clipboard content; `append == 1` adds another format of the
  same content.
- **arb_injection_clipboard_get** — returns the clipboard content in
  `format` and writes its size to `bytes`, or returns `NULL` if not
  available. The result must stay valid until the next clipboard call or
  `arb_cache_update`; text need not be terminated.

## 12. Undo

```c
typedef void(arb_undo_func_signature)(size_t bytes, const void* data, char undo);
typedef arb_undo_func_signature* arb_undo_func;

void arb_injection_undo_push(
    arb_undo_func   apply,      // Call with copied data to undo or redo
    const void*     data,       // Payload, valid only during push; Plain bytes - copy to memory of any alignment
    size_t          bytes,      // Payload size
    const void*     source,     // Changed object identity (editor target, slider value); Never dereference
    int             merge       // Same step as previous op - honor only if stack top has same source
);
```

This injection function must be implemented by the host application, which
owns the undo/redo stack and the keys that drive it. Arbor pushes an
operation for every undoable change (currently, every
`arb_text_editor_structure` edit).

1. The host must copy `bytes` bytes of `data`; the pointer is valid only
   during the call.
2. To undo an operation the host calls `apply(bytes, copy, 1)`; to redo it,
   `apply(bytes, copy, 0)`.
3. `merge` asks to join this operation with the previous one into a single
   undo step. The host honors it only if the operation on top of the stack
   has the same `source`.
4. `source` identifies the changed object and must never be dereferenced.
   Operations reference their sources, so the host must keep them alive
   while the operations are stored, or drop the operations first.
5. Pushing a new operation is expected to drop the redo part of the stack.

The example host implements this stack in `examples/engine/main.c`.

## 13. Single Draw Call Rendering

The full upload access can be rendered in a single draw call. A reference
implementation, with accompanying shaders, is available at:

- `examples/engine/main.c` and `examples/shaders` in this repository
- https://github.com/KacperOdzimek/Compages/blob/main/include/compages/rendering/arbor_rendering.h
- https://github.com/KacperOdzimek/Compages/tree/main/shaders/glsl/arbor_rendering

The following supporting types can be defined:

```c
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
```

One `gpu_instance` is emitted per box and per glyph. All glyphs are stored
in a single subpartitioned buffer, addressable by index. Boxes emit an
instance with `glyph == -1`.

One `gpu_draw_item` is emitted per `arb_draw_request`, populated from that
request's data. Textures are accessed in a bindless model, also by index.

Given this data, a vertex shader can implement:

- Access the draw item via instance index.
- Transform the quad according to the draw item.
- If `glyph != -1`:
  - Access the glyph via instance index.
  - Transform the quad further according to the glyph transform.
- Output position and clipbox index.

And a fragment shader:

- Access the clipbox via clipbox index.
- Discard the fragment if the interpolated position falls outside the
  clipbox.
- Repeat with the clipbox's `parent`, until `-1`.
- Otherwise output color.

## 14. Depth

Draw requests are pre-sorted by `depth_index`, from greatest to smallest,
and are meant to be drawn in this order: content with a smaller depth index
covers content with a greater one. `depth_index` can therefore be ignored
for ordering purposes. Requests of equal depth keep their tree order, a
parent before its children and earlier siblings first.

Input follows the same order: boxes with a smaller depth index receive
input first.

## 15. Clipboxing

Clipboxes must be evaluated in the fragment shader to clip content
precisely — for example, scrollbox contents. Discarding at the vertex
stage is not sufficient for this purpose.
