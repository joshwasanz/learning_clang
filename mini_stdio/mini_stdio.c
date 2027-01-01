#include "mini_stdio.h"         // Our stream type and eight declarations.
#include <errno.h>              // Linux error numbers, including EINTR.
#include <fcntl.h>              // open and the O_* flags.
#include <limits.h>             // INT_MAX, the largest int we can return.
#include <stdlib.h>             // calloc and free.
#include <string.h>             // strcmp compares two mode strings.
#include <unistd.h>             // read, write and close.

// 1. Turn a pathname into an open stream.
MiniFile *mini_fopen(const char *path, const char *mode)
{
    int flags;                              // Linux expects bits, not a mode string.

    if (strcmp(mode, "r") == 0) {           // strcmp returns zero for equal strings.
        flags = O_RDONLY;                   // Open an existing file for reading.
    } else if (strcmp(mode, "w") == 0) {
        flags = O_WRONLY | O_CREAT | O_TRUNC; // Create or erase the old contents.
    } else if (strcmp(mode, "a") == 0) {
        flags = O_WRONLY | O_CREAT | O_APPEND; // Put every write at the end.
    } else if (strcmp(mode, "wx") == 0) {
        flags = O_WRONLY | O_CREAT | O_EXCL; // Fail if the output already exists.
    } else {
        errno = EINVAL;                     // Tell the caller the mode was invalid.
        return NULL;                        // There is no stream.
    }

    MiniFile *fp = calloc(1, sizeof *fp);   // Allocate one zeroed struct, buffer included.
    if (fp == NULL) {                       // No memory available?
        return NULL;                        // Nothing was opened, so no cleanup is needed.
    }

    fp->writing = mode[0] != 'r';           // All three other modes are output only.
    fp->fd = open(path, flags, 0666);       // Linux applies the umask on creation.
    if (fp->fd < 0) {                       // Negative means open failed.
        free(fp);                           // Give back the memory we just allocated.
        return NULL;                        // Let the caller check the failure.
    }
    return fp;                              // next, used, eof and error all start at zero.
}

// 2. Return a byte. Call Linux only when we run out of buffered input.
int mini_fgetc(MiniFile *fp)
{
    if (fp->writing) {                      // The file was opened for output.
        fp->error = true;                   // Remember the invalid operation.
        return MINI_EOF;                    // No input byte is available.
    }
    if (fp->eof || fp->error) {             // A previous read already stopped.
        return MINI_EOF;                    // Keep the stopping condition visible.
    }

    if (fp->next == fp->used) {             // This includes the very first call, 0 == 0.
        ssize_t n;                          // A signed count can also hold -1.
        do {
            n = read(fp->fd, fp->buffer, sizeof fp->buffer); // Request up to 16 bytes.
        } while (n < 0 && errno == EINTR);  // Retry if a signal interrupted the read.

        if (n < 0) {                        // Linux reported an error.
            fp->error = true;               // Distinguish failure from a clean end.
            return MINI_EOF;
        }
        if (n == 0) {                       // Linux had no bytes left to supply.
            fp->eof = true;                 // Only now do we know we hit the end.
            return MINI_EOF;
        }
        fp->next = 0;                       // The new block starts at index zero.
        fp->used = (size_t)n;               // Only the n bytes we got are valid.
    }

    int ch = fp->buffer[fp->next];          // unsigned char becomes an int from 0 to 255.
    fp->next++;                             // The next call will read the following byte.
    return ch;                              // The first two results are 'h' and 'i'.
}

// 3. Build a string one byte at a time in the caller's array.
char *mini_fgets(char *buf, int size, MiniFile *fp)
{
    if (size <= 0) {                        // No space even for the final zero.
        return NULL;
    }
    int i = 0;                              // Number of bytes copied so far.
    while (i < size - 1) {                  // Reserve one slot for '\0'.
        int ch = mini_fgetc(fp);            // Reuse all the refill logic above.
        if (ch == MINI_EOF) {
            if (fp->error || i == 0) {      // Read failed or no new text was found.
                return NULL;
            }
            break;                          // Keep a final line with no newline.
        }
        buf[i] = (char)ch;                  // Copy one byte, including a newline.
        i++;                                // Advance in the caller's array.
        if (ch == '\n') {                   // The newline belongs to this line.
            break;                          // Leave the next line for another call.
        }
    }
    buf[i] = '\0';                          // Terminate the string in memory.
    return buf;                             // Return the same address the caller supplied.
}

// Private helper. Deliver all pending output, even if a write accepts only part.
static int flush_output(MiniFile *fp)
{
    size_t sent = 0;                        // No bytes from this block have gone out yet.
    while (sent < fp->used) {               // Stop when every byte has been accepted.
        size_t left = fp->used - sent;      // Count the bytes still waiting.
        ssize_t n = write(fp->fd, fp->buffer + sent, left); // Skip the sent prefix.
        if (n < 0 && errno == EINTR) {      // Interrupted before sending any bytes?
            continue;                       // Retry from the same position.
        }
        if (n <= 0) {                       // Failure or no forward progress.
            fp->error = true;               // Prevent another attempt duplicating bytes.
            return MINI_EOF;
        }
        sent += (size_t)n;                  // Move past the bytes Linux accepted.
    }
    fp->used = 0;                           // Reuse this array for the next block.
    return 0;                               // All pending bytes are out.
}

// 4. Queue one output byte.
int mini_fputc(int ch, MiniFile *fp)
{
    if (!fp->writing || fp->error) {        // Reject read-only streams or failed writes.
        fp->error = true;
        return MINI_EOF;
    }
    if (fp->used == sizeof fp->buffer) {    // No room for another byte?
        if (flush_output(fp) < 0) {         // Make space by sending this whole block.
            return MINI_EOF;                // The new byte was never stored.
        }
    }
    unsigned char byte = (unsigned char)ch; // Keep the byte value, even for 255.
    fp->buffer[fp->used] = byte;            // Store it at the first free position.
    fp->used++;                             // One more byte is waiting to go out.
    return byte;                            // Success can happen before a Linux write.
}

// 5. Send each byte of a C string, leaving out its terminating zero.
int mini_fputs(const char *text, MiniFile *fp)
{
    int count = 0;                          // Our chosen success result is the byte count.
    while (text[count] != '\0') {           // Stop at the end of the C string.
        if (count == INT_MAX) {             // Another byte would overflow our result.
            errno = EOVERFLOW;
            return MINI_EOF;
        }
        if (mini_fputc(text[count], fp) < 0) { // Let mini_fputc handle a full buffer.
            return MINI_EOF;                // Propagate any failure.
        }
        count++;                            // Count the byte and move to the next one.
    }
    return count;                           // No extra newline was added.
}

// 6. Finish the file and release both resources acquired in mini_fopen.
int mini_fclose(MiniFile *fp)
{
    int status = 0;                         // Assume success until an operation fails.
    if (fp->writing) {                      // An input buffer has nothing to send.
        if (fp->error || flush_output(fp) < 0) { // Never replay a failed output block.
            status = MINI_EOF;              // Remember a previous or delayed failure.
        }
    }
    if (close(fp->fd) < 0) {                // Always release the Linux descriptor.
        status = MINI_EOF;                  // Closing itself can also report an error.
    }
    free(fp);                               // Release the struct and its embedded buffer.
    return status;                          // The caller must never reuse fp.
}
