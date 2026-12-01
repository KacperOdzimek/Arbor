# Arbor UI — Contents Reference

This is a catalog of all node flags, node types, and predefined structures in Arbor.

## 1. Node Flags

| Flag | Effect |
|---|---|
| `arb_flag_none` | No flags |
| `arb_flag_variable_data` | Data is variable + offset, see `arb_variable_type` |
| `arb_flag_instanced_data` | Data is instance + offset, see `arb_instance_type` |
| `arb_flag_storaged_data` | Data is storage + offset, see `arb_storage_type` |
| `arb_flag_indirected_data` | After the flags above, data is read through one more pointer |
| `arb_flag_ignore_min_width` | Min width of this node is set to 0 |
| `arb_flag_ignore_min_height` | Min height of this node is set to 0 |
| `arb_flag_ignore_max_width` | Max width of this node is set to inf |
| `arb_flag_ignore_max_height` | Max height of this node is set to inf |
| `arb_flag_set_max_to_min_width` | Sets max width to min width, after the ignore flags |
| `arb_flag_set_max_to_min_height` | Sets max height to min height, after the ignore flags |
| `arb_flag_clipbox` | Children of this node are clipped to its boundary at render, and only receive input inside it |
| `arb_flag_pink_box` | Renders a pink box in the node's boundary, for debugging |

The data source flags are checked in the order variable, instance, storage;
only the first one set is used. See the design reference, *Pulling Data*.

## 2. Architectural Node Types

These implement tree structure and state mechanisms rather than anything
visible on screen.

### `arb_instance_type`
Sets the current instance pointer for its subtree. Data is a pointer (or
offset) to an arbitrary instance struct; nodes below can pull fields out of
it with `arb_flag_instanced_data`. Single child. No data struct of its own
— `ARB_INST(ptr)` is the shortcut. Node identity is *(node, instance)*; an
identity reached twice in a frame is skipped with its subtree. See the
design reference, *Instancing*.

### `arb_storage_type`
Opens an owned, cache-persistent block of `(uint64_t)data` bytes for its
subtree. Nodes below read/write fields in it with `arb_flag_storaged_data`.
Single child. Data is just the byte size to allocate (e.g.
`sizeof(button_storage)`). The block is zeroed on first allocation, and
again when the node returns after a frame of absence from the tree. See the
design reference, *Storage*.

### `arb_invalidation_type`
A relayout gate: the subtree below only reruns the layout stages named by
its dirty flags; otherwise last frame's layout is reused. Single child.

```c
typedef struct arb_invalidation_data {
    const arb_invalidation_flag*    flag_always_ptr;        // null-able
    arb_invalidation_flag*          flag_consumable_ptr;    // null-able
} arb_invalidation_data;
```

`flag_always_ptr` is read every frame and never written; `flag_consumable_ptr`
is reset to `arb_invalidation_flag_none` after the frame's layout.
`arb_invalidation_flag` values (`text`, `width_measure`, `width_distribute`,
`height_measure`, `height_distribute`, `position`, `none`, `all`) are
ordered by pipeline stage — triggering an earlier one cascades through
every later stage. Nodes appearing, disappearing or changing children count
are detected without a flag; reordering children that were all present last
frame is not. See the design reference, *Invalidation*.

### `arb_indirect_type`
Points to a separate branch (another `arb_node[]`), letting an array-child
type reach multiple children, or letting a prefab expose a slot for
caller-supplied content. Data is a pointer to that branch's first node, or
`NULL` to skip. `ARB_IDIR(array)` and `ARB_ELEM(...)` are the shortcuts for
named and inlined branches respectively.

### `arb_variable_type`
Stores its data to a cache-local variable for its subtree, propagating
down-tree only. Descendant nodes can then read that value as their own data
source with `arb_flag_variable_data`, the same offset mechanism instancing
and storage use. Single child. See the design reference, *Variable*.

## 3. Rendering Node Types

### `arb_depth_type`
Offsets the subtree's depth index. Content with a smaller depth index is
drawn over, and receives input before, content with a greater one. Single
child.

```c
typedef struct arb_depth_data {
    short depth_change;
} arb_depth_data;
```

### `arb_box_type`
The rectangular render primitive. Single child. A box with `NULL` data is
not drawn.

```c
typedef struct arb_box_data {
    arb_color   tint;       // Box color
    const char* image;      // Image name/path, may be NULL
    float       rounding;   // Pixel corner rounding radius
    uint32_t    shader;     // Shader effect index
} arb_box_data;
```

### `arb_text_type`
The text render primitive. Single child. Its size is the size of the laid
out text, as returned by `arb_injection_text_layout`. Styling (size, font,
tint, shader) is factored into a separate `arb_text_style` struct,
referenced by pointer, so many text nodes can share one style.

```c
typedef struct arb_text_style {
    unsigned int    size;       // Font size
    const char*     font;       // Font name/path
    arb_color       tint;       // Text color modifier
    uint32_t        shader;     // Shader effect index
} arb_text_style;

typedef struct arb_text_data {
    const arb_text_selection* selection; // Selection; Null-able, only texts with selection can be queried
    const arb_text_style*   style;      // Text style; Must not be NULL
    const char*             text;       // Text pointer
    size_t                  peek;       // Max bytes read from text (stops earlier at '\0'); 0 = unlimited
} arb_text_data;
```

Outside of any `arb_invalidation_type` gate, a text is laid out again every
frame. Under a gate, it is laid out again only when the gate is flagged
with `arb_invalidation_flag_text` — so changing the text in place behind the
same pointer requires flagging the gate. `arb_text_view_structure` and
`arb_text_editor_structure` manage such a gate for you.

A text may carry a *selection*: ranges drawn as highlight boxes below the
text and caret boxes above it. The selection is drawn over the cached
layout, so changing it never invalidates text layout.

```c
// Selection range; anchor == head is a plain caret
typedef struct arb_text_range {
    size_t          anchor;     // Fixed end
    size_t          head;       // Moving end, caret
    int             goal_x;     // Sticky x for vertical moves, -1 if none
} arb_text_range;

typedef struct arb_text_selection {
    const arb_text_range*   ranges;         // Sorted, non-overlapping
    size_t                  count;          // Ranges count
    size_t                  offset;         // Ranges position of text[0]; For texts split into segments
    const arb_box_data*     highlight;      // Selected text box; Null-able
    const arb_box_data*     caret;          // Caret box; Null-able
    int                     caret_width;    // Caret pixel width
} arb_text_selection;
```

Texts with a selection can be queried from update functions. A text is
identified by its selection pointer, as rendered last frame; positions are
in selection range space (byte offsets plus `offset`), and coordinates are
screen pixels.

```c
// Caret position nearest to point
size_t arb_text_hit(const arb_cache* cache, const arb_text_selection* selection, int x, int y);

// Caret position `step` caret stops away from pos (0 - pos itself); Out caret rect, Null-able
// Out height is 0 if text was not rendered last frame
size_t arb_text_caret(const arb_cache* cache, const arb_text_selection* selection, size_t pos, int step, int* x, int* y, int* height);
```

Caret positions come from the caret stops emitted by
`arb_injection_text_layout`, which are only requested for texts with a
selection, so static texts pay nothing for them.

## 4. Layout Node Types

### `arb_overlay_type`
Stacks children on top of one another — first child deepest, rendered
first. No data. Array children.

### `arb_padding_type`
Insets its single child by a flexible amount on each side.

```c
typedef struct arb_padding_data {
    arb_length left, right, top, bottom;
} arb_padding_data;
```

`ARB_PADD(value)` is the shortcut for a fixed padding of `value` pixels on
all four sides (`{value, value, 0}` each).

### `arb_row_type`
Lays children left to right. Array children.

```c
typedef struct arb_row_data {
    float           vertical_align;     // 0 - align top,  0.5 - align center, 1.0 - align bottom, other values also work
    arb_length      spacing;            // spacing between children
} arb_row_data;
```

### `arb_column_type`
Lays children top to bottom. Array children.

```c
typedef struct arb_column_data {
    float           horizontal_align;   // 0 - align left,  0.5 - align center, 1.0 - align right, other values also work
    arb_length      spacing;            // spacing between children
} arb_column_data;
```

`ARB_EPS_FLEX` is an infinitely small flex, useful for spacing that should
collapse first.

### `arb_sizebox_type`
Overwrites selected width/height fields during layout with fixed values,
regardless of what the child would otherwise measure. Single child.

```c
typedef struct arb_sizebox_data {
    arb_sizebox_overwrite_flag  flag;
    arb_length                  width;
    arb_length                  height;
} arb_sizebox_data;
```

`flag` selects which of the six sub-fields (`arb_sizebox_overwrite_width_min`,
`_width_max`, `_width_flex`, `_height_min`, `_height_max`, `_height_flex`)
are overwritten; `arb_sizebox_overwrite_all_width`,
`arb_sizebox_overwrite_all_height`, and `arb_sizebox_overwrite_all` are
provided as combined masks.

### `arb_align_type`
Aligns content within the space this node is given, applied in the
position pass. Single child. Intended to be paired with
`arb_flag_ignore_max_width`/`height` on this node so there is spare space
to align within.

```c
typedef struct arb_align_data {
    float vertical_align;   // 0 - align top,  0.5 - align center, 1.0 - align bottom, other values also work
    float horizontal_align; // 0 - align left,  0.5 - align center, 1.0 - align right, other values also work
} arb_align_data;
```

## 5. Input Node Types

These add input handling to a subtree without writing a new `arb_type`.

### `arb_input_handle_type`
Sets the `arb_node_update_func` callback that descendant
`arb_input_call_type` nodes will invoke. Data is that function pointer.
Single child.

### `arb_input_call_type`
Creates an actual hit-testable input box, which calls back into the
nearest enclosing `arb_input_handle_type`'s callback in the next frame's
update pass, with this node's data and storage. Single child. See the types
reference, *Input and Logic*.

## 6. Transform Node Types

The render-side counterpart to the input handle/call pair, for adding
transform logic to a subtree without a new `arb_type`.

### `arb_transform_handle_type`
Sets the `arb_node_transform_func` callback used by descendant
`arb_transform_call_type` nodes. Data is that function pointer. Single
child.

### `arb_transform_call_type`
Creates a transform box that invokes the nearest enclosing
`arb_transform_handle_type`'s callback during the render pass, with this
node's data and storage. Single child.

## 7. Predefined Structures

Complete, ready-to-instance node structures, built from the types above.
Use them in this pattern:

```c
// Set instance to structure data
ARB_INST(&(arb_structure_data){
    ...
}),
// Enter structure
ARB_IDIR(arb_structure)
```

Each structure keeps its private state in storage, so the instance pointer
is also its identity: two uses of one structure need two different
instance structs.

### `arb_button_structure`
Combines storage (pressed/idle state), the input system, and instancing
(caller styling and callbacks) into a clickable box that wraps arbitrary
caller content. Fills all given space (`flex = 1`, `max = inf`). Styling
and callbacks/payload are split into their own `style`/`target` structs,
each referenced by pointer, so many buttons can share one style or one
target independently:

```c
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
```

`on_clicked`/`on_released`/`on_held` are each `void(*)(void* payload)`,
called with `target->payload`; each may be `NULL`. `child` is spliced in via
an instanced, indirected indirect node, so a button can wrap a label, an
icon, or any other branch. A press on the button is consumed, so nodes
below it do not see it.

### `arb_vertical_scrollbox_structure` / `arb_horizontal_scrollbox_structure` / `arb_biaxial_scrollbox_structure`
Scrollable, clipping containers. All three fill all given space
(`flex = 1`, `max = inf`) and share one data shape:

```c
typedef struct arb_scrollbox_style {
    const arb_box_data*             default_style;      // Scrollbox handle style when not touched
    const arb_box_data*             hovered_style;      // Scrollbox handle style when hovered
    const arb_box_data*             pressed_style;      // Scrollbox handle style when pressed
} arb_scrollbox_style;

typedef struct arb_scrollbox_data {
    const arb_scrollbox_style*      style;              // Scrollbox style pointer; Must not be NULL
    const arb_node*                 child;              // Scrollbox scrolled child
} arb_scrollbox_data;
```

The three style fields (inside `style`) describe the scrollbar handle in its
idle, hovered, and pressed states; `child` is the scrolled content, injected
the same way as the button's, and placed at the top-left of the scrollbox.
The handle is 16 pixels thick, covers the visible fraction of its track,
and is hidden when there is no content.

- **vertical** — content scrolls on y, handle on the right. The vertical
  wheel scrolls it.
- **horizontal** — content scrolls on x, handle at the bottom. Both wheels
  scroll it.
- **biaxial** — content scrolls on both axes, handles on the right and at
  the bottom. The vertical wheel scrolls y, the horizontal wheel scrolls x.

Dragging a handle needs a fresh press on it, and moves the content by the
cursor travel scaled to the content length.

### `arb_float_slider_structure`
A draggable, scroll-adjustable fill-slider bound to a `float` target,
combining storage (drag state and current style), the input system (drag
and scroll-wheel handling), and the transform system (scaling the visual
fill to the current value). Fills all given space (`flex = 1`, `max = inf`).

```c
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
```

Dragging (or the vertical wheel, unless `is_scroll_disabled`) moves
`*target->target` between `target->min` and `target->max`; the slider's own
visual fill is scaled to match via the transform system, anchored at the
bottom edge when `is_vertical`, or the left edge otherwise. `child` is drawn
over the fill, is not scaled with it, and is injected the same way as the
button's.

### Text components

| Component | Purpose |
|---|---|
| `arb_text_type` | Primitive: renders text and an `arb_text_selection`; the base to build components on |
| `arb_text_view_structure` | Static text, not selectable; static memory |
| `arb_text_editor_structure` | One selection, linear edits; static memory |

Advanced view/editor components (allocating object context, multiple
selections, segmented text) are planned.

### `arb_text_view_structure`
Static text behind an invalidation gate. Text is laid out only when the
target text pointer or the style pointer changes, or the target's `invalid`
flag is set.

```c
typedef struct arb_text_view_target {
    const char*                 text;               // Displayed 0-terminated text
    arb_invalidation_flag       invalid;            // Consumable; Set to arb_invalidation_flag_text after changing text in place
} arb_text_view_target;

typedef struct arb_text_view_data {
    const arb_text_style*       style;              // Text style; Must not be NULL
    arb_text_view_target*       target;             // Displayed target; Must not be NULL
} arb_text_view_data;
```

### `arb_text_editor_structure`
Editable text, e.g. for file names. Fills all given space (`flex = 1`,
`max = inf`) and draws the text at its top-left.

```c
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
```

1. **Focus** — a fresh press on the editor focuses it; any other press
   removes focus. Only a focused editor draws its highlight and blinking
   caret, and it consumes all keyboard events of the frame.
2. **Mouse** — click places the caret, drag selects, shift+click extends,
   double click selects a word, triple click selects a line (the whole text
   if not `multiline`).
3. **Keys** — arrows move by character (with `arb_key_mod_word`: by word;
   with `arb_key_mod_shortcut`: to line ends); up/down move lines if
   `multiline`, otherwise (or with shortcut) to text ends; home/end move to line ends (with
   shortcut: text ends); shift extends the selection; backspace/delete erase
   (with word mod: words; with shortcut: to the line end); enter/tab insert
   only if `multiline`; escape drops the selection.
4. **Clipboard** — shortcut + `A`/`C`/`X`/`V` select all, copy, cut and
   paste, through `arb_injection_clipboard_set`/`_get` with
   `ARB_CLIPBOARD_TEXT`.
5. **Memory** — a `growable` target is `malloc`-allocated and reallocated
   by Arbor as needed; it may start with `text == NULL`. The client owns it
   and frees it. A non-growable target never exceeds `capacity`; an insert
   that does not fit is truncated at a UTF-8 boundary.
6. **Undo** — every edit is pushed through `arb_injection_undo_push`, with
   the target as source; consecutive erasing, or typing within one word,
   merges into one step. Undo/redo keys are handled by the client, which calls the pushed
   function (see the integration reference, *Undo*).
