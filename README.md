# Arbor

Arbor is a C11, data-driven, user-interface system, with little dependency (only the C standard library).   

It allows retained layout generation, with immediate animations. Thanks to *instancing* mechanism, user can create reusable, interactive UI structures.  

Arbor is renderer agnostic as, instead of doing gpu api calls, it returns sorted lists of rendering primitives, your renderer can consume.

## Examples

<details>
<summary>Screenshots</summary>
<img src="/gallery/system.png" width="400">
<img src="/gallery/cookie.png" width="400">
</details>


## Features

| Feature | Gain |
| --- | --- |
| Single header library | Easy compilation - no linking, no build systems |
| Renderer Agnostic | Arbor returns lists of rendering primitives, you can easily render with own renderer/engine |
| Data Driven | Arbor is all data - UI can be easily generated with code, or predefined as a static array |
| Reusable Components | Using *instancing system*, user can define ui element once and use multiple times with different images/texts/contents |
| Cursor and Keyboard Input | Just pass mouse and keyboard state, and buttons, sliders and scrollboxes will work |
| Text Editing | Ready-made text editor with selection, clipboard and undo/redo hooks |
| Incremental layout invalidation | For big static structures, use *arb_invalidation_type* to block recreating subtree layout - useful for long texts!
| Transform and clipping support | Everything in arbor can be arbitrary rotated, translated, scaled or trimmed
| Custom Node Types | User can define own types, if willing to |

## Documentation

| Document | Knowledge |
| --- | --- |
| [Design Reference](documentation/design_reference.md) | Learn how to use Arbor to define your application's UI. |
| [Contents Reference](documentation/contents_reference.md) | Learn Arbor node types and UI prefabs. |
| [Types Reference](documentation/types_reference.md) | Learn how to define custom Arbor node type, for custom behavior |
| [Integration Reference](documentation/integration_reference.md)| Learn how to integrate and render Arbor with your engine/renderer. |

## Testing Arbor

Some examples can be found in ``examples`` folder, along with an example OpenGL renderer. If You are not sure yet whether Arbor is for you check them out!

Following can be run on Linux to run example:
```sh
# Inside /arbor/examples
ls # See available examples - .c files with prefix example_
./run.sh <example name no extension> # Build and run example
```

This require following libraries to be installed on system:
```yaml
glfw, opengl
```

You can also create your own test application in ``examples`` directory - create a file with following:

```c
#include "arbor/arbor.h"

void initial_size(int* width, int* height) {
    *width = 500; *height = 400; // Window Dims
}

void init()  {};
void frame() {};
void term()  {};

arb_node main_structure[] = {
    ARB_LAST
};
```

And have fun creating!

## Building

Include `arbor.h` in your project.
In **one** source file, define following to build implementation:

```c
#define ARBOR_IMPL
#include "arbor/arbor.h"
```

The host application must also define Arbor's injection functions: `arb_injection_text_layout`, `arb_injection_clipboard_set`, `arb_injection_clipboard_get` and `arb_injection_undo_push`. See the [Integration Reference](documentation/integration_reference.md); `examples/engine/main.c` implements all of them.

## License

This project is licensed under MIT License. See [LICENSE.md](LICENSE.md).
