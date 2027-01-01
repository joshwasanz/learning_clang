#include "mini_stdio.h"           // Only our library is needed for the demo.

// Run with two paths, for example ./demo sample.txt copy.txt.
// This exercise expects the specific spacing in "hi from file\n".
int main(int argc, char **argv)
{
    if (argc != 3) {                           // Program name, input path, output path.
        return 2;                              // Wrong number of command-line arguments.
    }
    MiniFile *in = mini_fopen(argv[1], "r");   // Open the sample for reading.
    if (in == NULL) {
        return 3;                              // Could not open the input.
    }

    char word[8];                              // Seven bytes plus the final zero.
    char rest[32];                             // Space for the rest of the line.
    int first = mini_fgetc(in);                // 'h' loads 13 bytes and consumes one.
    int second = mini_fgetc(in);               // 'i' comes from that same buffer.
    int items = mini_fscanf(in, "%7s", word);  // Skip a space and store "from".
    char *line = mini_fgets(rest, sizeof rest, in); // Copy " file\n".
    int read_failed = in->error;               // Save this flag before freeing in.
    int closed = mini_fclose(in);              // Release the input stream.

    if (first < 0 || second < 0 || items != 1 || line == NULL ||
        read_failed || closed < 0) {           // Check all input results together.
        return 4;                              // The expected fields were unavailable.
    }

    MiniFile *out = mini_fopen(argv[2], "wx"); // Create a new file without overwriting.
    if (out == NULL) {
        return 5;                              // For example, the output exists already.
    }

    int a = mini_fputc(first, out);            // Queue 'h'. One byte pending.
    int b = mini_fprintf(out, "%c %s", second, word); // Queue "i from". Seven pending.
    int c = mini_fputs(rest, out);             // Queue " file\n". Thirteen pending.
    int d = mini_fclose(out);                  // Send all 13 bytes, close and free.

    if (a < 0 || b < 0 || c < 0 || d < 0) {   // A delayed error can appear at close.
        return 6;                              // Writing failed.
    }
    return 0;                                  // The complete sample was written.
}
