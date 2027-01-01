# Inside glibc file I/O

[Learning plan](plan.md) · [How to call each function](definition.md)

**Why do four reads in C turn into one Linux `read`?** Follow the 13 bytes of [sample.txt](../sample.txt) through the same program you saw in `definition.md`. This time, look inside the library.

| Follow a call | Where to look | What changes in the example |
| --- | --- | --- |
| [fopen](#fopen) | `__fopen_internal` | A stream gets a file descriptor. |
| [fgetc](#fgetc) | `_IO_getc` | The first call fills the buffer. Two calls consume `hi`. |
| [fscanf](#fscanf) | `__isoc99_fscanf` | Skip one space, store `from`, leave the next space. |
| [fgets](#fgets) | `_IO_fgets` | Copy `" file\n"` and add a zero byte in your array. |
| [fputc](#fputc) | `fputc` | Start the output buffer with `h`. |
| [fprintf](#fprintf) | `__fprintf` | Append `"i from"` using `%c %s`. |
| [fputs](#fputs) | `_IO_fputs` | Append the last six bytes. |
| [fclose](#fclose) | `_IO_new_fclose` | Flush pending output and release the stream. |
| [Trace it yourself](#trace-it-yourself) | `strace` | See the calls that actually reach Linux. |

## How to read the code

These are the **actual function bodies** from Ubuntu's `glibc-source 2.43-2ubuntu2.9`. The examples use `gcc -std=c17` and an ordinary file. The eight entry functions appear in full. Under them, selected parts of larger helpers follow the branches this example uses.

- Comments beginning with `// L` are the walkthrough. The number points to the original source line. A comment can cover a statement split across several lines. Gaps between selected ranges are marked.
- `fp->field` means `(*fp).field`. For example, `fp->_fileno` reads an integer inside the object at `fp`.
- `&` takes an address in `&obj`. Between two integers it tests bits. `flags |= BIT` sets a bit and `flags &= ~BIT` clears it.
- `weak_alias`, `strong_alias` and `versioned_symbol` connect names to implementations. They run when building the library. Calling an alias does not add a second function call.
- `CHECK_FILE` is a debug check. In a normal build it can expand to an empty statement. Always check the result of `fopen` yourself.
- The lock protects shared stream state when several threads may use it. `__glibc_unlikely(test)` still checks `test`. It tells the compiler which result the authors expect less often.

## What the pointer points to

*`libio/bits/types/FILE.h` · 4-7*

```c
// L4  Declare the struct tag so it can be used before the full definition.
struct _IO_FILE;

/* The opaque type of streams.  This is the definition used elsewhere.  */
// L7  FILE is another name for this struct.
typedef struct _IO_FILE FILE;
```

*`libio/libioP.h` · 326-330*

```c
// L326  glibc puts a FILE and a table pointer together.
struct _IO_FILE_plus
{
  // L328  The first member holds the stream state your FILE * points to.
  FILE file;
  // L329  The table holds function pointers for this kind of stream.
  const struct _IO_jump_t *vtable;
};
```

*`libio/bits/types/struct_FILE.h` · 51-63, 74-75*

```c
struct _IO_FILE
{
  // L53  This integer also holds the EOF and error bits.
  int _flags;           /* High-order word is _IO_MAGIC; rest is flags. */

  /* The following pointers correspond to the C++ streambuf protocol. */
  // L56  The next input byte lives here. Reading advances this pointer.
  char *_IO_read_ptr;   /* Current read pointer */
  // L57  Stop before this address. It is one byte past the available data.
  char *_IO_read_end;   /* End of get area. */
  // L58  The input area starts here.
  char *_IO_read_base;  /* Start of putback+get area. */
  // L59  Pending output starts here.
  char *_IO_write_base; /* Start of put area. */
  // L60  This is the next place to store a byte.
  char *_IO_write_ptr;  /* Current put pointer. */
  // L61  Reaching this limit sends the next byte through a helper.
  char *_IO_write_end;  /* End of put area. */
  // L62  The memory reserved for buffering starts here.
  char *_IO_buf_base;   /* Start of reserve area. */
  // L63  This is one past the end of that memory.
  char *_IO_buf_end;    /* End of reserve area. */

// ...

// L74  Linux uses this integer to identify the open file.
int _fileno;
// L75  Additional options occupy a 24-bit field.
int _flags2:24;
```

For a regular file, the table selects these functions. When you see `_IO_SYSREAD` later, follow the `read` entry.

*`libio/vtables.c` · 145-147, 149, 155-157, 159*

```c
// L145  Put a byte when the usual write path cannot proceed.
JUMP_INIT (overflow, _IO_file_overflow),
// L146  Make input available without consuming the next byte.
JUMP_INIT (underflow, _IO_file_underflow),
// L147  Make input available and consume one byte.
JUMP_INIT (uflow, _IO_default_uflow),

// ...

// L149  Write a block of bytes.
JUMP_INIT (xsputn, _IO_file_xsputn),

// ...

// L155  Allocate the file buffer.
JUMP_INIT (doallocate, _IO_file_doallocate),
// L156  Read through the descriptor.
JUMP_INIT (read, _IO_file_read),
// L157  Write through the descriptor.
JUMP_INIT (write, _IO_new_file_write),

// ...

// L159  Close the descriptor.
JUMP_INIT (close, _IO_file_close),
```

## fopen

**Call** `FILE *in = fopen("sample.txt", "r");`

### Step 1. Find the public name

*`libio/iofopen.c` · 83-91*

```c
// L83  Return a stream pointer, or NULL on failure.
FILE *
// L84  The implementation accepts the filename and mode strings.
_IO_new_fopen (const char *filename, const char *mode)
{
  // L86  Pass both strings to the worker. The last flag selects the normal fopen path.
  return __fopen_internal (filename, mode, 1);
}

// L89  Give the implementation another internal name.
strong_alias (_IO_new_fopen, __new_fopen)
// L90  Export the historical _IO_fopen name.
versioned_symbol (libc, _IO_new_fopen, _IO_fopen, GLIBC_2_1);
// L91  Export the name you call in C, fopen.
versioned_symbol (libc, __new_fopen, fopen, GLIBC_2_1);
```

### Step 2. Allocate the stream

*`libio/iofopen.c` · 55-81*

```c
// L55  The worker also returns a FILE pointer.
FILE *
// L56  is32 distinguishes the normal open path from the large-file variant.
__fopen_internal (const char *filename, const char *mode, int is32)
{
  // L58  Define a private struct that stores related objects together.
  struct locked_FILE
  {
    // L60  The first member contains the FILE and its operation table.
    struct _IO_FILE_plus fp;
// L61  Compile the next field when thread-safe I/O is enabled.
#ifdef _IO_MTSAFE_IO
    // L62  Store this stream's lock in the same allocation.
    _IO_lock_t lock;
// L63  End the optional lock field.
#endif
    // L64  Reserve space for wide-character state, even for this byte example.
    struct _IO_wide_data wd;
  // L65  Finish the type, declare new_f and allocate one block for all of it.
  } *new_f = (struct locked_FILE *) malloc (sizeof (struct locked_FILE));

  // L67  Did malloc fail?
  if (new_f == NULL)
    // L68  No object exists, so return NULL.
    return NULL;
// L69  Only a build with locking needs the next assignment.
#ifdef _IO_MTSAFE_IO
  // L70  Point the FILE's lock field at the lock in the allocated block.
  new_f->fp.file._lock = &new_f->lock;
// L71  Finish the locking setup.
#endif
  // L72  Initialize stream fields, including the wide-character state.
  _IO_no_init (&new_f->fp.file, 0, 0, &new_f->wd, &_IO_wfile_jumps);
  // L73  Select the operations for a normal file.
  _IO_JUMPS (&new_f->fp) = &_IO_file_jumps;
  // L74  Set up the initial closed state shown below.
  _IO_new_file_init_internal (&new_f->fp);
  // L75  Parse the mode and try to open the pathname.
  if (_IO_file_fopen ((FILE *) new_f, filename, mode, is32) != NULL)
    // L76  On success, choose any requested mapping behavior and return the FILE.
    return __fopen_maybe_mmap (&new_f->fp.file);

  // L78  On failure, remove the stream from glibc's list.
  _IO_un_link (&new_f->fp);
  // L79  Release the block allocated on line 65.
  free (new_f);
  // L80  Signal that the open failed.
  return NULL;
}
```

The nested first members explain the cast on line 75. The outer object starts with `fp`, and `fp` starts with `file`. All three start at the same address. Line 76 returns the address of that inner `FILE`.

*`libio/fileops.c` · 105-116*

```c
// L105  This initializer changes the object through a pointer.
void
// L106  It receives the combined FILE and operation table.
_IO_new_file_init_internal (struct _IO_FILE_plus *fp)
{
  /* POSIX.1 allows another file handle to be used to change the position
     of our file descriptor.  Hence we actually don't know the actual
     position before we do the first fseek (and until a following fflush). */
  // L111  Mark the cached file offset as unknown.
  fp->file._offset = _IO_pos_BAD;
  // L112  Mark the stream closed while setup is in progress.
  fp->file._flags |= CLOSED_FILEBUF_FLAGS;

  // L114  Register the stream in glibc's list.
  _IO_link_in (fp);
  // L115  No descriptor has been assigned yet.
  fp->file._fileno = -1;
}
```

### Step 3. Turn the mode into flags

`_IO_file_fopen` is connected to `_IO_new_file_fopen` in `fileops.c`. Two sets of flags matter. Linux uses `O_RDONLY` and friends. glibc uses flags such as `_IO_NO_WRITES` to check later operations.

*`libio/fileops.c` · 244-277, 291-294, 315-316, 392-394*

```c
// L244  The mode parser returns a FILE pointer.
FILE *
// L245  Reuse the allocated stream, filename and mode.
_IO_new_file_fopen (FILE *fp, const char *filename, const char *mode,
                    // L246  Keep the large-file option for the open call.
                    int is32not64)
{
  // L248  Start with no extra flags. omode will hold the access mode.
  int oflags = 0, omode;
  // L249  Track which operations glibc should allow.
  int read_write;
  // L250  Request read and write permissions for new files, subject to the umask.
  int oprot = 0666;
  // L251  Index the optional mode letters.
  int i;
  // L252  Save the result of opening the descriptor.
  FILE *result;
  // L253  This pointer is used for an optional character encoding.
  const char *cs;
  // L254  Remember the last recognized mode letter.
  const char *last_recognized;

  // L256  Reject an already open stream.
  if (_IO_file_is_open (fp))
    // L257  Return failure in that case.
    return NULL;
  // L258  Read the first character of the mode string.
  switch (*mode)
    {
    // L260  Our input mode begins here.
    case 'r':
      // L261  Ask Linux for read-only access.
      omode = O_RDONLY;
      // L262  Tell glibc to reject writes on this stream.
      read_write = _IO_NO_WRITES;
      // L263  Leave the switch.
      break;
    // L264  The output mode "wx" starts here.
    case 'w':
      // L265  Ask Linux for write-only access.
      omode = O_WRONLY;
      // L266  Create a file or truncate an existing one unless x prevents opening it.
      oflags = O_CREAT|O_TRUNC;
      // L267  Reject reads on this stream.
      read_write = _IO_NO_READS;
      // L268  Leave the switch.
      break;
    // L269  Append mode also writes only.
    case 'a':
      // L270  Request write access.
      omode = O_WRONLY;
      // L271  Create if absent and append each write at the end.
      oflags = O_CREAT|O_APPEND;
      // L272  Remember both restrictions inside the FILE.
      read_write = _IO_NO_READS|_IO_IS_APPENDING;
      // L273  Leave the switch.
      break;
    // L274  An unknown first letter is invalid.
    default:
      // L275  Set errno so the caller can find out why.
      __set_errno (EINVAL);
      // L276  Return NULL.
      return NULL;
    }

// ...

// L291  The later loop encounters x in "wx".
case 'x':
  // L292  Add exclusive creation. An existing copy.txt makes open fail.
  oflags |= O_EXCL;
  // L293  Remember the position of this letter.
  last_recognized = mode;
  // L294  Continue scanning the optional letters.
  continue;

// ...

// L315  Combine the access mode and extra flags and open the file.
result = _IO_file_open (fp, filename, omode|oflags, oprot, read_write,
                        // L316  Pass along the large-file selection.
                        is32not64);

// ...

  // L392  Return the resulting FILE pointer after optional encoding setup.
  return result;
}
// L394  Connect the internal name used by __fopen_internal to this function.
libc_hidden_ver (_IO_new_file_fopen, _IO_file_fopen)
```

### Step 4. Ask Linux to open the file

*`libio/fileops.c` · 213-241*

```c
// L213  The return value is the stream pointer if setup succeeds.
FILE *
// L214  Take a stream, pathname, flags and creation permissions.
_IO_file_open (FILE *fp, const char *filename, int posix_mode, int prot,
               // L215  Receive the glibc flags and large-file choice separately.
               int read_write, int is32not64)
{
  // L217  Hold the integer descriptor returned by the open wrapper.
  int fdesc;
  // L218  Does the stream request the non-cancellable variant?
  if (__glibc_unlikely (fp->_flags2 & _IO_FLAGS2_NOTCANCEL))
    // L219  Use that variant if requested.
    fdesc = __open_nocancel (filename,
                             // L220  Include the large-file flag when needed.
                             posix_mode | (is32not64 ? 0 : O_LARGEFILE), prot);
  // L221  Our simple "r" and "wx" modes take this path.
  else
    // L222  Call glibc's open wrapper. On this machine it uses Linux openat.
    fdesc = __open (filename, posix_mode | (is32not64 ? 0 : O_LARGEFILE), prot);
  // L223  A negative descriptor means the open failed.
  if (fdesc < 0)
    // L224  Return failure so the outer worker frees its allocation.
    return NULL;
  // L225  Save the descriptor in the FILE. In the trace this was 3.
  fp->_fileno = fdesc;
  // L226  Replace just the read, write and append bits.
  _IO_mask_flags (fp, read_write,_IO_NO_READS+_IO_NO_WRITES+_IO_IS_APPENDING);
  /* For append mode, send the file offset to the end of the file.  Don't
     update the offset cache though, since the file handle is not active.  */
  // L229  Check the append and no-read bits together.
  if ((read_write & (_IO_IS_APPENDING | _IO_NO_READS))
      // L230  Only append-only mode takes this branch.
      == (_IO_IS_APPENDING | _IO_NO_READS))
    {
      // L232  Move to the end for that mode.
      off64_t new_pos = _IO_SYSSEEK (fp, 0, _IO_seek_end);
      // L233  A pipe cannot seek. Treat other seek failures as errors.
      if (new_pos == _IO_pos_BAD && errno != ESPIPE)
        {
          // L235  Close the descriptor acquired above.
          __close_nocancel (fdesc);
          // L236  Report the failed open.
          return NULL;
        }
    }
  // L239  Ensure the stream is on the list of open streams.
  _IO_link_in ((struct _IO_FILE_plus *) fp);
  // L240  Hand back the initialized object.
  return fp;
}
```

For `"r"`, `__fopen_maybe_mmap` simply returns the same pointer. The optional `m` flag was absent. **At this point no bytes of `sample.txt` have been read.**

## fgetc

**Calls** `int first = fgetc(in);` followed by `int second = fgetc(in);`

*`libio/getc.c` · 32-43, 47-48*

```c
// L32  An int can represent every possible byte and the special value EOF.
int
// L33  Both public names below use this function.
_IO_getc (FILE *fp)
{
  // L35  Keep the result while releasing the lock.
  int result;
  // L36  Perform the optional debug check.
  CHECK_FILE (fp, EOF);
  // L37  Can glibc safely skip locking?
  if (!_IO_need_lock (fp))
    // L38  If yes, read and return immediately.
    return _IO_getc_unlocked (fp);
  // L39  Otherwise lock the stream.
  _IO_acquire_lock (fp);
  // L40  Read exactly one byte or get EOF.
  result = _IO_getc_unlocked (fp);
  // L41  Release the lock before returning.
  _IO_release_lock (fp);
  // L42  Return the saved result.
  return result;
}

// ...

// L47  Export getc.
weak_alias (_IO_getc, getc)
// L48  Export fgetc using that same body.
weak_alias (_IO_getc, fgetc)
```

*`libio/libio.h` · 163*

```c
// L163  The unlocked operation expands to the macro below.
#define _IO_getc_unlocked(_fp) __getc_unlocked_body (_fp)
```

*`libio/bits/types/struct_FILE.h` · 113-115*

```c
// L113  L114 tests whether the input buffer is empty. L115 chooses refill or consume.
#define __getc_unlocked_body(_fp)                                       \
  (__glibc_unlikely ((_fp)->_IO_read_ptr >= (_fp)->_IO_read_end)        \
   ? __uflow (_fp) : *(unsigned char *) (_fp)->_IO_read_ptr++)
```

Read `condition ? a : b` as “if the condition is true, use a, otherwise use b.” The first call takes `__uflow`. The second takes `*(unsigned char *) (_fp)->_IO_read_ptr++`. The `++` moves the pointer after taking its old address. The `*` gets the byte at that old address.

### First call, fill the buffer

`__uflow` checks that byte input is allowed. With an empty ordinary stream it calls the table's `uflow` operation.

*`libio/genops.c` · 385-392*

```c
// L385  Return a byte value or EOF.
int
// L386  This is the ordinary file's consume-one-byte helper.
_IO_default_uflow (FILE *fp)
{
  // L388  Ask underflow to make a byte available without advancing.
  int ch = _IO_UNDERFLOW (fp);
  // L389  Did the refill fail or reach the end?
  if (ch == EOF)
    // L390  Pass EOF back without touching the pointer.
    return EOF;
  // L391  Read the first available byte and advance by one.
  return *(unsigned char *) fp->_IO_read_ptr++;
}
```

Line 388 runs the next code **before** line 391. The underflow helper checks the stream, allocates a buffer if needed and asks Linux for a block.

*`libio/fileops.c` · 502-512, 514-515, 522-523, 548-563, 568-574*

```c
// L502  A previous read already found the end.
if (fp->_flags & _IO_EOF_SEEN)
  // L503  Keep returning EOF until the stream state changes.
  return EOF;

// L505  Was reading forbidden by the open mode?
if (fp->_flags & _IO_NO_READS)
  {
    // L507  Remember an error on the stream.
    fp->_flags |= _IO_ERR_SEEN;
    // L508  Set the bad-descriptor error code.
    __set_errno (EBADF);
    // L509  Signal failure.
    return EOF;
  }
// L511  If bytes are available already, avoid a Linux call.
if (fp->_IO_read_ptr < fp->_IO_read_end)
  // L512  Peek at the current byte without advancing.
  return *(unsigned char *) fp->_IO_read_ptr;

// ...

// L514  Does this stream still need buffer memory?
if (fp->_IO_buf_base == NULL)
  {

// ...

  // L522  Allocate the buffer. The trace below requested 4096 bytes.
  _IO_doallocbuf (fp);
}

// ...

// L548  Start the read pointers at the beginning.
fp->_IO_read_base = fp->_IO_read_ptr = fp->_IO_buf_base;
// L549  Until the read completes, mark the input empty.
fp->_IO_read_end = fp->_IO_buf_base;
// L550  Reset all three output pointers to the same starting address.
fp->_IO_write_base = fp->_IO_write_ptr = fp->_IO_write_end
  = fp->_IO_buf_base;

// L553  Dispatch to the table's read operation.
count = _IO_SYSREAD (fp, fp->_IO_buf_base,
                     // L554  Subtract buffer addresses to get the capacity in bytes.
                     fp->_IO_buf_end - fp->_IO_buf_base);
// L555  Check for end of file or error.
if (count <= 0)
  {
    // L557  Zero bytes means end of file.
    if (count == 0)
      // L558  Set the end indicator.
      fp->_flags |= _IO_EOF_SEEN;
    // L559  A negative result means an error.
    else
      // L560  Set the error indicator and count zero usable bytes.
      fp->_flags |= _IO_ERR_SEEN, count = 0;
}
// L562  Advance the end pointer by the number of bytes actually read.
fp->_IO_read_end += count;
// L563  No bytes became available.
if (count == 0)

// ...

      // L568  Discard the cached offset.
      fp->_offset = _IO_pos_BAD;
      // L569  Report EOF for either kind of failure.
      return EOF;
    }
  // L571  Is the cached offset known?
  if (fp->_offset != _IO_pos_BAD)
    // L572  If so, adjust it by the number read.
    _IO_pos_adjust (fp->_offset, count);
  // L573  Return the first byte without consuming it. The caller advances.
  return *(unsigned char *) fp->_IO_read_ptr;
}
```

*`libio/fileops.c` · 1191-1197*

```c
// L1191  A signed count can represent a negative error.
ssize_t
// L1192  Accept the destination and its capacity.
_IO_file_read (FILE *fp, void *buf, ssize_t size)
{
  // L1194  Select the kind of read wrapper.
  return (__builtin_expect (fp->_flags2 & _IO_FLAGS2_NOTCANCEL, 0)
          // L1195  Use a non-cancellable read only if requested.
          ? __read_nocancel (fp->_fileno, buf, size)
          // L1196  Normally pass the descriptor, buffer and size to read.
          : __read (fp->_fileno, buf, size));
}
```

### Second call, use memory

| Moment | Bytes consumed | Bytes available | Next byte |
| --- | ---: | ---: | --- |
| Immediately after the refill | 0 | 13 | `h` |
| After `first` | 1 | 12 | `i` |
| After `second` | 2 | 11 | space |

The second call never reaches `__read`. Its byte was already sitting in the buffer.

## fscanf

**Call** `char word[8]; int items = fscanf(in, "%7s", word);`

I checked the compiled C17 demo with `nm -u`. The symbol it uses is `__isoc99_fscanf`. glibc also ships older and C23 entry points. The name comes from the declarations in `<stdio.h>`.

*`stdio-common/isoc99_fscanf.c` · 23-34*

```c
// L23  Return the number of assignments, or EOF for an early input failure.
int
// L24  The dots allow a variable number of destination addresses.
__isoc99_fscanf (FILE *stream, const char *format, ...)
{
  // L26  Declare a cursor for those extra arguments.
  va_list arg;
  // L27  Save the parser's result here.
  int done;

  // L29  Start reading arguments after format. The first one is word.
  va_start (arg, format);
  // L30  Let the shared scanner parse the format using ISO C99 rules for %a.
  done = __vfscanf_internal (stream, format, arg, SCANF_ISOC99_A);
  // L31  Finish using the argument list.
  va_end (arg);

  // L33  Return the scanner's answer. For our one word it is 1.
  return done;
}
```

### Inside the scanner for %7s

The shared scanner handles many formats in over 3,000 lines. These are the statements for an ordinary narrow string stored in an existing array. The width limits the input bytes. Keep an extra byte for `'\0'`.

*`stdio-common/vfscanf-internal.c` · 534-539, 673-675, 680, 685-691*

```c
  // L534  Begin with no explicit width.
  width = 0;
  // L535  Check whether the next format character is a digit.
  if (ISDIGIT (*f))
    // L536  Parse the 7 and advance the format pointer to s.
    width = read_int (&f);
// L537  Another parsing path can also arrive at this label.
got_width:
  // L538  Was there no positive width?
  if (width == 0)
    // L539  Mark an unspecified width with -1. Here the width stays 7.
    width = -1;

// ...

// L673  Read s and advance the format pointer.
fc = *f++;
// L674  Most conversions skip leading whitespace.
if (skip_space || (fc != L_('[') && fc != L_('c')
                   // L675  The exceptions listed here include %c. Our %s skips spaces.
                   && fc != L_('C') && fc != L_('n')))

// ...

// L680  Begin checking input bytes.
do

// ...

  // L685  Read a byte and check for an interrupted input operation.
  if (__builtin_expect ((c == EOF || inchar () == EOF)
                        // L686  EINTR means the read was interrupted.
                        && errno == EINTR, 0))
    // L687  Follow the scanner's input failure path if interrupted.
    input_error ();
// L688  Repeat while the byte is whitespace. This consumes the first space.
while (ISSPACE (c));
// L689  Restore the saved error number after the whitespace check.
__set_errno (save_errno);
// L690  Put back the first non-space byte so the conversion can read f.
ungetc (c, s);
// L691  Reset the format's skip-space flag.
skip_space = 0;
```

*`stdio-common/vfscanf-internal.c` · 1076-1083, 1089-1095, 1159-1161, 1203-1204, 1248, 1259, 3217*

```c
// L1076  Enter the s conversion.
case L_('s'):           /* Read a string.  */
  // L1077  This is %s, so use the narrow-string branch.
  if (!(flags & LONG))
    {
      // L1079  Select the caller's destination array for this ordinary conversion.
      STRING_ARG (str, char, 100);

      // L1081  Read the first character, f.
      c = inchar ();
      // L1082  Check if the input ended before the first character.
      if (__glibc_unlikely (c == EOF))
        // L1083  If so, handle input failure.
        input_error ();

// ...

// L1089  Start the loop that builds one word.
do
  {
    // L1091  Has the scanner reached a space, tab or newline?
    if (ISSPACE (c))
      {
        // L1093  Put that delimiter back into the stream.
        ungetc_not_eof (c, s);
        // L1094  Finish the word. This is why fgets will see the space.
        break;
      }

// ...

// L1159  Store bytes unless the format suppressed assignment with *.
if (!(flags & SUPPRESS))
  {
    // L1161  Write c at str, then move str forward. This happens for f, r, o, m.
    *str++ = c;

// ...

  }
// L1204  Continue if the width permits another byte and input is available.
while ((width <= 0 || --width > 0) && inchar () != EOF);

// ...

// L1248  End the word with a zero byte in your array.
*str++ = '\0';

// ...

// L1259  Count one successful assignment for the entire word.
++done;

// ...

// L3217  Return the assignment count after cleanup.
return done;
```

**Result** `word` contains `"from"`. The return value is `1`. The stream has consumed 7 bytes in total, and `" file\n"` remains. A first conversion that cannot match can return `0`. An input failure before the first conversion completes can return `EOF`.

## fgets

**Call** `char rest[32]; char *p = fgets(rest, sizeof rest, in);`

*`libio/iofgets.c` · 30-66, 68*

```c
// L30  Return a pointer to the destination or NULL.
char *
// L31  buf is your array, n is its capacity and fp is the stream.
_IO_fgets (char *buf, int n, FILE *fp)
{
  // L33  Count the bytes copied from the stream.
  size_t count;
  // L34  Keep the pointer to return after unlocking.
  char *result;
  // L35  Preserve any earlier stream error.
  int old_error;
  // L36  Run the optional debug check.
  CHECK_FILE (fp, NULL);
  // L37  There is no room if n is zero or negative.
  if (n <= 0)
    // L38  Fail without storing anything.
    return NULL;
  // L39  glibc treats a capacity of one as a special case.
  if (__glibc_unlikely (n == 1))
    {
      /* Another irregular case: since we have to store a NUL byte and
         there is only room for exactly one byte, we don't have to
         read anything.  */
      // L44  Fill the only slot with the string terminator.
      buf[0] = '\0';
      // L45  Return an empty string without consuming input.
      return buf;
    }
  // L47  Protect the shared stream while reading.
  _IO_acquire_lock (fp);
  /* This is very tricky since a file descriptor may be in the
     non-blocking mode. The error flag doesn't mean much in this
     case. We return an error only when there is a new error. */
  // L51  Save the old error bit.
  old_error = fp->_flags & _IO_ERR_SEEN;
  // L52  Clear just that bit so a new error is detectable.
  fp->_flags &= ~_IO_ERR_SEEN;
  // L53  Reserve one slot. Read through newline and include it in the copy.
  count = _IO_getline (fp, buf, n - 1, '\n', 1);
  /* If we read in some bytes and errno is EAGAIN, that error will
     be reported for next read. */
  // L56  Check for no bytes or a new error other than temporary EAGAIN.
  if (count == 0 || ((fp->_flags & _IO_ERR_SEEN) && errno != EAGAIN))
    // L57  Report failure in those cases.
    result = NULL;
  // L58  Otherwise we have usable bytes.
  else
    {
      // L60  Append a zero byte in your array after the copied text.
      buf[count] = '\0';
      // L61  Return the original address of your array.
      result = buf;
    }
  // L63  Restore a previous error without losing any new one.
  fp->_flags |= old_error;
  // L64  Release the stream.
  _IO_release_lock (fp);
  // L65  Return the chosen pointer.
  return result;
}

// ...

// L68  Export this implementation as fgets.
weak_alias (_IO_fgets, fgets)
```

### How the newline gets copied

*`libio/iogetline.c` · 30-35, 57-61, 82-104*

```c
// L30  Return a byte count to fgets.
size_t
// L31  Accept a maximum count and a delimiter.
_IO_getline (FILE *fp, char *buf, size_t n, int delim,
             // L32  extract_delim tells the worker how to handle that delimiter.
             int extract_delim)
{
  // L34  Call the worker without requesting a separate EOF result.
  return _IO_getline_info (fp, buf, n, delim, extract_delim, (int *) 0);
}

// ...

// L57  Inside the worker, subtract the pointers to count available bytes.
ssize_t len = fp->_IO_read_end - fp->_IO_read_ptr;
// L58  An empty buffer needs a refill.
if (len <= 0)
  {
    // L60  Use the same consume-one-byte helper as fgetc.
    int c = __uflow (fp);
    // L61  Check for end or error after trying to get a byte.
    if (c == EOF)

// ...

  // L82  For buffered input, declare a pointer to the delimiter.
  char *t;
  // L83  Can we inspect more bytes than the destination allows?
  if ((size_t) len >= n)
    // L84  Limit the search to the remaining capacity.
    len = n;
  // L85  Search the buffered bytes for the first newline.
  t = (char *) memchr ((void *) fp->_IO_read_ptr, delim, len);
  // L86  Did the search find one?
  if (t != NULL)
    {
      // L88  Count bytes already copied on earlier passes.
      size_t old_len = ptr-buf;
      // L89  Count the bytes before the newline in this block.
      len = t - fp->_IO_read_ptr;
      // L90  For fgets the delimiter is consumed.
      if (extract_delim >= 0)
        {
          // L92  Move t to the byte after the newline.
          ++t;
          // L93  For fgets the delimiter is also included in your array.
          if (extract_delim > 0)
            // L94  Increase the copy length by one for that newline.
            ++len;
        }
      // L96  Copy the six bytes into rest.
      memcpy ((void *) ptr, (void *) fp->_IO_read_ptr, len);
      // L97  Make t the stream's next read position.
      fp->_IO_read_ptr = t;
      // L98  Return the count to fgets, which adds the zero byte.
      return old_len + len;
    }
  // L100  If there was no newline, copy the available portion.
  memcpy ((void *) ptr, (void *) fp->_IO_read_ptr, len);
  // L101  Advance the stream pointer by the copied amount.
  fp->_IO_read_ptr += len;
  // L102  Advance the pointer into your destination.
  ptr += len;
  // L103  Subtract the space used before the next pass.
  n -= len;
}
```

The file supplies six bytes. The array uses seven slots. The final zero comes from `_IO_fgets` on line 60.

```text
index        0    1    2    3    4    5    6
rest        ' '  'f'  'i'  'l'  'e'  '\n' '\0'
origin      file file file file file file glibc
```

The input buffer is now empty. The program closes `in` without requesting another byte. In this run the EOF indicator has not yet been set. See [fclose](#fclose) for cleanup.

## fputc

**Call** `FILE *out = fopen("copy.txt", "wx");` then `fputc(first, out)` after checking `out`. The value of `first` is `'h'`.

*`libio/fputc.c` · 30-41*

```c
// L30  Return the byte as an int, or EOF on failure.
int
// L31  Receive the character and destination stream.
fputc (int c, FILE *fp)
{
  // L33  Keep the answer until after unlocking.
  int result;
  // L34  Perform the optional debug check.
  CHECK_FILE (fp, EOF);
  // L35  Is locking unnecessary?
  if (!_IO_need_lock (fp))
    // L36  If so, run the unlocked operation directly.
    return _IO_putc_unlocked (c, fp);
  // L37  Otherwise acquire the stream lock.
  _IO_acquire_lock (fp);
  // L38  Write the byte using the same unlocked operation.
  result = _IO_putc_unlocked (c, fp);
  // L39  Release the lock.
  _IO_release_lock (fp);
  // L40  Return the saved byte or EOF.
  return result;
}
```

*`libio/libio.h` · 169*

```c
// L169  The unlocked operation expands to the macro below.
#define _IO_putc_unlocked(_ch, _fp) __putc_unlocked_body (_ch, _fp)
```

*`libio/bits/types/struct_FILE.h` · 117-120*

```c
// L117  L118 tests for space. L119 calls the helper. L120 stores and advances.
#define __putc_unlocked_body(_ch, _fp)                                  \
  (__glibc_unlikely ((_fp)->_IO_write_ptr >= (_fp)->_IO_write_end)      \
   ? __overflow (_fp, (unsigned char) (_ch))                            \
   : (unsigned char) (*(_fp)->_IO_write_ptr++ = (_ch)))
```

When the stream is new, there is no room yet. `__overflow` routes to `_IO_new_file_overflow` for this ordinary file. The name “overflow” also covers the first write, when glibc still needs to set up a buffer.

*`libio/fileops.c` · 769-783, 802-824*

```c
// L769  Did the open mode forbid writing?
if (f->_flags & _IO_NO_WRITES) /* SET ERROR */
  {
    // L771  Mark the stream error.
    f->_flags |= _IO_ERR_SEEN;
    // L772  Record a bad descriptor error.
    __set_errno (EBADF);
    // L773  Return EOF.
    return EOF;
  }
/* If currently reading or no buffer allocated. */
// L776  Are we entering write mode or missing an output area?
if ((f->_flags & _IO_CURRENTLY_PUTTING) == 0 || f->_IO_write_base == NULL)
  {
    /* Allocate a buffer if needed. */
    // L779  Does the write area need to be created?
    if (f->_IO_write_base == NULL)
      {
        // L781  Allocate buffer storage if needed.
        _IO_doallocbuf (f);
        // L782  Start with an empty read area at the base of that memory.
        _IO_setg (f, f->_IO_buf_base, f->_IO_buf_base, f->_IO_buf_base);
      }

// ...

      // L802  Start writing at the current position.
      f->_IO_write_ptr = f->_IO_read_ptr;
      // L803  Remember where pending output begins.
      f->_IO_write_base = f->_IO_write_ptr;
      // L804  Set the initial write limit to the end of the buffer.
      f->_IO_write_end = f->_IO_buf_end;
      // L805  Mark the input area empty.
      f->_IO_read_base = f->_IO_read_ptr = f->_IO_read_end;

      // L807  Record that this stream is now writing.
      f->_flags |= _IO_CURRENTLY_PUTTING;
      // L808  Line-buffered and unbuffered streams need special handling.
      if (f->_mode <= 0 && f->_flags & (_IO_LINE_BUF | _IO_UNBUFFERED))
        // L809  Force their next write through the helper.
        f->_IO_write_end = f->_IO_write_ptr;
    }
  // L811  An internal EOF request means flush only.
  if (ch == EOF)
    // L812  Send the pending output starting at the write base.
    return _IO_do_write (f, f->_IO_write_base,
                         // L813  Compute its length by subtracting the pointers.
                         f->_IO_write_ptr - f->_IO_write_base);
  // L814  Have we reached the physical end of the buffer?
  if (f->_IO_write_ptr == f->_IO_buf_end ) /* Buffer is really full */
    // L815  If full, flush before storing another byte.
    if (_IO_do_flush (f) == EOF)
      // L816  Propagate a flush error.
      return EOF;
  // L817  Store h, then advance the pointer. One byte is pending.
  *f->_IO_write_ptr++ = ch;
  // L818  Check for unbuffered output.
  if ((f->_flags & _IO_UNBUFFERED)
      // L819  Also check for a newline on a line-buffered stream.
      || ((f->_flags & _IO_LINE_BUF) && ch == '\n'))
    // L820  In either case, send the pending bytes now.
    if (_IO_do_write (f, f->_IO_write_base,
                      // L821  Check the output operation for failure.
                      f->_IO_write_ptr - f->_IO_write_base) == EOF)
      // L822  Return EOF if it failed.
      return EOF;
  // L823  Return the byte converted to unsigned char and promoted to int.
  return (unsigned char) ch;
}
```

The regular file in this demo is fully buffered. The `h` is still in memory when `fputc` returns.

## fprintf

**Call** `fprintf(out, "%c %s", second, word)`

*`stdio-common/fprintf.c` · 25-38*

```c
// L25  Return a count or a negative value on error.
int
// L26  Receive the stream, format and values to print.
__fprintf (FILE *stream, const char *format, ...)
{
  // L28  Declare a cursor for the variable arguments.
  va_list arg;
  // L29  Save the formatter's return value here.
  int done;

  // L31  Start the cursor after format.
  va_start (arg, format);
  // L32  Hand it to the common formatter with no extra mode flags.
  done = __vfprintf_internal (stream, format, arg, 0);
  // L33  Finish using the argument list.
  va_end (arg);

  // L35  Return the number of bytes produced by this call.
  return done;
}
// L37  Make the implementation available inside the library.
ldbl_hidden_def (__fprintf, fprintf)
// L38  Bind the public name fprintf to the implementation.
ldbl_strong_alias (__fprintf, fprintf)
```

### Follow the format string

For byte output the source uses a macro to name the worker `__vfprintf_internal`. Its unlocked path looks like this after the initial checks. The locked path wraps the same operations in a stream lock.

*`stdio-common/vfprintf-internal.c` · 125, 1544-1550*

```c
// L125  Build this version of the shared source under the internal name.
# define vfprintf       __vfprintf_internal

// ...

// L1544  Can this stream be used without acquiring a lock?
#endif

  // L1546  Create a small object that connects the formatter to the FILE.
  if (!_IO_need_lock (s))
    // L1547  Set up the connection.
    {
      // L1548  Process the format and the arguments.
      struct Xprintf (buffer_to_file) wrap;
      // L1549  Finish the formatting operation and return the count or an error.
      Xprintf (buffer_to_file_init) (&wrap, s);
      Xprintf_buffer (&wrap.base, format, ap, mode_flags);
```

*`stdio-common/printf_buffer_to_file.c` · 30-45*

```c
  // L30  Does this FILE already have spare space? It does after fputc.
  if (buf->fp->_IO_write_ptr < buf->fp->_IO_write_end)
    {
      /* buf->fp has a buffer associated with it, so write directly to
         it from now on.  */
      // L34  Let the formatter write directly after h in that memory.
      buf->base.write_ptr = buf->fp->_IO_write_ptr;
      // L35  Use the same upper bound as the FILE.
      buf->base.write_end = buf->fp->_IO_write_end;
    }
  // L37  Otherwise use a separate temporary area.
  else
    {
      /* Use the staging area if no buffer is available in buf->fp.  */
      // L40  Start at the beginning of that area.
      buf->base.write_ptr = buf->stage;
      // L41  Stop at its end.
      buf->base.write_end = array_end (buf->stage);
    }

  // L44  Remember the starting pointer so we can count new bytes.
  buf->base.write_base = buf->base.write_ptr;
}
```

**First, `%c` produces `i`.** A character passed through `...` arrives as an `int` in this example.

*`stdio-common/vfprintf-process-arg.c` · 384-388, 395-396*

```c
// L384  Select the character conversion.
LABEL (form_character):
  /* Character.  */
  // L386  Check for the long form, %lc.
  if (is_long)
    // L387  Use the wide-character path only for that form.
    goto LABEL (form_wcharacter);
  // L388  Account for the one output byte when calculating padding.
  --width;  /* Account for the character itself.  */

// ...

// L395  Append one byte to the formatting buffer.
__printf_buffer_putc (buf, (unsigned char) /* Promoted.  */
                      // L396  Fetch the int argument, second, and convert it to unsigned char.
                      process_arg_int ());
```

**Then the literal space is copied.** It takes no argument.

*`stdio-common/vfprintf-internal.c` · 1023, 1027-1028*

```c
// L1023  Advance past c and find the next percent sign.
f = __find_specmb ((end_of_spec = ++f));

// ...

// L1027  Copy text between the two conversions.
Xprintf_buffer_write (buf, (const CHAR_T *) end_of_spec,
                        // L1028  Their distance here is one space.
                        f - end_of_spec);
```

**Finally, `%s` produces `from`.**

*`stdio-common/vfprintf-process-arg.c` · 402-404, 411, 443, 463-467*

```c
// L402  Select string formatting.
LABEL (form_string):
  {
    // L404  Reserve a variable for the length.
    size_t len;

// ...

// L411  Fetch the pointer to word.
string = (CHAR_T *) process_arg_string ();

// ...

// L443  With no precision specified, count bytes up to the zero terminator.
len = strlen (string);

// ...

// L463  Compare the requested field width with the string length.
if ((width -= len) < 0)
  {
    // L465  No padding is needed here. Copy all four bytes.
    Xprintf_buffer_write (buf, string, len);
    // L466  Finish this conversion.
    break;
  }
```

*`stdio-common/printf_buffer_to_file.c` · 115-122, 89*

```c
// L115  Return a count or a negative result.
int
// L116  This is the helper used when formatting finishes.
__printf_buffer_to_file_done (struct __printf_buffer_to_file *buf)
{
  // L118  Check for an earlier failure.
  if (__printf_buffer_has_failed (&buf->base))
    // L119  Return -1 in that case.
    return -1;
  // L120  Commit bytes to the stream. The direct path uses line 89 below.
  __printf_buffer_flush_to_file (buf);
  // L121  Finish counting, including any failure during the commit.
  return __printf_buffer_done (&buf->base);
}

// ...

// L89  Copy the advanced pointer back into the FILE.
buf->fp->_IO_write_ptr = buf->base.write_ptr;
```

**Result** `fprintf` returns `6` for one character, one space and four letters. The stream now has `7` pending bytes because `fputc` supplied the first one.

## fputs

**Call** `fputs(rest, out)` where `rest` contains `" file\n"`.

*`libio/iofputs.c` · 30-46*

```c
// L30  Return an integer status.
int
// L31  Receive a zero-terminated string and the destination stream.
_IO_fputs (const char *str, FILE *fp)
{
  // L33  Measure six bytes, leaving out the final zero.
  size_t len = strlen (str);
  // L34  Assume failure until the entire string is accepted.
  int result = EOF;
  // L35  Run the optional debug check.
  CHECK_FILE (fp, EOF);
  // L36  Lock the stream.
  _IO_acquire_lock (fp);
  // L37  Accept a legacy layout or ensure the stream allows byte operations.
  if ((_IO_vtable_offset (fp) != 0 || _IO_fwide (fp, -1) == -1)
      // L38  Send the block and compare the accepted count with len.
      && _IO_sputn (fp, str, len) == len)
    // L39  This glibc version returns 1 on success. Portable C checks for EOF.
    result = 1;
  // L40  Unlock the stream.
  _IO_release_lock (fp);
  // L41  Return the status.
  return result;
}
// L43  Make the helper visible within glibc.
libc_hidden_def (_IO_fputs)

// L45  Connect fputs to this implementation.
static_weak_alias (_IO_fputs, fputs)
// L46  Provide the internal reference for that name.
libc_hidden_weak (fputs)
```

*`libio/libioP.h` · 381*

```c
// L381  Dispatch to the xsputn operation in the stream's table.
#define _IO_sputn(__fp, __s, __n) _IO_XSPUTN (__fp, __s, __n)
```

*`libio/fileops.c` · 1259-1268, 1291-1303, 1330-1332*

```c
// L1259  This lower-level helper returns a byte count.
size_t
// L1260  Receive the stream, data address and byte count.
_IO_new_file_xsputn (FILE *f, const void *data, size_t n)
{
  // L1262  Treat the input as bytes.
  const char *s = (const char *) data;
  // L1263  Initially all six bytes are left to copy.
  size_t to_do = n;
  // L1264  No forced flush has been requested.
  int must_flush = 0;
  // L1265  Start with zero known space.
  size_t count = 0;

  // L1267  Is there nothing to write?
  if (n <= 0)
    // L1268  Return zero bytes for empty input.
    return 0;

// ...

// L1291  On our fully buffered stream, check for free space.
else if (f->_IO_write_end > f->_IO_write_ptr)
  // L1292  Subtract the pointers to measure it.
  count = f->_IO_write_end - f->_IO_write_ptr; /* Space available. */

/* Then fill the buffer. */
// L1295  Can we copy any bytes into the buffer?
if (count > 0)
  {
    // L1297  Is there more room than input?
    if (count > to_do)
      // L1298  Cap the copy at the six remaining bytes.
      count = to_do;
    // L1299  Copy bytes and store the returned address just after them.
    f->_IO_write_ptr = __mempcpy (f->_IO_write_ptr, s, count);
    // L1300  Advance the source pointer.
    s += count;
    // L1301  Subtract the amount copied. Nothing remains here.
    to_do -= count;
  }
// L1303  Only take the extra write path for leftover bytes or a forced flush.
if (to_do + must_flush > 0)

// ...

  // L1330  Report six accepted bytes to _IO_fputs.
  return n - to_do;
}
// L1332  Connect the table's function name to this implementation.
libc_hidden_ver (_IO_new_file_xsputn, _IO_file_xsputn)
```

The inner helper returns `6`. The outer `fputs` returns `1` on this glibc. Mixing those two results up would make a correct write look short.

```text
After fputc        h                1 pending byte
After fprintf      hi from          7 pending bytes
After fputs        hi from file\n  13 pending bytes
```

## fclose

**Calls** `fclose(in)` after reading, then `fclose(out)` after writing. The input and output streams each need their own close.

*`libio/iofclose.c` · 32-76, 78-80*

```c
// L32  Return 0 for success or EOF for failure.
int
// L33  This function receives the stream that is about to be closed.
_IO_new_fclose (FILE *fp)
{
  // L35  Keep the status until all cleanup finishes.
  int status;

  // L37  Run the optional debug check.
  CHECK_FILE(fp, EOF);

// L39  Include this branch only for builds supporting old stream layouts.
#if SHLIB_COMPAT (libc, GLIBC_2_0, GLIBC_2_1)
  /* We desperately try to help programs which are using streams in a
     strange way and mix old and new functions.  Detect old streams
     here.  */
  // L43  Check whether the stream uses that older layout.
  if (_IO_vtable_offset (fp) != 0)
    // L44  If so, delegate to the compatibility implementation.
    return _IO_old_fclose (fp);
// L45  End the optional compatibility branch.
#endif

  /* First unlink the stream.  */
  // L48  Does this stream represent a file buffer?
  if (fp->_flags & _IO_IS_FILEBUF)
    // L49  Remove it from glibc's list of streams.
    _IO_un_link ((struct _IO_FILE_plus *) fp);

  // L51  Lock the stream while changing its state.
  _IO_acquire_lock (fp);
  // L52  Check the file-buffer flag again.
  if (fp->_flags & _IO_IS_FILEBUF)
    // L53  For both streams in the demo, run the close helper below.
    status = _IO_file_close_it (fp);
  // L54  Other stream types use their existing error bit.
  else
    // L55  Map that bit to failure or success.
    status = fp->_flags & _IO_ERR_SEEN ? -1 : 0;
  // L56  Unlock the stream.
  _IO_release_lock (fp);
  // L57  Run the stream type's remaining cleanup operation.
  _IO_FINISH (fp);
  // L58  A positive mode means wide-character I/O.
  if (fp->_mode > 0)
    {
      /* This stream has a wide orientation.  This means we have to free
         the conversion functions.  */
      // L62  Get the wide-character conversion information.
      struct _IO_codecvt *cc = fp->_codecvt;

      // L64  Protect shared conversion state.
      __libc_lock_lock (__gconv_lock);
      // L65  Release the input converter.
      __gconv_release_step (cc->__cd_in.step);
      // L66  Release the output converter.
      __gconv_release_step (cc->__cd_out.step);
      // L67  Unlock that state.
      __libc_lock_unlock (__gconv_lock);
    }
  // L69  Our byte streams take this branch instead.
  else
    {
      // L71  Is there a separate area for pushed-back bytes?
      if (_IO_have_backup (fp))
        // L72  Release it if present.
        _IO_free_backup_area (fp);
    }
  // L74  Release the FILE allocation for this fopen stream.
  _IO_deallocate_file (fp);
  // L75  Return the saved status after cleanup.
  return status;
}

// ...

// L78  Expose the internal historical name.
versioned_symbol (libc, _IO_new_fclose, _IO_fclose, GLIBC_2_1);
// L79  Give the function its additional implementation name.
strong_alias (_IO_new_fclose, __new_fclose)
// L80  Export fclose.
versioned_symbol (libc, __new_fclose, fclose, GLIBC_2_1);
```

### Step 1. Flush any pending output

*`libio/fileops.c` · 127-137, 175-176, 187-198*

```c
// L127  Return the status of closing this file.
int
// L128  This is the helper called from _IO_new_fclose.
_IO_new_file_close_it (FILE *fp)
{
  // L130  Assume no flush error so far.
  int flush_status = 0;
  // L131  Is the file already closed?
  if (!_IO_file_is_open (fp))
    // L132  Return a failure if so.
    return EOF;

  // L134  Is writing allowed?
  if ((fp->_flags & _IO_NO_WRITES) == 0
      // L135  Is this stream currently writing?
      && (fp->_flags & _IO_CURRENTLY_PUTTING) != 0)
    // L136  If both are true, send the pending output now.
    flush_status = _IO_do_flush (fp);
  // L137  For input, the following branch can adjust for unread buffered data.
  else if (fp->_fileno >= 0

// ...

// L175  Check whether glibc owns the descriptor and should close it.
int close_status = ((fp->_flags2 & _IO_FLAGS2_NOCLOSE) == 0
                    // L176  Call the close operation unless the no-close flag is set.
                    ? _IO_SYSCLOSE (fp) : 0);

// ...

  // L187  Release the ordinary library-owned buffer.
  _IO_setb (fp, NULL, NULL, 0);
  // L188  Clear the input pointers.
  _IO_setg (fp, NULL, NULL, NULL);
  // L189  Clear the output pointers.
  _IO_setp (fp, NULL, NULL);

  // L191  Ensure the stream has been removed from the list.
  _IO_un_link ((struct _IO_FILE_plus *) fp);
  // L192  Set the flags back to the closed state.
  fp->_flags = _IO_MAGIC|CLOSED_FILEBUF_FLAGS;
  // L193  Record that there is no descriptor.
  fp->_fileno = -1;
  // L194  Mark the cached offset unknown.
  fp->_offset = _IO_pos_BAD;

  // L196  Prefer a close error. Otherwise return the earlier flush result.
  return close_status ? close_status : flush_status;
}
// L198  This maps the helper to the name used at the call site.
libc_hidden_ver (_IO_new_file_close_it, _IO_file_close_it)
```

The next two blocks run **inside line 136**, before the descriptor closes. For a byte stream the expression on lines 565–566 calculates `_IO_write_ptr - _IO_write_base`. Our result is `13`.

*`libio/libioP.h` · 563-569*

```c
// L563  L564 tests the orientation. L565-566 send bytes. L567-569 handle wide data.
#define _IO_do_flush(_f) \
  ((_f)->_mode <= 0                                                           \
   ? _IO_do_write(_f, (_f)->_IO_write_base,                                   \
                  (_f)->_IO_write_ptr-(_f)->_IO_write_base)                   \
   : _IO_wdo_write(_f, (_f)->_wide_data->_IO_write_base,                      \
                   ((_f)->_wide_data->_IO_write_ptr                           \
                    - (_f)->_wide_data->_IO_write_base)))
```

`_IO_do_write` checks that the requested byte count was written. Its worker reaches `_IO_SYSWRITE` on line 485 of `fileops.c`. The table selects this implementation.

*`libio/fileops.c` · 1234-1257*

```c
// L1234  Return a signed byte count.
ssize_t
// L1235  Receive a stream, the first pending byte and a length of 13.
_IO_new_file_write (FILE *f, const void *data, ssize_t n)
{
  // L1237  Initially 13 bytes remain.
  ssize_t to_do = n;
  // L1238  Loop because Linux can accept only part of a request.
  while (to_do > 0)
    {
      // L1240  Check which write wrapper to use.
      ssize_t count = (__builtin_expect (f->_flags2
                                         // L1241  Read the option that disables cancellation.
                                         & _IO_FLAGS2_NOTCANCEL, 0)
                           // L1242  Use the non-cancellable variant if requested.
                           ? __write_nocancel (f->_fileno, data, to_do)
                           // L1243  Otherwise write the pending bytes through the Linux descriptor.
                           : __write (f->_fileno, data, to_do));
      // L1244  Was the return value negative?
      if (count < 0)
        {
          // L1246  Save the error on the stream.
          f->_flags |= _IO_ERR_SEEN;
          // L1247  Stop trying after an error.
          break;
        }
      // L1249  Add the successful count to the stream total.
      f->_total_written += count;
      // L1250  Subtract the amount accepted by Linux.
      to_do -= count;
      // L1251  Skip those bytes before trying any remainder.
      data = (void *) ((char *) data + count);
    }
  // L1253  Compute how many bytes were actually written.
  n -= to_do;
  // L1254  Is there a valid cached file position?
  if (f->_offset >= 0)
    // L1255  Advance it by the successful count.
    f->_offset += n;
  // L1256  Return the byte count to the caller.
  return n;
}
```

### Step 2. Release the descriptor

*`libio/fileops.c` · 1225-1231*

```c
// L1225  Return the status from the close wrapper.
int
// L1226  The table selects this for an ordinary file.
_IO_file_close (FILE *fp)
{
  /* Cancelling close should be avoided if possible since it leaves an
     unrecoverable state behind.  */
  // L1230  Pass the stored integer descriptor to the non-cancellable close wrapper.
  return __close_nocancel (fp->_fileno);
}
```

Control returns to `_IO_new_file_close_it` and then `_IO_new_fclose`. Always test `fclose(out) == EOF`. A write can fail here even when earlier calls succeeded. Once `fclose` returns, the pointer is no longer usable, even after failure.

## Trace it yourself

This is what `strace` recorded for the [demo](definition.md) in your WSL environment. Paths and descriptor annotations are shortened. The program opened its input, closed it, then opened its output. Linux reused descriptor `3`.

```text
openat(AT_FDCWD, "sample.txt", O_RDONLY)                       = 3
read(3, "hi from file\n", 4096)                               = 13
close(3)                                                       = 0
openat(AT_FDCWD, "copy.txt", O_WRONLY|O_CREAT|O_EXCL|O_TRUNC, 0666) = 3
write(3, "hi from file\n", 13)                                = 13
close(3)                                                       = 0
```

1. `4096` is the requested capacity on this run. The file supplied only `13` bytes.
2. The two `fgetc` calls, `fscanf` and `fgets` consumed those bytes from memory. There was no second Linux `read`.
3. `fputc`, `fprintf` and `fputs` prepared 13 output bytes in memory.
4. Closing the output sent those bytes in one `write`. Buffer sizes and descriptor numbers can differ on another run.

Run this block in WSL Bash from any directory. It extracts the demo from `definition.md` into a fresh temporary directory. The commands leave your project files alone.

```bash
(
    set -eu
    cd ~/live-learning
    work=$(mktemp -d)
    printf 'Demo directory is %s\n' "$work"
    cp sample.txt "$work/"
    awk '/^```c$/ {inside=1; code=""; next}
         /^```$/ && inside {inside=0; if (code ~ /int main\(void\)/) print code; next}
         inside {code=code $0 "\n"}' docs/definition.md > "$work/demo.c"
    cd "$work"
    gcc -std=c17 -O0 -fno-builtin -Wall -Wextra -Wpedantic demo.c -o demo
    nm -u demo | grep fscanf
    strace -yy -e trace=openat,read,write,close -o trace.log ./demo
    grep -E 'sample\.txt|copy\.txt' trace.log
    cmp sample.txt copy.txt && echo "Same bytes"
)
```

**Try one change.** From the temporary directory, copy `demo.c` and `sample.txt` into a fresh directory. Change `char rest[32]` to `char rest[5]` in that copy of `demo.c` and recompile. Predict the output before running it. The single `fgets` call has space for only four input bytes, `" fil"`. The program writes `"hi from fil"` without a newline. To copy all of a long line, keep calling `fgets` until you have consumed the rest.

## Source and license

The source captions refer to Ubuntu's `glibc-source_2.43-2ubuntu2.9_all.deb`. On Ubuntu you can read the [LGPL 2.1 license](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html) locally in `/usr/share/common-licenses/LGPL-2.1`. The excerpts above add learning comments and adjust whitespace. The library's private macros and headers are needed to compile its code. Use `<stdio.h>` in your own program.

GNU C Library code copyright © 1991–2026 Free Software Foundation, Inc. and The GNU Toolchain Authors where indicated. The code is provided under the GNU Lesser General Public License, version 2.1 or later, without warranty. The original file headers preserve the specific notices and applicable exceptions.

Verified SHA-256 of the Ubuntu source package is `2860bb818f79f1afc0ce3116ca799f937b41df35e120d83cb19fd343c0d8bd28`.
