# Arbor UI — Design Reference

This document covers how to create Arbor trees: node anatomy, how arrays of nodes form a tree, sizing rules, the node shortcut macros, instancing and node identity, the storage system, the variable system, indirection, and the invalidation system.

## 1. The Node

Every piece of UI is an `arb_node`:

```c
typedef struct arb_node {
    const arb_type* type;   // Node type
    uint32_t        flags;  // arb_flag bitfield
    const void*     data;   // Data pointer; Offset as pointer with offset data flags, read as (size_t)data
} arb_node;
```

- **type** — the behavior of the node (box, text, row, column, ...).
- **flags** — an `arb_flag` bitfield that tweaks that behavior (combined with `|`).
- **data** — parameters for the type. For most nodes it is a plain pointer to
  a data struct. When `arb_flag_variable_data`, `arb_flag_instanced_data` or
  `arb_flag_storaged_data` is set, the same pointer is instead read as
  `(size_t)data`, a byte offset into a variable, instance or storage block
  (see *Instancing*, *Storage* and *Variable*). Some architectural types also
  store a plain integer here, such as the byte size of `arb_storage_type`.

A node never appears alone — nodes are always written as elements of an
`arb_node` array, and it is the array itself that encodes the tree shape.

## 2. Node Arrays Are Branches

Each `arb_node[]` array is **one branch of the UI tree, written out flat, top
to bottom**. Reading the array top to bottom is the same as walking down the
branch from parent to child.

```c
arb_node branch[] = {
    ARB_NODE(arb_box_type, ..., &box_data),   // Parent
    ARB_PADD(40),                             // Its child
    ARB_NODE(arb_box_type, ..., &box_data),   // That padding's child
    ARB_LAST                                  // Branch ends here
};
```

- **Single-child types** (box, text, padding, sizebox, depth, instance,
  invalidation, ...) always consume the very next array element as their one
  child. The branch keeps flowing downward through the array.
- **Array-child types** (row, column, overlay) do not take "the next
  element" as a single child — they read the following `arb_indirect_type`
  nodes, each one pointing off to a separate branch. Each indirect node
  becomes one container child.

`ARB_LAST` is the sentinel that closes a branch, so the interpreter knows not
to read past the end of the array.

### 2.1 Branching out with indirect nodes (IDIR)

Because a container needs *multiple* children, and an array can only flow
linearly, a container's children must each be their own branch — a separate
array — referenced through an `arb_indirect_type` node. This is what
`ARB_IDIR` produces:

```c
#define ARB_IDIR(argchild) {                        \
    .type  = &arb_indirect_type,                    \
    .data  = (const void*)(argchild)                \
}
```

The interpreter jumps into the array pointed to by the indirection node,
treats it as a branch on its own (with its own `ARB_LAST`), and returns once
that branch is fully consumed.

```c
arb_node leaf_branch[] = {
    ARB_NODE(arb_box_type, arb_flag_none, &green_box),
    ARB_LAST
};

arb_node main_structure[] = {
    ARB_NODE(arb_box_type, arb_flag_none, &background),
    ARB_PADD(40),
    ARB_NODE(arb_column_type, arb_flag_none, &column_data),
        ARB_IDIR(leaf_branch),  // Child 1: a separate branch
        ARB_IDIR(other_branch), // Child 2: another branch
        ARB_IDIR(footer),       // Child 3: other branch
    ARB_LAST
};
```

A branch array is just data, so it may be pointed to by more than one
`IDIR`. Each use must however be reached under a different instance: a node
is identified by its address together with the current instance, and an
identity reached a second time in one frame is skipped together with its
subtree (see *Node Identity*). Pointing twice at `leaf_branch` in the column
above would render it only once.

> An indirection node may point to `NULL`, which causes the interpreter not
> to jump in at all. This matters because indirection nodes are also the
> mechanism used to inject icons, labels, or arbitrary caller content into
> prefabs such as buttons.

### 2.2 Inlining a branch with ARB_ELEM

Declaring and naming every small UI branch would be tedious. `ARB_ELEM`
inlines a branch directly at the call site — it creates a real, separate
array (an anonymous `arb_node[]`) and points to it through an indirect node.

```c
#define ARB_ELEM(...) {                             \
    .type  = &arb_indirect_type,                    \
    .data  = (arb_node[]){                          \
        __VA_ARGS__                                 \
    }                                               \
}
```

```c
arb_node main_structure[] = {
    ARB_NODE(arb_column_type, arb_flag_none, &column_data),
    ARB_ELEM(   // Inlined branch
        ARB_NODE(arb_box_type, arb_flag_none, &box_a),
        ARB_LAST
    ),
    ARB_IDIR(separate_branch), // Mixing inline and named branches freely
    ARB_ELEM(   // Inlined branch
        ARB_NODE(arb_box_type, arb_flag_none, &box_b),
        ARB_LAST
    ),
    ARB_LAST
};
```

## 3. Sizing

Most nodes have no opinion about their own size beyond what their child
needs — they wrap their children. A bare box with no size-related flags
renders at 0×0, because it wraps nothing.

Four flags alter this behavior:

```
arb_flag_ignore_min_width   // Min width  of this node is set to 0
arb_flag_ignore_min_height  // Min height of this node is set to 0
arb_flag_ignore_max_width   // Max width  of this node is set to inf
arb_flag_ignore_max_height  // Max height of this node is set to inf
```

They are applied after the node type's own measure function, and each of
them also sets the node's `flex` on that axis to `1.0f`. Infinity is
`ARB_INF_LENGTH`.

A box with both `ignore_max_*` flags set grows to fill whatever space its
parent gives it, rather than collapsing to its content.

`ignore_min_*` is mainly useful paired with `arb_flag_clipbox`, which clips
the node's children to its boundary at render. A clipping node otherwise
wraps its children like anything else, so it never actually clips anything
unless it is allowed to be smaller than its content.

Two further flags apply *after* the `ignore_*` flags above have already run,
and collapse a node's range down to a single value rather than widening it:

```
arb_flag_set_max_to_min_width   // Sets max width  to (post-ignore) min width
arb_flag_set_max_to_min_height  // Sets max height to (post-ignore) min height
```

These can be used to pin size to minimal size.
Note that children of a node with such a flag can still have a desired
max of inf, leading to them filling the entire given space.
Consider this real-life example:

```c
// Column header measured width [some value, inf]
const arb_node node_header_structure[] = {
    // ...
    // Note arb_flag_ignore_max_width here!
    ARB_NODE(arb_box_type, arb_flag_instanced_data | arb_flag_ignore_max_width, offsetof(node_template_data, header_style)),
    // ...
};

// Column has arb_flag_set_max_to_min_width, so even though node_header_structure
// wants to grow to inf, it will only fill the width spanned by node_input_output_structure
ARB_NODE(arb_column_type, arb_flag_set_max_to_min_width, &(arb_column_data){
    .spacing = {.min = 8, .max = 8}
}),
ARB_IDIR(node_header_structure),        // Due to arb_flag_ignore_max_width takes the entire column width
ARB_IDIR(node_input_output_structure),  // Actually spans the column width, has high min width and finite max
ARB_LAST
```

## 4. Shortcuts

Writing raw `(arb_node){ .type = ..., .data = ..., .flags = ... }` for every
node is tedious, so a small set of macros cover the common cases:

| Macro | Purpose |
|---|---|
| `ARB_NODE(type, flags, ...)` | Ordinary node: type + flags + data (pointer, or offset / size integer) |
| `ARB_PADD(value)` | Fixed padding of `value` pixels on all four sides (`{value, value, 0}`) |
| `ARB_IDIR(array)` | Indirect node pointing at an existing branch |
| `ARB_ELEM(...)` | Indirect node pointing at an inlined branch |
| `ARB_INST(...)` | Sets the instance pointer for the subtree below |
| `ARB_LAST` | Sentinel marking the end of a branch |

`ARB_NODE` casts whatever is passed in to `const void*` and stores it in
`data`, so an integer offset or size can be written directly:
`ARB_NODE(arb_storage_type, arb_flag_none, sizeof(button_storage))`.

The macros expand to brace initializers, so they are used as array
elements, not as standalone expressions.

## 5. Pulling Data

These are the implementation functions that read a node's data and child.
Read the following chapters for an explanation — this chapter is for
reference, in case of doubt.

```c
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
```

Two consequences follow:

1. The data source flags are checked in a fixed order: variable, then
   instance, then storage. Only one source is used per node.
2. An offset into a source that does not exist (no enclosing instance,
   variable or storage) resolves to `NULL`, not to the raw offset.

Node data is resolved once per frame, when the tree is walked, and the
resolved pointer is what every callback of that node receives.

## 6. Instancing

Instancing turns a branch into a reusable **prefab**, parametrized by a data
struct instead of hardcoded values.

- `arb_instance_type` / `ARB_INST(ptr)` sets "the current instance" for
  everything below it in the tree.
- Any node under it can add `arb_flag_instanced_data` and, instead of a
  normal data pointer, supply `offsetof(instance_struct, field)` — meaning
  "the real data lives at this byte offset inside the current enclosing
  instance."

```c
// Definition

typedef struct inventory_slot_data {
    arb_box_data slot_content;
} inventory_slot_data;

// Enter with inventory_slot_data instance
arb_node inventory_slot[] = {
    // This node has static data, unchanged by the instance
    ARB_NODE(arb_box_type, arb_flag_none, &(arb_box_data){
        .tint = ARB_HEX("#909390"), .rounding = 8
    }),
    // Same here
    ARB_PADD(4),
    // Instanced box data - pulled from the current instance structure
    ARB_NODE(arb_box_type, arb_flag_instanced_data | arb_flag_ignore_max_width | arb_flag_ignore_max_height,
        offsetof(inventory_slot_data, slot_content) // Data = offset in structure
    ),
    ARB_LAST
};

// Usage

arb_node a_bigger_ui[] = {
    // Sets current instance
    ARB_INST(&(inventory_slot_data){
        .slot_content = { .tint = ARB_HEX("#FFFFFF"), .rounding = 32 } // Arbitrary params
    }),
    // Enter prefab
    ARB_IDIR(inventory_slot),
    ARB_LAST
};
```

> Instances can nest: an instance node inside an already-instanced subtree
> can itself use `arb_flag_instanced_data` to pick its new instance out of
> the parent instance struct. This can be used to nest prefabs in prefabs,
> e.g. a row of slots can offer each slot its own `inventory_slot_data` out
> of a larger `inventory_row_data`.

Because `arb_indirect_type` can also be instanced, a prefab can even expose
a "slot" for the caller's own children:

```c
typedef struct scrollbox_data {
    arb_node* scrolled_child;
} scrollbox_data;

// Data indirected, as scrolled_child is a pointer, not the value (arb_node array) itself; See Indirection
ARB_NODE(arb_indirect_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(scrollbox_data, scrolled_child))
```

### 6.1 Node Identity

The cache identifies a node by the pair *(node address, current instance)*.
Layout results, text allocations and storage blocks are all kept per
identity, which is what lets one prefab array be used many times: each use
under a different instance is a different node to the cache.

An identity reached a second time within one frame is skipped together with
its whole subtree. Entering the same branch twice under the same instance
therefore renders it only once; give each use its own instance.

## 7. Storage

Instancing supplies read-only parameters from the caller. **Storage** is the
other half: it gives a subtree a private block of *mutable, cache-owned*
memory that persists frame to frame — the mechanism needed for state such as
"is this button currently pressed".

- `arb_storage_type` allocates a block of bytes; the size is passed as node
  data, e.g. `sizeof(button_storage)`.
- Any node under it can add `arb_flag_storaged_data` and supply
  `offsetof(storage_struct, field)` instead of a normal data pointer — the
  same offset mechanism as instancing, but reading from *storage* instead of
  the *instance*.
- Update, layout and transform callbacks all receive `storage_data` directly
  in their argument struct, so application code (e.g. an input handler) can
  read and mutate it in place without going through the offset mechanism at
  all.

A storage block belongs to the storage node's identity (see *Node Identity*)
and lives while that node is in the tree:

1. The block is zero-initialized when first allocated.
2. If the node is absent from the tree for a frame, its block is zeroed
   again when the node returns.
3. If the requested size changes, the block is reallocated; any grown part
   is zeroed.

State that must survive the node being hidden belongs in client memory —
the *target* structs of the predefined structures exist for this reason.

## 8. Variable

Variable is a mechanism similar to instance:

- `arb_variable_type` sets the subtree variable to its own data.
- `arb_flag_variable_data` makes a node read its data from the variable
  pointer, just like `arb_flag_instanced_data` does from the instance.

There is one important difference between them: nodes are identified by
*(node, instance)* only. For example, a storage node at the same address
with the same instance returns the same memory block, even if the variable
is different.

Variable should be used locally, to implement more complex memory accesses.
Consider an example where our instance is:

```c
typedef struct parent_instance {
    const child_instance* instance;
    const arb_node*       child;
} parent_instance;
```

We want to enter `parent_instance->child` with the given
`parent_instance->instance`. Changing the instance to the child instance
prevents us from reading the child pointer afterwards — a variable can help
here.

```c
// Instance is parent_instance
// Store instance + 0 in variable
ARB_NODE(arb_variable_type, arb_flag_instanced_data, 0),
// Enter instance->instance pointer
ARB_NODE(arb_instance_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(parent_instance, instance)),
// Read from overwritten parent instance via variable
ARB_NODE(arb_indirect_type, arb_flag_variable_data | arb_flag_indirected_data, offsetof(parent_instance, child))
```

## 9. Indirection

As you have already seen, `arb_flag_indirected_data` makes the interpreter
walk one more pointer after the data source has been resolved, allowing us
to store pointers to structures in our instances. This is useful when we want
to keep state outside the instance, e.g. to share the same background style
across multiple buttons.

```c
typedef struct an_instance {
    arb_box_data  local_style;  // Access without indirection; Local to instance
    arb_box_data* extern_style; // Access with indirection; Extern to instance
} an_instance;
```

## 10. Invalidation

Layout is not free, and most of a tree does not change from one frame to
the next. `arb_invalidation_type` is a single-child gate placed above a
subtree: the subtree's layout stages only rerun when the gate is marked with
a relevant dirty flag; otherwise the previous frame's layout results for
that subtree are reused.

```c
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
```

Both pointers are nullable and serve different purposes:

- **flag_always_ptr** — points to a flag that is read every frame but never
  written by the engine. It is meant for subtrees whose relayout condition
  is itself persistent state the application manages elsewhere.
- **flag_consumable_ptr** — points to a flag that is read, and then reset to
  `arb_invalidation_flag_none` once that frame's layout is done. It is meant
  for one-shot triggers: "the text changed, relayout once," without the
  application needing to remember to clear the flag.

The flag values are ordered by pipeline stage. Enabling an earlier stage
also causes every later stage to run: setting `arb_invalidation_flag_text`
implies text layout, which invalidates measured width, which cascades
through width distribution, height measurement, height distribution, and
position, since each later stage depends on the outputs of the one before
it. `arb_invalidation_flag_all` runs every stage; `arb_invalidation_flag_none`
runs none.

Some changes are detected without any flag:

1. Nodes appearing or disappearing, and a node's children count changing.
2. Text nodes that were never laid out (or whose text was freed with
   `arb_cache_free_all_text`).
3. A change of resolution, which forces a full relayout.
4. A changed measurement inside the gated subtree propagates to its
   ancestors, and a changed given size propagates to the affected children.

Reordering children that were all present last frame is *not* detected —
flag the gate after doing so. Nodes outside of any gate rerun every layout
stage every frame.

## 11. Worked Example: Button

The button prefab combines instancing (the caller's styling and callbacks)
with storage (the button's own pressed/idle state) and the input system.

**Public data — what a caller instances the structure with.** The style
(shared, likely-`const` styling data) and target (per-instance callbacks and
payload) are split into their own structs, both referenced by pointer, so
that many buttons can share one style without duplicating it:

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

**Private state — what the button keeps for itself, invisible to the caller.**
It does not copy a style; it remembers which of the caller's styles is
currently drawn:

```c
typedef struct button_storage {
    int                 pressed;    // Press started on button and is held
    const arb_box_data* current;    // Style box drawn, read by box node through indirection
} button_storage;
```

**The input handler** is an `arb_node_update_func`. It reads and writes
storage directly, and reads the instance data as an ordinary pointer — it
is handed `node_data` and `storage_data` already resolved, so no offset math
is needed at this level. It compares the current cursor with the previous
frame's to detect a press, and clears `left_down` in `args->mutable` to
consume the press, so nodes below the button do not react to it:

```c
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
        stor->current = style->pressed_style;
        if (target->on_clicked) target->on_clicked(target->payload);
        args->mutable->cursor.left_down = 0;
    }
    // ... held, released, hover and idle cases pick stor->current
    //     and call target->on_held / target->on_released
}
```

**The structure itself:**

```c
const arb_node arb_button_structure[] = {
    ARB_NODE(arb_storage_type,       arb_flag_none, sizeof(button_storage)),
    ARB_NODE(arb_input_handle_type, arb_flag_none, button_cursor_func),
    ARB_NODE(arb_input_call_type,   arb_flag_instanced_data, 0),
    ARB_NODE(arb_box_type, arb_flag_storaged_data | arb_flag_indirected_data | arb_flag_ignore_max_width | arb_flag_ignore_max_height, offsetof(button_storage, current)),
    ARB_NODE(arb_indirect_type, arb_flag_instanced_data | arb_flag_indirected_data, offsetof(arb_button_data, child))
};
```

Reading it as a branch, top to bottom:

1. `arb_storage_type` opens `sizeof(button_storage)` bytes of persistent
   memory for everything below it — this is where `pressed` and `current`
   live from now on.
2. `arb_input_handle_type` registers `button_cursor_func` as the callback
   for the input call nodes in this subtree.
3. `arb_input_call_type` is the actual hit-testable input node. Its data is
   `arb_flag_instanced_data` with offset `0`, which causes the `node_data`
   passed to the callback to be the instance struct itself (instance
   pointer + 0 = instance pointer).
4. The **box** is the visible part of the button. It uses
   `arb_flag_storaged_data` to find `current` in storage, and
   `arb_flag_indirected_data` to follow that pointer to the caller's
   `arb_box_data` — so its look is whichever style the input handler last
   picked (default/hovered/pressed), not something set once by the caller.
   A zeroed storage gives a `NULL` style, and a box with `NULL` data is not
   drawn, so the button is invisible for the frame before its first update.
5. Finally, an `arb_indirect_type` reads `offsetof(arb_button_data, child)`
   out of the instance — this is the child-injection pattern described in
   *Instancing*. Because `data->child` is itself a *pointer* to a branch
   (not an inline branch), this node also carries
   `arb_flag_indirected_data`, so `get_node_data` walks one further pointer
   after the instance offset, landing on the caller's actual branch. This
   lets a button wrap arbitrary caller content (a label, an icon, ...).

This example combined instancing, storage, indirection and the input
system — most of Arbor's mechanisms working together.
