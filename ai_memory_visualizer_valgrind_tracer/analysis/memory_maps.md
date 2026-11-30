# Memory Maps: AI Memory Visualizer

Programs analysed: `stack_example.c`, `heap_example.c`, `aliasing_example.c`, `crash_example.c`.

**Conventions**

- Addresses are written symbolically (`H1`, `F2`, ...) because ASLR changes real addresses on every run. Real values from one run are quoted only to show relative layout.
- Observations come from an x86-64 Linux build (`gcc -g`, glibc) run normally and under Valgrind Memcheck. On other systems (for example, macOS) the exact numbers differ, but the structure and lifetimes do not.
- **Stack**: automatic storage, one frame per active function call, freed automatically on return.
- **Heap**: allocated by `malloc`, lives until `free` is called on it, regardless of which function created it.
- **Static/read-only data**: string literals such as `"enter"` or `"Alice"` live here for the whole program run. They are neither stack nor heap.

---

## 1. `stack_example.c`: recursion and stack frames

`main` calls `walk_stack(0, 3)`, which recurses to depth 3. Every `walk_stack` call also calls `dump_frame` twice (`"enter"` before recursing, `"exit"` after).

### Map at the deepest point (inside `dump_frame("enter", 3)`)

```
STACK (grows toward LOWER addresses)           HEAP: nothing is allocated
high
+--------------------------------------+
| main                                 |
+--------------------------------------+
| walk_stack  depth=0 max_depth=3      |
|   marker = 0                         |
+--------------------------------------+
| walk_stack  depth=1                  |
|   marker = 10                        |
+--------------------------------------+
| walk_stack  depth=2                  |
|   marker = 20                        |
+--------------------------------------+
| walk_stack  depth=3                  |
|   marker = 30                        |
+--------------------------------------+
| dump_frame  label -> "enter" (rodata)|
|   depth = 3                          |
|   local_int = 103                    |
|   local_buf = "D"                    |
|   p_local  --> &local_int  (same frame)
+--------------------------------------+
low
```

### Lifetimes

| Object | Created | Destroyed |
|---|---|---|
| `marker` at depth *d* | `walk_stack(d)` entry | `walk_stack(d)` return |
| `local_int`, `local_buf`, `p_local` | each `dump_frame` call | that same call's return |
| `label` (the pointer) | `dump_frame` entry (on the stack) | `dump_frame` return |
| `"enter"`, `"exit"` (the text) | before `main` runs | program end |

### Key points

1. **`marker` survives the recursive call.** At the `"exit"` call for depth *d*, `marker` still holds `d * 10` and has the same address as at `"enter"`, because `walk_stack(d)`'s frame stays alive until it returns. Observed `&marker` was identical in enter and exit for every depth.
2. **`dump_frame` frames are reused, not kept.** The `"enter"` and `"exit"` calls at the same depth print the same `&local_int`. That is not one object. They are two separate frames that happened to be placed at the same stack position, because the first was destroyed before the second was created. Do not assume that this is guaranteed.
3. **`p_local` is a self-alias inside one frame.** `p_local` and `&local_int` are the same address, and both die with the frame. It is safe only while `dump_frame` runs.
4. **Direction and spacing.** Deeper calls have lower addresses. In the observed run the `walk_stack` frames were 0x30 (48) bytes apart, and `dump_frame`'s frame sat below its `walk_stack` caller.
5. **`label` points to read-only data.** The pointer is on the stack, but the string it points to is not.

### Unwinding

After `walk_stack(3)` returns, depth 3's `marker` no longer exists. Its memory is free for the next call to overwrite. Control returns to depth 2, which then calls `dump_frame("exit", 2)`.

---

## 2. `heap_example.c`: allocations and a leak

`person_new` makes **two** heap allocations per person. On a 64-bit system, `sizeof(Person)` is 16 (8-byte `char *`, 4-byte `int`, 4 bytes of padding).

### State after `alice = person_new("Alice", 30)` and `bob = person_new("Bob", 41)`

```
STACK (main)                      HEAP
+-------------------+            +------------------------------+
| alice  ---------------------->| P_alice (16 B)               |
|                   |            |   name --> N_alice           |
| bob    -----------+            |   age  = 30                  |
+-------------------+  |         +------------------------------+
                       |         +------------------------------+
                       |         | N_alice (6 B) "Alice\0"      |
                       |         +------------------------------+
                       +-------->+------------------------------+
                                 | P_bob (16 B)                 |
                                 |   name --> N_bob             |
                                 |   age  = 41                  |
                                 +------------------------------+
                                 +------------------------------+
                                 | N_bob (4 B) "Bob\0"          |
                                 +------------------------------+
```

`person_new`'s own locals (`p`, `len`, `i`, and the parameter `name`) are stack data that disappear on return. Only the heap blocks survive, and they survive because the returned pointer is stored in `alice` or `bob`. `name` (the parameter) points to the string literal `"Alice"` in read-only data, and the loop copies its bytes into `N_alice`. There is no aliasing between the literal and the heap copy.

### Cleanup, step by step

| Step | Code | Heap after the step |
|---|---|---|
| 1 | `free(bob->name)` | `N_bob` freed |
| 2 | `free(bob)` | `P_bob` freed. `bob` on the stack still holds the old address (dangling), but is never used again |
| 3 | `person_free_partial(alice)` | `P_alice` freed. **`N_alice` is not freed** |

### The leak, precisely

`person_free_partial` calls only `free(p)`. It never frees `p->name`. `N_alice` is still allocated, but the **only pointer to it** was the field `P_alice->name`, and `P_alice` was just freed. After step 3, no live pointer anywhere holds the address of `N_alice`, so it can never be freed.

Valgrind confirms this: `6 bytes in 1 blocks are definitely lost`, allocated at `heap_example.c:21`, called from `main` at line 51. That is exactly `strlen("Alice") + 1`. The other four allocations were freed (5 allocs, 4 frees counting a one-time stdio buffer).

### Lifetimes

| Object | Lifetime |
|---|---|
| `alice`, `bob` (pointer variables) | stack, until `main` returns |
| `P_bob`, `N_bob` | `malloc` in `person_new` until the frees in `main` |
| `P_alice` | `malloc` in `person_new` until `person_free_partial` |
| `N_alice` | `malloc` in `person_new` and **never freed** (leaked) |

The early-return branch in `main` (`if (!alice || !bob)`) would leak the name buffers the same way, but it is not executed in a normal run.

---

## 3. `aliasing_example.c`: aliasing and use-after-free

`make_numbers(5)` allocates one heap block of 5 × 4 = 20 bytes holding 0, 11, 22, 33, 44.

### Timeline

| Line | Event | `a` | `b` | Heap block `H` |
|---|---|---|---|---|
| 30 | `a = make_numbers(5)` | `H` | NULL | allocated, live |
| 34 | `b = a` | `H` | `H` | allocated, live |
| 36 | print | `H` | `H` | live, `a[2]` and `b[2]` both read 22 |
| 38 | `free(a)` | `H` (dangling) | `H` (dangling) | **freed** |
| 42 | `b[2]` read | | | invalid read of size 4 |
| 44 | `b[3] = 1234` | | | invalid write of size 4 |
| 45 | `b[3]` read | | | invalid read of size 4 |

### Aliasing

After line 34, `a` and `b` are two stack variables in `main` with the same value. `free(a)` invalidates **both**, because `free` acts on the heap block, not on the variable `a`. Nothing about `b` changed in the source, yet `b` is now a dangling pointer. The function `make_numbers` has already returned, and its locals (`i`, `arr`, `n`) are gone. Only `H` outlived it.

### Valgrind evidence

- Line 42: `Invalid read of size 4`, address `H+8`, "8 bytes inside a block of size 20 free'd" (freed at line 38, allocated at `make_numbers` line 12).
- Line 44: `Invalid write of size 4`, address `H+12`.
- Line 45: `Invalid read of size 4`, address `H+12`.
- Total: 3 errors. No leak, because the block *was* freed exactly once.

### Native behaviour vs Valgrind

Run without Valgrind, line 42 printed `reading b[2]=1847819548` in my run, **not** 22. Under Valgrind the same line printed 22. After `free`, glibc's allocator reuses the first bytes of the block for its own free-list bookkeeping, and the byte range holding `b[2]` was overwritten. Valgrind keeps freed memory untouched, so the old value is still there. The value read from freed memory is therefore undefined, and the program shows no visible crash in either case.

### Build note

With the provided Makefile (`-Werror`), newer GCC versions refuse to compile this file because `-Wuse-after-free` flags lines 42-45, so `make` fails for `aliasing_example` there. I compiled it with `-Wno-error` to run it. A compiler that lacks that warning (for example, older GCC or clang) builds it normally.

---

## 4. `crash_example.c`: NULL dereference

`n = 0`, so `allocate_numbers(0)` hits `if (n <= 0) return NULL;` **before** reaching `malloc`. No heap allocation is ever made.

```
STACK (main)                      HEAP
+-----------------+               (nothing allocated by this program)
| n    = 0        |
| nums = NULL     |
+-----------------+
```

Line 32, `nums[0] = 42`, writes 4 bytes to address `0x0`. That address is not mapped, so the process receives `SIGSEGV`. Valgrind reports `Invalid write of size 4 ... Address 0x0 is not stack'd, malloc'd or (recently) free'd`. Native run: exit status 139 (128 + signal 11).

Line 36, `free(nums)`, is never reached. It would have been harmless anyway, since `free(NULL)` does nothing.

Valgrind also lists 4,096 bytes "still reachable". That is stdio's output buffer, allocated by the first `printf`. It is not caused by the program's own code, and it is not a bug.

---

## 5. AI correction log

> **To be completed by the student with a real AI output.** This section must document an actual mistake from the AI-generated memory map you reviewed. Fill in the three fields below with what that AI really said. I did not invent an AI mistake for you.

**Program:** _(for example, `aliasing_example.c`)_

**What the AI said:** _(paste or quote the exact claim)_

**Why it is wrong, with evidence:** _(use the verified facts above)_

**Corrected statement:** _(what the map should say instead)_

### Verified facts you can use as correction material

Check the AI's map against each of these. Any mismatch is a correction you can document:

1. **`aliasing_example.c`, line 42.** If the AI said `b[2]` still prints 22 after `free`, that is not guaranteed. In my native run it printed 1847819548, and only under Valgrind did it print 22. Freed memory has no defined contents. (Section 3.)
2. **`heap_example.c`.** If the AI said `person_free_partial(alice)` also frees `alice->name`, or that the leak is `bob`, that is wrong. The 6-byte `"Alice"` buffer is the only leak, and it becomes unreachable because `P_alice->name` was its only pointer. (Section 2.)
3. **`stack_example.c`.** If the AI said the `"enter"` and `"exit"` calls of `dump_frame` share one frame, or that `&local_int` is the same *object*, that is wrong. They are two separate frames that reuse the same stack position. (Section 1.)
4. **`crash_example.c`.** If the AI said `malloc` returned NULL, that is wrong. `malloc` is never called, because the early return fires first. (Section 4.)
5. **`stack_example.c`.** If the AI placed `"enter"` or `"exit"` on the stack or heap, that is wrong. They are string literals in read-only data. (Section 1.)

---

## 6. Summary

| Program | Stack | Heap | Defect |
|---|---|---|---|
| `stack_example` | 5 nested frames plus `dump_frame` | none | none |
| `heap_example` | `alice`, `bob` | 4 blocks, 3 freed | 6-byte leak (`N_alice`) |
| `aliasing_example` | `a`, `b` | 1 block, freed once | use-after-free via alias `b` |
| `crash_example` | `n`, `nums` | none | NULL pointer write at line 32 |
