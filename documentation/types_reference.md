# Arbor UI — Types Reference

This document explains how to implement a custom `arb_type`, and the frame
pipeline of Arbor, which is required to do so.

## 1. What a Type Is

A type is just a struct of function pointers:

```c
typedef struct arb_type {
    int array_child;

    arb_node_update_func    update;

    arb_node_layout_func    width_measure;
    arb_node_layout_func    width_distribute;
    arb_node_layout_func    height_measure;
    arb_node_layout_func    height_distribute;
    arb_node_layout_func    position;

    arb_node_transform_func transform;
} arb_type;
```

Any function not needed can be left `NULL` — the engine simply skips
calling it. A purely visual, non-interactive box, for instance, has no
reason to define `update`.

`array_child` is the one non-function field, and it's what decides how the
node's children are found while walking the tree (see the design reference,
section 2): `0` means "the very next array element is the single child", `1`
means "a sequence of indirect nodes following the node are its children".

Every function receives a single pointer to an argument struct, described
in the sections below. All of them carry the node's resolved `node_data`,
its `storage_data`, the screen resolution and `delta_time`:

- **node_data** — the node's data, already resolved (variable, instance and
  storage offset math, and indirection, have happened before the call; a
  plain pointer to the relevant struct is provided directly).
- **storage_data** — pointer to whatever storage block is open for this
  subtree, or `NULL` if none is. This is always provided, and has nothing to
  do with `arb_flag_storaged_data`.
- **resolution_x** / **resolution_y** — the current screen resolution in
  pixels, needed to convert pixel lengths into the clip space transforms
  operate in.
- **delta_time** — time in seconds since the last frame.

## 2. The Frame

One `arb_cache_update` call runs these passes, in this order:

1. **Update** — `update` functions, handling input and logic. It runs on the
   input boxes produced by the previous frame's render pass, so it sees last
   frame's layout and transforms.
2. **Flatten** — walks the node arrays, resolves node data, and finds which
   nodes need relayout. Not customizable.
3. **Text** — lays out dirty text nodes through `arb_injection_text_layout`.
   Not customizable.
4. **Layout** — the five layout stages of section 3.
5. **Render** — `transform` functions, draw requests and the input boxes for
   the next frame's update pass.

## 3. The Five Layout Stages

Layout happens in five passes over the tree, always in this order:

| Stage | Direction | Reads | Writes |
|---|---|---|---|
| `width_measure` | bottom-up | children's measured widths | own measured width |
| `width_distribute` | top-down | own measured width, own given width | children's given widths |
| `height_measure` | bottom-up | children's measured heights (widths already given) | own measured height |
| `height_distribute` | top-down | own measured height, own given height | children's given heights |
| `position` | top-down | all widths/heights, given | children's offsets |

The split between width and height passes exists because a lot of content
(text being the obvious case) has a height that depends on the width it's
given — so all widths are settled across the whole tree before any height is
measured.

Each callback receives:

```c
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
```

- **node_state** — the node's own `arb_node_layout_state`, described below.
  Measure stages write into it; distribute and position stages read from it
  (`given_width`/`given_height`, set by the parent).
- **children_count** / **children_states** — for single-child types this is
  `0` or `1`; for array-child types it's however many indirect children were
  found, in order.

```c
typedef struct arb_node_layout_state {
    arb_length  measured_width;     // Desired width  of this node
    arb_length  measured_height;    // Desired height of this node
    int         given_width;        // Received width
    int         given_height;       // Received height
    int         hori_offset;        // Node center horizontal offset from parent center
    int         vert_offset;        // Node center vertical offset from parent center
} arb_node_layout_state;
```

Layout stages only run for nodes that need them (see *Invalidation* in the
design reference), so a layout function must compute its output from its
inputs alone, not from how many times it was called.

### 3.1 Width measure pass (bottom-up)

A measure function's task is to combine the node's children width
measurements (`children_states[i]->measured_width`), in regard to this
type's requirements, and write `node_state->measured_width`. This is where
`arb_length{min, max, flex}` gets built — `min`/`max` bound how small/large
the node is willing to go, `flex` says how eagerly extra space should be
taken if it's offered later. Each length must satisfy `min <= max` and
`flex >= 0`.

After the function returns, the engine applies the node's sizing flags
(`arb_flag_ignore_min_width`, `arb_flag_ignore_max_width`,
`arb_flag_set_max_to_min_width`) on top of what it wrote.

### 3.2 Width distribute pass (top-down)

By the time `width_distribute` runs, the node's `node_state->given_width`
has already been set by its parent's distribute pass, and clamped by the
engine into the node's own measured `min`/`max`. The node type's task is to
distribute this width between children, by writing
`children_states[i]->given_width`.

For a single child this is often trivial (give it everything, or everything
minus some fixed amount). For an array-child type distributing space among
several flexible children, this is where a flex-sharing algorithm would be
implemented — proportionally handing out any width beyond each child's
minimum according to their `flex`, without exceeding any child's `max`.

### 3.3 Height measure pass (bottom-up)

Same as the width measure pass. Note all widths are already assigned, so
they can be included in calculations.

### 3.4 Height distribute pass (top-down)

Same as the width distribute pass, just for height.

### 3.5 Position pass (top-down)

By now every node in the tree has a final `given_width`/`given_height`. This
pass only sets `hori_offset`/`vert_offset` — how far each child's center lies
from this node's center. A node with a single child that fills all given
space usually just leaves the offset at `0`. A node that aligns or spaces
multiple children (rows, columns, overlays) computes each child's offset
here.

## 4. Predefined Functions and ARB_TYPE_OVERLAY_INIT

Most single- and array-child types only need to customize *one* axis of
behavior and are otherwise happy to behave like a plain overlay on the
other stages — a row, for instance, only really has something new to say
about `width_measure`, `width_distribute` and `position`; its
`height_measure` and `height_distribute` are identical to what an overlay
would already do (wrap to the largest child, then hand every child the full
given size).

A set of predefined functions capture that common overlay behavior so it
doesn't need to be reimplemented per type:

```c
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
```

And a shortcut macro to pull all four non-positioning ones in at once:

```c
#define ARB_TYPE_OVERLAY_INIT \
    .width_measure      = arb_overlay_width_measure_func,       \
    .width_distribute   = arb_overlay_width_distribute_func,    \
    .height_measure     = arb_overlay_height_measure_func,      \
    .height_distribute  = arb_overlay_height_distribute_func
```

`ARB_TYPE_OVERLAY_INIT` does not set `position`. A type that leaves it
`NULL` never writes its children's offsets, so they stay at whatever they
were — usually `0`, centered. Set `.position = arb_overlay_position_func`
to make centering explicit.

## 5. Rendering: `transform`

```c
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
```

This runs top-down in the render pass, once layout is fully resolved.
`transform` arrives as this node's box — the parent transform with this
node's offset and size already applied. It can be mutated in place
(`arb_mat3x2_scale`, `arb_mat3x2_offset`, ...) and the result is used for the
node's own draw and input box, and handed down to its children. `layout` is
this node's own, already-resolved `arb_node_layout_state`, provided so a
transform function can read final sizes/offsets (e.g. to scale a fill
relative to `given_width`/`given_height`) without redoing layout work.

This is the intended way of creating animations, as layout passes are
supposed to be blocked from updating too often by the invalidation system —
rendering happens every frame.

## 6. Input and Logic: `update`

```c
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
```

Setting the update function causes the node to push an *input box* every
frame, just as `arb_input_call_type` would. Next frame, the update pass calls
every input box's function once, walking from the topmost box to the
deepest.

- **cache** — the cache being updated, for text queries
  (`arb_text_hit`, `arb_text_caret`).
- **node_state** — this node's layout state, as rendered last frame.
- **raw_hovered** — the cursor is inside the node's box and inside every
  clipbox around it.
- **hovered** — `raw_hovered`, and no box above this one was hovered. Use it
  for anything that should react only to the frontmost element.
- **mutable** — the frame's input, as left by the boxes above. A handler
  *consumes* input by clearing it here — e.g. `args->mutable->cursor.left_down = 0`
  after handling a press, or `events_count = 0` after handling keyboard
  events — so deeper boxes do not react to it.
- **original** — the frame's input before any handler changed it.
- **previous** — the previous frame's original input. Comparing it with
  the current state detects presses and releases. Its keyboard events are
  always empty.

Positions in `arb_cursor_state` are screen pixels, so `node_state` and the
resolution are what a handler needs to convert a cursor position into a
fraction of the node's own width/height (as a slider drag would need).

> A type with an `update` function and no layout functions measures at 0×0,
> so it is never hovered and never blocks the boxes below it. This makes it
> a cheap place for per-frame logic; `arb_text_view_structure` uses it to
> sync its storage from the instance.

## 7. Examples

For examples, search the Arbor implementation for the row, column or
padding types (layout functions), and for the scrollbox types
(`scrollbox_scroller_type`, `scrollbox_handle_x_type`), which combine
`position`, `transform` and `update`.
