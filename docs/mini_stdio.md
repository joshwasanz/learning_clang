# Build a small FILE stream in C

Start with [demo.c](../mini_stdio/demo.c). It recreates the 13 bytes in [sample.txt](../sample.txt) using all eight functions. The `mini_` prefix lets these functions coexist with the names in `<stdio.h>`.

## Build and run in WSL

```bash
cd ~/live-learning
work=$(mktemp -d)
gcc -std=c17 -Wall -Wextra -Wpedantic -g \
    mini_stdio/mini_stdio.c mini_stdio/mini_format.c mini_stdio/demo.c \
    -o "$work/demo"
"$work/demo" sample.txt "$work/copy.txt" && \
    cmp sample.txt "$work/copy.txt" && echo "Same bytes"
cat "$work/copy.txt"
```

You should see `Same bytes` and then `hi from file`. Each run of the block uses a fresh directory because `"wx"` refuses to replace an existing file. The program expects the words and spacing in this sample. It is an exercise in mixing different reads and writes.

## Read the code in this order

1. [mini_stdio.h](../mini_stdio/mini_stdio.h) defines `MiniFile`. Draw 16 boxes numbered 0 to 15 for its buffer.
2. [mini_stdio.c](../mini_stdio/mini_stdio.c) opens the file, reads bytes and lines, queues bytes and strings, and closes the stream. Find the four calls `open`, `read`, `write` and `close`. Those are where we ask Linux for help.
3. [mini_format.c](../mini_stdio/mini_format.c) builds formatted input and output on top of the byte functions. Read `peek_byte` before `mini_fscanf`. It explains how the space after `from` stays available to `mini_fgets`.
4. Compare [the public C functions](definition.md) and [the glibc code](gd.md) once you can trace this version.

## Trace the input

For a reader, `used` counts all bytes in the current block. `next` is the index we will read next. The unread count is `used - next`.

```text
index    0   1   2   3   4   5   6   7   8   9  10  11  12  13  14  15
byte     h   i       f   r   o   m       f   i   l   e  \n   -   -   -
```

| After this call | Result | next | used | Unread |
| --- | --- | ---: | ---: | ---: |
| `mini_fopen` | Open stream | 0 | 0 | 0 |
| First `mini_fgetc` | `'h'` | 1 | 13 | 12 |
| Second `mini_fgetc` | `'i'` | 2 | 13 | 11 |
| `mini_fscanf(in, "%7s", word)` | 1 assignment, `"from"` | 7 | 13 | 6 |
| `mini_fgets(rest, sizeof rest, in)` | `" file\n"` | 13 | 13 | 0 |

The first call to `mini_fgetc` sees `next == used`. It asks Linux for 16 bytes, gets 13, and returns the byte at index 0. The second call reads index 1 from memory.

When `next == used` again, only the **buffer** is empty. Try adding one more `mini_fgetc(in)` before closing the input. It will ask Linux for another block. A result of zero sets `in->eof`. A failed read sets `in->error`. Both return `MINI_EOF`, so keep the result in an `int` and check those flags before closing.

## Trace the output

For a writer, `used` is the number of bytes waiting to be sent. The next free slot is `buffer[used]` while there is room. We do not need `next` on this side.

| Call | Return value | Bytes waiting |
| --- | ---: | ---: |
| `mini_fputc('h', out)` | `'h'` | 1 |
| `mini_fprintf(out, "%c %s", 'i', "from")` | 6 | 7 |
| `mini_fputs(" file\n", out)` | 6 | 13 |
| `mini_fclose(out)` | 0 on success | All 13 sent, stream freed |

`mini_fputs` returns the length so `mini_fprintf` can reuse that count. Standard C only promises a nonnegative success value for `fputs`. Check every write and the close result.

## Watch the calls to Linux

Run this in the same shell after building. Use a new name for the traced output.

```bash
strace -yy -e trace=openat,read,write,close -o "$work/trace.log" \
    "$work/demo" sample.txt "$work/traced.txt"
grep -E 'sample\.txt|traced\.txt' "$work/trace.log"
```

Look for one `read` requesting 16 bytes and one `write` sending 13. To force a refill, change the array size in the header from `16` to `4` and rebuild. Predict the block sizes first. You should see `4 + 4 + 4 + 1` bytes transferred in each direction, and still get the same file.

## What this version supports

- Open an existing file with `"r"`, create or truncate with `"w"`, append with `"a"`, or exclusively create with `"wx"`.
- Input supports `%c`, `%d`, bounded words such as `%7s`, literal text, whitespace and `%%`. For a word, always leave one extra slot for `'\0'`. An unbounded `%s` is rejected. Pass addresses for input, such as `&age` or `word`.
- Output supports `%c`, `%d`, `%s`, literal text and `%%`. Pass values for output, such as `age` and `word`. The standard `va_` macros in `<stdarg.h>` let C access the arguments after `...`.
- Each stream has one direction. There is no seeking, thread locking, wide-character support, automatic flush at exit or full format parser. Close each successful open exactly once. Use standard C streams in production.
