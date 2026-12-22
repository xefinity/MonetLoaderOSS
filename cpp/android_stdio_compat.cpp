#if defined(__aarch64__) && defined(__ANDROID__)
#include <stdio.h>
#include <unistd.h>

// The bundled ARM64 LuaJIT archive was built against a libc interface that
// expects these three stdio pointer symbols. Android's current Bionic headers
// expose them as macros instead, so provide compatible symbols for the archive.
#undef stdin
#undef stdout
#undef stderr
extern "C" {
FILE *stdin = nullptr;
FILE *stdout = nullptr;
FILE *stderr = nullptr;
}

__attribute__((constructor)) static void monetloader_init_stdio_symbols() {
    if (stdin == nullptr) stdin = fdopen(STDIN_FILENO, "r");
    if (stdout == nullptr) stdout = fdopen(STDOUT_FILENO, "w");
    if (stderr == nullptr) stderr = fdopen(STDERR_FILENO, "w");
}
#endif
