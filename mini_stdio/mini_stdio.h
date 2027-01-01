#ifndef MINI_STDIO_H             // Include these declarations only once.
#define MINI_STDIO_H

#include <stdbool.h>            // bool, true and false in C17.
#include <stddef.h>             // size_t counts bytes. NULL means no pointer.

enum { MINI_EOF = -1 };         // A negative result is distinct from all 256 bytes.

typedef struct MiniFile {
    int fd;                     // The number Linux gave us when we opened the file.
    bool writing;               // true for output, false for input.
    unsigned char buffer[16];   // Small enough to draw on paper.
    size_t next;                // Input only. Index of the next byte to consume.
    size_t used;                // Input bytes loaded, or output bytes waiting to go.
    bool eof;                   // A read actually reached the end.
    bool error;                 // A stream operation failed.
} MiniFile;                     // Now we can write MiniFile * instead of struct MiniFile *.

// Create and destroy the stream.
MiniFile *mini_fopen(const char *path, const char *mode); // r, w, a or wx
int mini_fclose(MiniFile *fp);                            // 0 or MINI_EOF

// Input. Supply a width with %s, for example %7s for char word[8].
int mini_fgetc(MiniFile *fp);                            // byte or MINI_EOF
char *mini_fgets(char *buf, int size, MiniFile *fp);     // buf or NULL
int mini_fscanf(MiniFile *fp, const char *fmt, ...);     // assignments or MINI_EOF

// Output. Check for a negative result on failure.
int mini_fputc(int ch, MiniFile *fp);                    // byte written
int mini_fputs(const char *text, MiniFile *fp);          // byte count in this version
int mini_fprintf(MiniFile *fp, const char *fmt, ...);    // formatted byte count

#endif                          // End of the header guard.
