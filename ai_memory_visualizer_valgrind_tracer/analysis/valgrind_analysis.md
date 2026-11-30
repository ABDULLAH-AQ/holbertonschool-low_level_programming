# Valgrind Analysis: AI Memory Tracer

Programs analysed: `stack_example.c`, `heap_example.c`, `aliasing_example.c`, `crash_example.c`.

## Method

Each program was built with debug symbols (`-g -O0` behaviour from the provided Makefile flags) and run under Memcheck with:

```bash
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes -s ./<program>
```

- `--leak-check=full` lists each leaked block with the stack trace of its allocation.
- `--show-leak-kinds=all` also shows "still reachable" blocks, so nothing is hidden.
- `--track-origins=yes` would show where an uninitialised value came from. No uninitialised-value errors were reported by any program.
- `-s` prints the per-context error summary.

`aliasing_example.c` does not build with the Makefile on newer GCC, because `-Werror` turns GCC's `-Wuse-after-free` warning into an error. It was compiled with the same flags plus `-Wno-error` so that it could be run. The source was not changed.

Heap addresses below (such as `0x4a7f080`) are from one run and change between runs. Memory map references point to `analysis/memory_maps.md`.

## Summary of findings

| Program | Errors | Leak summary | Classification |
|---|---|---|---|
| `stack_example` | 0 | nothing in use at exit | no memory misuse |
| `heap_example` | 1 (leak) | 6 bytes definitely lost | leak due to lost ownership |
| `aliasing_example` | 3 | no leaks | use-after-free (2 invalid reads, 1 invalid write) through an alias |
| `crash_example` | 1 | 4,096 bytes still reachable (stdio buffer) | NULL pointer dereference (invalid write), process killed by SIGSEGV |

No program reported use of uninitialised memory.

---

## 1. `stack_example`: no errors

```
total heap usage: 1 allocs, 1 frees, 4,096 bytes allocated
All heap blocks were freed -- no leaks are possible
ERROR SUMMARY: 0 errors from 0 contexts
```

**Classification:** clean.

**Explanation:** the program uses only stack memory. Every access (`local_int`, `local_buf[0]`, `local_buf[1]`, `marker`) is to a variable inside the frame of the function that is currently running, so no access outlives its object. `p_local` points to `local_int` in the same frame and is only used while that frame is alive.

The single allocation is not from the program's code. It is the 4,096-byte buffer that glibc allocates for `stdout` on the first `printf`, and glibc frees it at exit. Under Valgrind, stdout is not a terminal, so it is fully buffered. That is why this buffer appears in the heap summary.

**Limitation:** Memcheck does not check bounds within the stack the way it checks heap blocks. A clean report here confirms there are no heap errors and no reads of uninitialised values. It does not prove that stack arrays were never overrun. Reading the code confirms that `local_buf` (16 bytes) only has indexes 0 and 1 written.

---

## 2. `heap_example`: leak due to lost ownership

```
HEAP SUMMARY:
    in use at exit: 6 bytes in 1 blocks
  total heap usage: 5 allocs, 4 frees, 4,138 bytes allocated
6 bytes in 1 blocks are definitely lost in loss record 1 of 1
   at malloc
   by person_new (heap_example.c:21)
   by main (heap_example.c:51)
```

**Classification:** memory leak, "definitely lost".

**Memory object:** the name buffer for Alice, called `N_alice` in the memory maps. It was allocated at line 21 (`p->name = malloc(len + 1)`) during the call `person_new("Alice", 30)` at line 51. Its size, 6 bytes, is `strlen("Alice") + 1`, which confirms it is Alice's name buffer and not Bob's (which would be 4 bytes).

**Ownership and lifetime:**

1. The only pointer to `N_alice` is the field `alice->name`, which is stored inside the heap block `P_alice`.
2. At line 69, `person_free_partial(alice)` calls `free(p)` on `P_alice` only. It never frees `p->name`.
3. Freeing `P_alice` destroys the only place that held the address of `N_alice`. No stack variable, global, or other heap block points to it.
4. `N_alice` is still allocated but can never be freed. That is exactly what "definitely lost" means: Valgrind found no pointer to the block anywhere at exit.

**Accounting check:** 5 allocations = `P_alice`, `N_alice`, `P_bob`, `N_bob`, and the stdout buffer. 4 frees = `N_bob` (line 66), `P_bob` (line 67), `P_alice` (line 69), and the stdout buffer at exit. The one missing free is `N_alice`.

**Why not "indirectly lost"?** A block is indirectly lost only when the sole pointer to it is inside another *leaked* block. Here the parent block `P_alice` was freed, not leaked, so the child cannot be counted as indirectly lost. It becomes definitely lost instead.

**Why Bob is not leaked:** `main` frees Bob correctly in the right order. The name buffer is freed first (line 66), then the struct (line 67). Freeing the struct first would make `bob->name` unreadable afterwards.

---

## 3. `aliasing_example`: use-after-free through an alias

Valgrind reports three errors. All three involve the same 20-byte heap block `H`, allocated in `make_numbers` at line 12 (5 × `sizeof(int)`) and freed at line 38.

### Error 3.1: invalid read at line 42

```
Invalid read of size 4
   at main (aliasing_example.c:42)
 Address 0x4a7f088 is 8 bytes inside a block of size 20 free'd
   at free
   by main (aliasing_example.c:38)
 Block was alloc'd at
   at malloc
   by make_numbers (aliasing_example.c:12)
   by main (aliasing_example.c:30)
```

**Classification:** use-after-free (read).

**Memory object:** element `b[2]` of block `H`. "Size 4" is one `int`. "8 bytes inside" is offset 2 × 4 = 8, which matches index 2.

**Lifetime violation:** `b` was made an alias of `a` at line 34 (`b = a`), so both hold the address of `H`. `free(a)` at line 38 ends the lifetime of `H`, which invalidates **every** pointer to it, including `b`. Valgrind still shows the block's allocation and free sites because it keeps freed blocks in a quarantine list, which is how it can tell that this address belongs to a freed block rather than random memory.

### Error 3.2: invalid write at line 44

```
Invalid write of size 4
   at main (aliasing_example.c:44)
 Address 0x4a7f08c is 12 bytes inside a block of size 20 free'd
```

**Classification:** use-after-free (write).

**Memory object:** element `b[3]` of `H` (offset 3 × 4 = 12).

**Lifetime violation:** same as 3.1, but this one is a write (`b[3] = 1234`). A write into freed memory is more dangerous than a read. Outside Valgrind, the allocator may already have reused those bytes for its own metadata or handed them out again in a later `malloc`, so this write could corrupt the heap or another object.

### Error 3.3: invalid read at line 45

```
Invalid read of size 4
   at main (aliasing_example.c:45)
 Address 0x4a7f08c is 12 bytes inside a block of size 20 free'd
```

**Classification:** use-after-free (read).

**Memory object:** `b[3]` again, read back for the `printf`.

**Lifetime violation:** same freed block. Printing 1234 does not mean the access was valid. It only shows that nothing reused those bytes between the write and the read.

### Why there is no leak

```
in use at exit: 0 bytes in 0 blocks
```

`H` was freed exactly once. The bug is not a missing `free` but accesses made after it.

### Why line 40 is not an error

Line 40 prints the value of `b` itself (`(void *)b`). That reads the pointer variable on the stack, which is still alive. It does not dereference the freed block, so Valgrind correctly reports nothing there. Only lines 42, 44 and 45 dereference `b`.

### Native run vs Valgrind run

Natively, line 42 printed `reading b[2]=1847819548`. Under Valgrind it printed `22`. glibc reuses the start of a freed block for free-list bookkeeping, which overwrote `b[2]`. Valgrind does not reuse freed blocks immediately, so the old value survived. The program exited with status 0 both times. This is a silent bug: without Valgrind, nothing signals the problem.

---

## 4. `crash_example`: NULL pointer dereference

```
Invalid write of size 4
   at main (crash_example.c:32)
 Address 0x0 is not stack'd, malloc'd or (recently) free'd
Process terminating with default action of signal 11 (SIGSEGV)
 Access not within mapped region at address 0x0
   at main (crash_example.c:32)
```

**Classification:** NULL pointer dereference (an invalid write to address `0x0`), which kills the process with SIGSEGV.

**Memory object:** none. `nums` is `NULL`, so `nums[0] = 42` tries to write 4 bytes at address 0, which is not part of any object.

**Cause:** `n = 0`, so `allocate_numbers(0)` takes the early return at line 9 (`if (n <= 0) return NULL;`) **before** `malloc` is ever called. The program then uses the result without checking it. This is not a failed allocation. No allocation was attempted. Valgrind's wording "not stack'd, malloc'd or (recently) free'd" confirms that address `0x0` never belonged to any stack frame, heap block or freed block.

**The "still reachable" block:**

```
4,096 bytes in 1 blocks are still reachable in loss record 1 of 1
   at malloc
   by _IO_file_doallocate ...
   by puts (ioputs.c:40)
   by main (crash_example.c:27)
```

This is glibc's stdout buffer, allocated by the first output call at line 27 (the compiler turned that `printf` into `puts`). It is still reachable because the process was killed by the signal before glibc's normal exit cleanup could free it. A pointer to it still exists inside glibc's `stdout` structure. It is a side effect of the crash, not a leak in the program's code, and it should not be counted as a program bug.

Line 36 (`free(nums)`) is never reached.

---

## 5. AI explanation that was partially incorrect

Before writing this analysis I asked an AI tool to describe the memory behaviour of `aliasing_example.c` (the same AI output that is reviewed in `memory_maps.md`). I checked its claims against the Valgrind output above.

### Claim 1

**AI said:** "Accessing `b[2]` and `b[3]` after the free is undefined behavior - the memory is no longer valid to dereference! This is a use-after-free bug."

**Verdict:** partially correct but incomplete.

**Why:** the classification (use-after-free) is right, but the claim treats the problem as one vague "access". Valgrind reports three separate errors with different types:

| Line | Valgrind error | Offset in `H` |
|---|---|---|
| 42 | Invalid read of size 4 | 8 (`b[2]`) |
| 44 | Invalid **write** of size 4 | 12 (`b[3]`) |
| 45 | Invalid read of size 4 | 12 (`b[3]`) |

The AI missed that line 44 is a write. That matters, because a write to freed memory can corrupt heap metadata or a later allocation, while a read only returns wrong data. A correct explanation must separate the write from the reads.

### Claim 2

**AI said (step 9):** "`free(a)` deallocates the memory `a` points to (0x1000). But `b` still points there!"

**Verdict:** misleading.

**Why:** it implies `free(a)` changed `a` and only `b` was left dangling. `free` receives its argument by value and cannot change the variable `a`. After line 38, `a` and `b` both still hold the address of the freed block, and both are dangling. Valgrind only reports `b` because the program never dereferences `a` again, not because `a` is valid. If line 42 used `a[2]` instead, Valgrind would report the identical invalid read.

### Claim 3

**AI said (heap state):** `0x1000: <deallocated>`

**Verdict:** incomplete.

**Why:** this suggests the memory becomes inaccessible or empty. Valgrind and the native run show otherwise. The process did not crash, the reads returned values (`22` under Valgrind, `1847819548` natively), and the write appeared to succeed. Freed memory is returned to the allocator, not unmapped, so misuse is silent. That is the reason a tool like Valgrind is needed to detect it.

---

## 6. Terminology used

- **Use-after-free:** reading or writing a heap block after `free` has ended its lifetime.
- **Alias:** two or more pointers holding the same address. Freeing through one invalidates all of them.
- **Leak due to lost ownership:** a heap block that is still allocated, but whose last pointer was destroyed (here by freeing the struct that contained it).
- **Definitely lost:** at exit, no pointer to the block exists anywhere.
- **Indirectly lost:** the only pointers to the block are inside another leaked block.
- **Still reachable:** at exit, a pointer to the block still exists. Often harmless, as with stdio buffers.
- **NULL pointer dereference:** an access through a pointer whose value is `NULL` (address 0), which is never mapped, so the kernel delivers SIGSEGV.
