// Minimal platform stubs so core code links into unit tests.
#include <stdarg.h>
#include <stdio.h>

#include "platform/platform.h"

namespace plat {
void log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
}  // namespace plat
