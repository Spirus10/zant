/* cd – change the current working directory. */

#include <windows.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

#include "task_args.h"

static BOOL append_text(char* buf, size_t cap, size_t* used, const char* txt) {
    size_t i = 0;
    if (*used >= cap) return FALSE;
    while (txt[i] != '\0') {
        if (*used + 1 >= cap) return FALSE;
        buf[*used] = txt[i];
        *used += 1;
        i += 1;
    }
    buf[*used] = '\0';
    return TRUE;
}

/* ---- entry -------------------------------------------------------------- */

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    char cwd[MAX_PATH];
    char arg_directory[MAX_PATH];
    char* output;
    size_t used = 0;
    const size_t cap = 1024;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    if (!zant_read_arg_string(0, arg_directory, sizeof(arg_directory))) {
        append_text(output, cap, &used, "ERROR: no target directory supplied");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    if (!SetCurrentDirectoryA(arg_directory)) {
        append_text(output, cap, &used, "ERROR: cannot change directory to: ");
        append_text(output, cap, &used, arg_directory);
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    if (GetCurrentDirectoryA(MAX_PATH, cwd) == 0) {
        append_text(output, cap, &used, "cd succeeded but failed to read new cwd");
        zant_set_output(output);
        LocalFree(output);
        return 4;
    }

    append_text(output, cap, &used, cwd);
    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
