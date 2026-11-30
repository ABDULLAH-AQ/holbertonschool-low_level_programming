# Crash Report: `crash_example`

## 1. Summary

| Field | Value |
|---|---|
| Program | `programs/crash_example.c` |
| Symptom | Process terminated by signal 11 (SIGSEGV), shell exit status 139 (128 + 11) |
| Faulting line | `crash_example.c:32`, `nums[0] = 42;` |
| Faulting access | 4-byte **write** to address `0x0` |
| Root cause | The return value of `allocate_numbers(0)` is `NULL` and is used without a check |
| UB category | NULL pointer dereference (C11 6.5.3.2: applying `*` to a null pointer is undefined behaviour) |
| Deterministic? | Yes. `n` is the constant `0`, so the same path is taken on every run |

## 2. Description of the crash

The program prints two lines and is then killed by the kernel before line 34's `printf` runs:

```
crash_example: deterministic NULL dereference (segmentation fault)
  requesting n=0
Segmentation fault
```

Valgrind Memcheck pinpoints the faulting instruction:

```
Invalid write of size 4
   at main (crash_example.c:32)
 Address 0x0 is not stack'd, malloc'd or (recently) free'd
Process terminating with default action of signal 11 (SIGSEGV)
 Access not within mapped region at address 0x0
```

- **"Invalid write of size 4":** the failing operation is a store of one `int` (4 bytes), which matches `nums[0] = 42`.
- **"Address 0x0":** the store targets address zero, so `nums` held `NULL`.
- **"not stack'd, malloc'd or (recently) free'd":** the address never belonged to any stack frame, live heap block, or freed heap block. This rules out a stack overflow, a heap overflow and a use-after-free.

## 3. Root cause analysis: the causal chain

The crash can be fully explained by reading the code. Running the program only confirms it.

### Step 1: `main` requests zero elements (line 25)

```c
int n = 0;
```

`n` is a constant. No input, timing or environment can change it, which makes the crash deterministic.

### Step 2: `allocate_numbers(0)` returns `NULL` before allocating (lines 9-10)

```c
if (n <= 0)
    return NULL;
```

With `n == 0` the guard is true, so the function returns `NULL` **immediately**. `malloc` at line 12 is never called. This is not an out-of-memory failure. No allocation was ever attempted.

### Step 3: `NULL` is stored in `nums` (line 30)

```c
nums = allocate_numbers(n);
```

`nums` is a local variable in `main`'s stack frame. After this line it holds `NULL`. Nothing checks it.

### Step 4: `nums[0] = 42` dereferences `NULL` (line 32)

`nums[0]` is defined as `*(nums + 0)`, which is `*NULL`. The compiler emits a 4-byte store to address 0. This is the point where undefined behaviour occurs.

### Step 5: the hardware traps and the kernel sends SIGSEGV

On Linux, the page containing address 0 is deliberately never mapped into a process. The store triggers a page fault on an unmapped address. The kernel finds no valid mapping and delivers `SIGSEGV`. There is no handler for it, so the default action terminates the process.

### Code that never runs

- Line 34 (`printf` of `nums[0]`) would be a second NULL dereference (a read).
- Line 36 (`free(nums)`) would actually be safe, since `free(NULL)` does nothing.

## 4. Stack, heap, or both?

**Neither memory region is the target of the invalid access.**

| Object | Region | State at the crash |
|---|---|---|
| `nums` (the pointer variable) | stack, `main`'s frame | valid and alive, holding the value `NULL` |
| `n` | stack, `main`'s frame | valid, holding `0` |
| The array `nums` should point to | heap | **never allocated** |
| Address `0x0` (the store target) | none, unmapped | not part of the stack, heap or any mapping |

Reading the variable `nums` (a stack access) is perfectly valid. The bug is using its value as an address. The program also makes no heap allocation of its own. The only heap block Valgrind sees is glibc's 4,096-byte stdout buffer, which is reported as "still reachable" only because the process was killed before normal exit cleanup.

## 5. Why the memory access is invalid

1. **At the language level:** C guarantees that a null pointer compares unequal to the address of every object, so it points to no object. Dereferencing it is explicitly undefined behaviour. The program has no right to expect any result at all.
2. **At the system level:** the OS leaves the lowest page(s) of virtual memory unmapped on purpose, so a NULL dereference faults instead of silently reading or writing data. On Linux, `vm.mmap_min_addr` (typically 64 KB) stops ordinary programs from mapping that range.

The crash is therefore the operating system's protection catching the bug. The bug itself is the unchecked `NULL` returned by `allocate_numbers`, used at line 32.

### Note on "deterministic"

Undefined behaviour does not guarantee a crash in general. An optimising compiler is allowed to assume a NULL dereference never happens and reorder or remove code around it. With this Makefile (`-g`, no `-O` flag, so no optimisation), on a system that keeps page 0 unmapped, the store is emitted as written and always faults. The crash is reliable because of the build and the platform, not because C promises it.

## 6. Design flaw behind the bug

`allocate_numbers` uses `NULL` to mean two different things:

- "the request was invalid" (`n <= 0`), and
- "`malloc` failed".

Its contract is that the return value may be `NULL`, but `main` treats it as always valid. The root cause is therefore a missing return-value check combined with an API whose failure value the caller ignores.

## 7. Evaluation of AI-proposed causes and fixes

> **To be completed with a real AI answer.** Ask an AI tool for possible causes and fixes for this crash (give it only the source of `crash_example.c`), then judge each suggestion below. Do not invent the AI's answer.

**AI-proposed causes:**

| AI claim | Verdict (correct / speculative / incorrect) | Reason, using sections 3-5 |
|---|---|---|
| _(paste)_ | | |

**AI-proposed fixes:**

| AI fix | Verdict | Reason |
|---|---|---|
| _(paste)_ | | |

Points to check the AI against:

- If it says `malloc` failed or returned NULL, that is **incorrect**. `malloc` is never called (step 2).
- If it calls this a stack overflow, a heap overflow, a buffer overflow or a use-after-free, that is **incorrect**. Valgrind says address 0 was never stack, heap or freed memory (section 2).
- If it says the crash is random or depends on memory state, that is **incorrect**. `n` is a constant (step 1).
- If its only fix is "change `n` to a positive number", that hides the bug for this input but leaves the unchecked return value in place.
- If it suggests removing `free(nums)`, that is unnecessary. `free(NULL)` is safe, and line 36 is never reached anyway.

## 8. Suggested fix (optional, not applied)

**This section is a suggestion only. The code was not modified.**

Check the return value before using it:

```c
nums = allocate_numbers(n);
if (nums == NULL)
{
    fprintf(stderr, "allocate_numbers failed for n=%d\n", n);
    return 1;
}
```

Optionally, validate the request at the call site (`if (n <= 0)`) so that "invalid request" and "out of memory" can be reported separately.
