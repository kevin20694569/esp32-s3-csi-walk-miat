#include "json.h"

#include <stdarg.h>
#include <stdio.h>

void json_put(json_t *j, const char *format, ...)
{
    if (j->overflow) {
        return;
    }
    size_t room = j->size - j->length;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(j->buffer + j->length, room, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= room) {
        j->overflow = true;
    } else {
        j->length += (size_t)n;
    }
}

void json_string(json_t *j, const char *text)
{
    json_put(j, "\"");
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        if (c < 0x20) {
            json_put(j, "\\u%04x", c);
        } else {
            json_put(j, c == '"' || c == '\\' ? "\\%c" : "%c", c);
        }
    }
    json_put(j, "\"");
}
