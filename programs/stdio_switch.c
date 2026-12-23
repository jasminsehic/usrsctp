#include <switch.h>
#include <stdarg.h>
#include <stdio.h>
#include <stddef.h>
#include <errno.h>
#include <string.h>

static int
switch_log_vprintf(const char *format, va_list args)
{
    char buffer[2048];
    int length = vsnprintf(buffer, sizeof(buffer), format, args);
    if (length > 0) {
        size_t written = (size_t)length;
        if (written >= sizeof(buffer)) {
            written = sizeof(buffer) - 1;
        }
        svcOutputDebugString(buffer, written);
    }
    return length;
}

static int
switch_log_printf(const char *format, ...)
{
    int result;
    va_list args;
    va_start(args, format);
    result = switch_log_vprintf(format, args);
    va_end(args);
    return result;
}

int
__wrap_printf(const char *format, ...)
{
    int result;
    va_list args;
    va_start(args, format);
    result = switch_log_vprintf(format, args);
    va_end(args);
    return result;
}

int
__wrap_fprintf(FILE *stream, const char *format, ...)
{
    int result;
    va_list args;
    va_start(args, format);
    if (stream == stdout || stream == stderr) {
        result = switch_log_vprintf(format, args);
    } else {
        result = vfprintf(stream, format, args);
    }
    va_end(args);
    return result;
}

int
__wrap_puts(const char *string)
{
    return switch_log_printf("%s\n", string);
}

int
__wrap_fputs(const char *string, FILE *stream)
{
    if (stream != stdout && stream != stderr) {
        size_t length = strlen(string);
        return fwrite(string, 1, length, stream) == length ? 0 : EOF;
    }
    return switch_log_printf("%s", string) < 0 ? EOF : 0;
}

void
__wrap_perror(const char *prefix)
{
    int error_number = errno;
    const char *error_text = strerror(error_number);

    if (prefix != NULL && prefix[0] != '\0') {
        switch_log_printf("%s: %s\n", prefix, error_text);
    } else {
        switch_log_printf("%s\n", error_text);
    }
    errno = error_number;
}
