# C file I/O, one call at a time

Section 3 of [plan.md](plan.md) asks what each function returns and what changes inside `FILE`. Start with [sample.txt](../sample.txt). It contains `hi from file\n`, where `\n` means one newline byte. **If you read the `h` once, how does the next call know to read `i`?** Both calls use the same stream, which remembers where you stopped.

| Task | Call | Success | What else can happen |
| --- | --- | --- | --- |
| Open a stream | `fopen(path, mode)` | A `FILE *` | `NULL` on failure |
| Read one byte | `fgetc(fp)` | Byte value as an `int` | `EOF` at end or on error |
| Read part or all of a line | `fgets(buf, size, fp)` | The pointer `buf` | `NULL` on error or end before any bytes |
| Read values by format | `fscanf(fp, format, ...)` | Number of assignments | Zero or a partial count on mismatch, possibly `EOF` on input failure |
| Write one byte | `fputc(ch, fp)` | Byte written as an `int` | `EOF` on error |
| Write a string | `fputs(str, fp)` | Any nonnegative value | `EOF` on error |
| Write formatted text | `fprintf(fp, format, ...)` | Number of bytes produced | Negative value on error |
| Close the stream | `fclose(fp)` | `0` | `EOF` on error |

## 1. What is a FILE?

A **file** holds the bytes. A **stream** is an open connection through which your program reads or writes them. A **buffer** is a temporary area of memory that lets the library move several bytes at once.

```c
#include <stdio.h>  // Gives you FILE, EOF, and the functions in this guide.
FILE *fp;           // Declares a pointer. This line alone opens nothing.
```

On your Ubuntu WSL installation, glibc 2.43 defines the name `FILE` like this in `/usr/include/x86_64-linux-gnu/bits/types/FILE.h`.

```c
struct _IO_FILE;              // Tell C that a struct with this tag exists.
typedef struct _IO_FILE FILE; // Give that same type the shorter name FILE.
```

Here are selected fields from `/usr/include/x86_64-linux-gnu/bits/types/struct_FILE.h`. This sketch omits fields. Use `<stdio.h>` in your code and let the library manage the struct.

```c
struct _IO_FILE {
    int _flags;           // Bits record conditions such as EOF and errors.
    char *_IO_read_ptr;   // Address of the next buffered byte to read.
    char *_IO_read_end;   // Address just past the available input.
    char *_IO_read_base;  // Start of the input area.
    char *_IO_write_base; // Start of the output area.
    char *_IO_write_ptr;  // Where the next buffered output byte goes.
    char *_IO_write_end;  // End of the current output area.
    char *_IO_buf_base;   // Start of the underlying buffer.
    char *_IO_buf_end;    // Address just past that buffer.
    // ... other fields ...
    int _fileno;          // Linux file descriptor, an integer used by the OS.
    // ... other fields ...
};
```

Think of `change_name(&ops1)` in [structs.c](../structs.c). Passing a pointer lets the function change the original struct. Likewise, `fgetc(fp)` gets a copy of the address in `fp` and can move `_IO_read_ptr` inside the shared object. **The address in `fp` stays the same.**

```text
After glibc fills the input buffer with all 13 bytes of sample.txt

byte index       0   1   2   3   4   5   6   7   8   9  10  11  12   13
contents         h   i       f   r   o   m       f   i   l   e  \n   end
before reading   ^
after one byte       ^
after two bytes          ^
```

The kernel may already have supplied all 13 bytes while your program has consumed only two. That is why reading one byte at a time need not make one Linux system call per byte.

## 2. Follow the eight functions

The commented lines below are **prototypes**. They tell you how to call each function. The numbered steps explain what its implementation does for an ordinary buffered file on your system. Other C libraries can organize `FILE` differently.

Read a prototype from the function name outward. The type on the left is the return type. The parentheses list the inputs. `const char *` lets the function read the text without changing it. `restrict` is a promise about how pointers access memory. For these examples, keep the destination array separate from the stream's internal storage.

### fopen - open a file

```c
FILE *fopen(                    // Returns a pointer to a new stream, or NULL.
    const char *restrict path,  // File name, such as "sample.txt".
    const char *restrict mode   // How to open it, such as "r".
);
```

1. `fopen("sample.txt", "r")` looks up the path relative to the program's working directory.
2. glibc asks Linux to open the file. On success it records the descriptor in `_fileno` and sets up the stream's flags and pointers. Buffer allocation can wait until the first read.
3. Store the result in `FILE *fp`. If `fp == NULL`, report the failure and stop before using it.

| Mode | Effect |
| --- | --- |
| `"r"` | Read an existing file from the beginning. |
| `"w"` | Create a file or **erase its existing contents immediately** on successful open. |
| `"a"` | Create if needed and append writes at the end. |
| `"wx"` | Create a new output file. Fail if it already exists. |

### fgetc - read one byte

```c
int fgetc(       // Holds every possible unsigned byte value plus EOF.
    FILE *stream // Read from this open stream.
);
```

1. If `_IO_read_ptr` has reached `_IO_read_end`, glibc tries to refill the buffer. If there is no more input or a read fails, it sets the corresponding flag and returns `EOF`.
2. Otherwise it reads the byte at the current pointer as an `unsigned char` and advances the pointer by one.
3. It returns the byte as an `int`. In `sample.txt` the first two results are `'h'` and `'i'`. Store each result in an `int` so you can test for `EOF` before converting it to a `char`.

### fgets - read a line or as much as fits

```c
char *fgets(              // Returns buf on success or NULL on failure/end.
    char *restrict buf,   // Your array receives the text.
    int size,             // Capacity, including space for the final '\0'.
    FILE *restrict stream // Read from the current position.
);
```

1. With `char buf[5]`, the call `fgets(buf, sizeof buf, fp)` has room for four input bytes and a string terminator.
2. It copies bytes into your array and advances the stream. It stops after a newline, after `size - 1` bytes, or at end of input. A newline that fits is included.
3. On success it adds `'\0'` in your array and returns `buf`. The terminator consumes no file byte. A final line without a newline still counts as a successful read if any bytes were copied.
4. On a read error or end before any bytes, it returns `NULL`. Check `ferror(fp)` before closing. Only use the array after a successful call.

Try tracing repeated calls from the **start** of `sample.txt` with that five-byte array.

| Call | String returned in `buf` | Next unread byte |
| --- | --- | --- |
| 1 | `"hi f"` | `'r'` |
| 2 | `"rom "` | `'f'` |
| 3 | `"file"` | `'\n'` |
| 4 | `"\n"` | No bytes left |
| 5 | `NULL` returned | End of file detected |

In [reading_files.c](../reading_files.c), `printf("%s\n", buffer)` adds a second newline when `fgets` kept the first one. To print the text exactly as read, use `fputs(buffer, stdout)`. Here `stdout` is the standard output stream, usually your terminal.

### fscanf - read values using a format

```c
int fscanf(                   // Returns the number of items assigned, or EOF.
    FILE *restrict stream,    // Read from this stream.
    const char *restrict fmt, // Describes the input, such as "%7s %d".
    ...                       // Addresses where the converted values go.
);
```

1. Suppose the next input is `Ada 42\n`. Declare `char name[8];` and `int age;`.
2. Call `int count = fscanf(fp, "%7s %d", name, &age);`. The `%7s` skips leading whitespace and stores up to seven non-whitespace bytes plus `'\0'`. The array name supplies the address of its first element.
3. The format's space skips whitespace. The `%d` converts `42` to an integer and stores it at `&age`. The next unread byte is `'\n'`, so a following `fgets` can return just that newline.
4. Check `count == 2` before using both values. For `Ada hello` you get `1`. A first conversion that fails to match, such as `%d` on `Ada`, gives `0`. An input failure before the first conversion completes gives `EOF`.

A mismatch can leave the offending byte unread. Repeating the same call without handling it can loop forever.

### fputc - write one byte

```c
int fputc(        // Returns the byte written as an int, or EOF on error.
    int ch,       // The byte to write, such as 'h' or '\n'.
    FILE *stream  // Destination stream.
);
```

1. `fputc('h', out)` converts the input to an `unsigned char`.
2. When space is available, glibc stores the byte at `_IO_write_ptr` and advances that pointer. If the buffer is full, it may first send pending bytes to Linux.
3. Check for `EOF`. Success here means the stream accepted the byte. A later flush can still fail.

### fputs - write a string

```c
int fputs(                    // Returns a nonnegative value or EOF on error.
    const char *restrict str, // Read this string up to its first '\0'.
    FILE *restrict stream     // Write to this stream.
);
```

1. `fputs(" file\n", out)` finds the end of the string.
2. It sends six bytes to the stream, including the leading space and the newline. It leaves out `'\0'` and adds no newline of its own.
3. Buffered bytes advance the write pointer. Test the result against `EOF`. Do not use the result as a byte count.

### fprintf - format values and write the result

```c
int fprintf(                  // Returns the byte count or a negative error.
    FILE *restrict stream,    // Destination, such as out or stdout.
    const char *restrict fmt, // Format string, such as "%c %s".
    ...                       // Values to insert in the same order.
);
```

1. `fprintf(out, "%c %s", 'i', "from")` reads the format from left to right.
2. It produces the character `i`, one literal space, then the string `from`. The stream accepts these bytes and may flush as needed.
3. The result is `6` for `"i from"`. Check for a value below zero on failure. Compare this with `fscanf`, which counts assignments.

### fclose - finish and release the stream

```c
int fclose(      // Returns 0 on success or EOF on failure.
    FILE *stream // The open stream you are finished using.
);
```

1. For an output stream, glibc tries to send any pending bytes to Linux. This can reveal a write error even when every earlier write succeeded.
2. It closes the file descriptor and releases the stream's resources.
3. Check the result. Even if the call failed, the stream is finished. Never read, write, or call `fclose` again through that pointer.

## 3. Run all eight functions together

Start with a fresh read of `sample.txt`. The goal is to recreate its one line in a new file, `copy.txt`. This exercise expects the specific words and spacing in the sample.

| Step | Call | Result | Unread input or accumulated output |
| --- | --- | --- | --- |
| 1 | `fopen("sample.txt", "r")` | Input stream | `"hi from file\n"` |
| 2 | `fgetc(in)` | `'h'` | `"i from file\n"` |
| 3 | `fgetc(in)` | `'i'` | `" from file\n"` |
| 4 | `fscanf(in, "%7s", word)` | `1`, with `word` set to `"from"` | `" file\n"` |
| 5 | `fgets(rest, sizeof rest, in)` | `rest` contains `" file\n"` | No input left |
| 6 | `fclose(in)` | `0` | Input closed |
| 7 | `fopen("copy.txt", "wx")` | Output stream | `""` |
| 8 | `fputc(first, out)` | `'h'` | `"h"` |
| 9 | `fprintf(out, "%c %s", second, word)` | `6` | `"hi from"` |
| 10 | `fputs(rest, out)` | Nonnegative | `"hi from file\n"` |
| 11 | `fclose(out)` | `0` | Output flushed and closed |

Save this block as `demo.c` beside `sample.txt` to try it.

```c
#include <stdio.h>                              // All the stream functions.

int main(void) {
    FILE *in = fopen("sample.txt", "r");        // Open the existing sample.
    if (in == NULL) {                           // No stream to read from.
        perror("sample.txt");                   // Show the system's reason.
        return 1;                               // Report failure to the shell.
    }

    char word[8];                               // Seven bytes plus '\0'.
    char rest[32];                              // Space for the rest of the line.
    int first = fgetc(in);                      // Expect 'h'.
    int second = fgetc(in);                     // Expect 'i'.
    if (first == EOF || second == EOF ||        // Stop if either byte is missing.
        fscanf(in, "%7s", word) != 1 ||         // Expect one word, "from".
        fgets(rest, sizeof rest, in) == NULL) { // Expect " file\n".
        if (ferror(in))                         // Did an input operation fail?
            perror("read");                     // Report an I/O error.
        else
            fputs("Incomplete sample\n", stderr); // Ended too soon.
        fclose(in);                             // Release the input on failure.
        return 1;
    }
    if (fclose(in) == EOF) {                    // Done with the input stream.
        perror("close input");
        return 1;
    }

    FILE *out = fopen("copy.txt", "wx");        // Keep any existing copy safe.
    if (out == NULL) {
        perror("copy.txt");                     // For example, it already exists.
        return 1;
    }

    int failed = 0;                             // Remember an output failure.
    if (fputc(first, out) == EOF ||             // Write 'h'.
        fprintf(out, "%c %s", second, word) < 0 || // Write "i from".
        fputs(rest, out) == EOF) {              // Write " file\n".
        perror("write");
        failed = 1;
    }
    if (fclose(out) == EOF) {                   // Always close, even after errors.
        perror("close output");                 // A delayed write may fail here.
        failed = 1;
    }
    return failed;                              // 0 means success, 1 means failure.
}
```

C checks `||` from left to right and stops at the first true condition. That is why a failed read skips the remaining reads, and why `fclose(out)` gets its own check.

```bash
cd ~/live-learning
gcc -std=c17 -Wall -Wextra -Wpedantic demo.c -o demo
./demo
cat copy.txt
cmp sample.txt copy.txt && echo "Same bytes"
```

The first successful run should print

```text
hi from file
Same bytes
```

On a second run, `"wx"` protects the existing copy. Pick a fresh output name in the code and recompile if you want another copy.

## 4. Apply it to reading_files.c

1. Check `fp == NULL` immediately after `fopen`. If opening failed, call `perror("text.txt")` and return `1`.
2. Keep the `while (fgets(buffer, sizeof buffer, fp) != NULL)` loop. The read itself tells you whether you have text to process.
3. Inside the loop, use `fputs(buffer, stdout)` to avoid extra blank lines.
4. After the loop, check `ferror(fp)` for a read error. `feof(fp)` reports whether a read has encountered the end. It cannot predict the next read.
5. Close the stream once. Return `0` when everything succeeded. The current `return 1;` tells the shell that the program failed even on a successful read.

## Further reading

Follow the same example through the [actual glibc implementations](gd.md), with source comments and a Linux system call trace.

- The GNU C Library manual explains [opening modes](https://sourceware.org/glibc/manual/2.43/html_node/Opening-Streams.html), [line input](https://sourceware.org/glibc/manual/2.43/html_node/Line-Input.html), [byte and string output](https://sourceware.org/glibc/manual/2.43/html_node/Simple-Output.html), and [formatted output](https://sourceware.org/glibc/manual/2.43/html_node/Formatted-Output-Functions.html).
- The Linux manual documents [formatted input return values](https://man7.org/linux/man-pages/man3/scanf.3.html) and [errors when closing a stream](https://www.man7.org/linux/man-pages/man3/fclose.3.html).
