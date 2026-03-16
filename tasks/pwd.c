/* pwd – print the current working directory. */

#include <windows.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    char cwd[MAX_PATH];

    if (GetCurrentDirectoryA(MAX_PATH, cwd) == 0) {
        zant_set_output("ERROR: GetCurrentDirectoryA failed");
        return 1;
    }

    zant_set_output(cwd);
    return 0;
#else
    return 91;
#endif
}
