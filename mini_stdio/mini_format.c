#include "mini_stdio.h"          // Reuse our byte and string operations.
#include <ctype.h>               // isspace and isdigit classify a byte.
#include <errno.h>               // EINVAL, ERANGE and EOVERFLOW.
#include <limits.h>              // INT_MIN and INT_MAX bound a signed int.
#include <stdarg.h>              // Standard C's way to read the ... arguments.

// Look at one byte without consuming it. A refill is allowed.
static int peek_byte(MiniFile *fp)
{
    int ch = mini_fgetc(fp);                 // A successful read advances next by one.
    if (ch != MINI_EOF) {                    // A failed read did not advance it.
        fp->next--;                          // Undo exactly that one step.
    }
    return ch;                               // The next real read sees this same byte.
}

static void skip_spaces(MiniFile *fp)
{
    int ch = peek_byte(fp);                  // Start by looking at the next byte.
    while (ch != MINI_EOF && isspace(ch)) {  // Spaces, tabs and newlines all count.
        mini_fgetc(fp);                      // Consume only the whitespace.
        ch = peek_byte(fp);                  // Leave the first non-space byte ready.
    }
}

// Read one decimal integer. The caller already skipped leading whitespace.
static int scan_number(MiniFile *fp, int *out)
{
    int ch = peek_byte(fp);                  // Look for an optional sign.
    bool negative = ch == '-';               // Remember the sign separately.
    if (negative || ch == '+') {
        mini_fgetc(fp);                      // Consume the sign if present.
        ch = peek_byte(fp);                  // Look for the first digit.
    }
    if (ch == MINI_EOF || !isdigit(ch)) {    // A sign alone is not a number.
        return 0;                            // No assignment was made.
    }

    unsigned int value = 0;                  // Build the magnitude without a sign.
    unsigned int limit = (unsigned int)INT_MAX; // Largest positive value.
    if (negative) {
        limit = 0u - (unsigned int)INT_MIN;  // Unsigned math can represent |INT_MIN|.
    }
    while (ch != MINI_EOF && isdigit(ch)) {
        unsigned int digit = (unsigned int)(ch - '0'); // Turn '4' into 4.
        if (value > (limit - digit) / 10) {  // Would value * 10 + digit overflow?
            errno = ERANGE;                  // Report an out-of-range number.
            return 0;                        // Leave the caller's integer untouched.
        }
        value = value * 10 + digit;          // For example, 4 becomes 42.
        mini_fgetc(fp);                      // Consume the digit we just examined.
        ch = peek_byte(fp);                  // Leave a following delimiter unread.
    }
    if (negative && value == limit) {
        *out = INT_MIN;                      // The minimum can be one larger in magnitude.
    } else {
        *out = negative ? -(int)value : (int)value; // Store through the caller's pointer.
    }
    return 1;                                // Exactly one integer was assigned.
}

// 7. Parse literal text, whitespace, %c, %d, bounded strings like %7s, and %%.
int mini_fscanf(MiniFile *fp, const char *fmt, ...)
{
    va_list args;                            // Cursor over the destination addresses.
    va_start(args, fmt);                     // Start after the last named argument.
    int count = 0;                           // Count assignments, not bytes.
    bool input_failed = false;               // Separate missing input from a mismatch.

    while (*fmt != '\0') {                   // Visit one instruction in the format.
        char tag = *fmt++;                   // Read this character and advance fmt.
        if (isspace((unsigned char)tag)) {   // A format space matches any whitespace.
            skip_spaces(fp);                 // It may even match zero input bytes.
            continue;
        }
        if (tag != '%' || *fmt == '%') {     // Literal text or an escaped percent.
            if (tag == '%') {
                fmt++;                       // Skip the second percent in %%.
            }
            int ch = peek_byte(fp);          // Check the literal before consuming it.
            if (ch != (unsigned char)tag) {
                input_failed = ch == MINI_EOF; // Distinguish end from a wrong byte.
                break;                       // A mismatching byte stays unread.
            }
            mini_fgetc(fp);                  // Consume a matching literal.
            continue;                        // Literals do not increase count.
        }

        int width = 0;                       // Collect the digits in a format like %12s.
        while (isdigit((unsigned char)*fmt)) {
            int digit = *fmt++ - '0';        // Read one digit from the format string.
            if (width > (INT_MAX - digit) / 10) {
                width = -1;                  // Reject a field width too large for an int.
                break;
            }
            width = width * 10 + digit;      // Append this digit to the width.
        }
        tag = *fmt;                          // The conversion letter follows the width.
        bool word = tag == 's' && width > 0; // Strings require a positive bound.
        bool single = (tag == 'c' || tag == 'd') && width == 0;
        if (!word && !single) {              // Reject unknown or incomplete formats.
            errno = EINVAL;
            break;
        }
        fmt++;                               // Advance beyond the conversion letter.
        if (tag != 'c') {                    // %c reads spaces as data.
            skip_spaces(fp);                 // %d and %7s skip them.
        }
        if (peek_byte(fp) == MINI_EOF) {     // No byte to start this conversion.
            input_failed = true;
            break;
        }

        if (tag == 'c') {
            char *out = va_arg(args, char *); // Get the caller's char address.
            *out = (char)mini_fgetc(fp);      // Store one byte with no terminator.
        } else if (tag == 'd') {
            int *out = va_arg(args, int *);   // The caller passed &number.
            if (scan_number(fp, out) == 0) {  // Conversion did not succeed.
                break;
            }
        } else {
            char *out = va_arg(args, char *); // The caller passed a character array.
            int i = 0;                        // Track how many bytes we have copied.
            while (i < width) {               // Never store more than the stated width.
                int ch = peek_byte(fp);       // Check before consuming the delimiter.
                if (ch == MINI_EOF || isspace(ch)) {
                    break;                    // Leave the next space for fgets.
                }
                out[i++] = (char)mini_fgetc(fp); // Store one non-space byte.
            }
            out[i] = '\0';                    // The array needs width + 1 slots.
        }
        count++;                              // One conversion filled one destination.
    }

    va_end(args);                             // Finish using the argument cursor.
    if (input_failed && count == 0) {         // Input ended before any assignment.
        return MINI_EOF;
    }
    return count;                             // Zero means mismatch, 1+ means success.
}

// Convert an int to decimal text by filling an array from right to left.
static int print_number(MiniFile *fp, int number)
{
    char digits[sizeof(int) * CHAR_BIT + 2]; // Enough for digits, sign and terminator.
    size_t i = sizeof digits;                // Start one past the last array slot.
    digits[--i] = '\0';                     // End the string first.
    bool negative = number < 0;             // Keep the sign for later.

    do {
        int digit = number % 10;            // Take the last digit, possibly negative.
        if (digit < 0) {
            digit = -digit;                 // Negate only a digit, safe even for INT_MIN.
        }
        digits[--i] = (char)('0' + digit);  // Move left, then store the digit.
        number /= 10;                       // Remove that digit from the integer.
    } while (number != 0);                  // A do loop also prints zero correctly.
    if (negative) {
        digits[--i] = '-';                  // Put the minus sign before the digits.
    }
    return mini_fputs(&digits[i], fp);       // Start at the first character we filled.
}

// 8. Format values into bytes using the same buffered output as mini_fputc.
int mini_fprintf(MiniFile *fp, const char *fmt, ...)
{
    va_list args;                            // These extra arguments are values.
    va_start(args, fmt);                     // The first one follows fmt.
    int total = 0;                           // Count bytes from this call alone.

    while (*fmt != '\0') {
        char tag = *fmt++;                   // Read and advance through the format.
        int n;                               // Number of bytes produced in this pass.
        if (tag != '%') {
            n = mini_fputc(tag, fp) < 0 ? -1 : 1; // A literal writes exactly one byte.
        } else {
            tag = *fmt;                      // Read the conversion after %.
            if (tag == 'c' || tag == '%') {
                int ch = tag == '%' ? '%' : va_arg(args, int); // char promotes to int.
                n = mini_fputc(ch, fp) < 0 ? -1 : 1; // Count bytes, not the byte value.
            } else if (tag == 's') {
                char *text = va_arg(args, char *); // Get the string's address.
                n = mini_fputs(text, fp);     // Our version returns its length.
            } else if (tag == 'd') {
                int number = va_arg(args, int); // Fetch the integer itself.
                n = print_number(fp, number); // Convert it to digits and send them.
            } else {
                errno = EINVAL;               // Unknown conversion or trailing %.
                total = MINI_EOF;
                break;
            }
            fmt++;                            // Move beyond the conversion letter.
        }
        if (n < 0) {                          // A helper failed.
            total = MINI_EOF;
            break;
        }
        if (total > INT_MAX - n) {            // Prevent signed overflow when counting.
            errno = EOVERFLOW;
            total = MINI_EOF;
            break;
        }
        total += n;                           // Add the newly produced bytes.
    }
    va_end(args);                             // Release the argument cursor.
    return total;                             // Byte count or a negative error.
}
