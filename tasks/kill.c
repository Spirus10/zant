/* kill – terminate a process by PID. */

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

static BOOL append_u32(char* buf, size_t cap, size_t* used, DWORD value) {
    char digits[16];
    size_t count = 0;
    if (value == 0) return append_text(buf, cap, used, "0");
    while (value > 0 && count < sizeof(digits)) {
        digits[count++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (count > 0) {
        char ch[2];
        ch[0] = digits[--count];
        ch[1] = '\0';
        if (!append_text(buf, cap, used, ch)) return FALSE;
    }
    return TRUE;
}

/* ---- entry -------------------------------------------------------------- */

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    HANDLE hProcess;
    DWORD arg_pid = 0;
    char* output;
    size_t used = 0;
    const size_t cap = 512;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    if (!zant_read_arg_u32(0, &arg_pid) || arg_pid == 0) {
        append_text(output, cap, &used, "ERROR: no target PID supplied");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, arg_pid);
    if (!hProcess) {
        append_text(output, cap, &used, "ERROR: OpenProcess failed for PID ");
        append_u32(output, cap, &used, arg_pid);
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    if (!TerminateProcess(hProcess, 1)) {
        CloseHandle(hProcess);
        append_text(output, cap, &used, "ERROR: TerminateProcess failed for PID ");
        append_u32(output, cap, &used, arg_pid);
        zant_set_output(output);
        LocalFree(output);
        return 4;
    }

    CloseHandle(hProcess);

    append_text(output, cap, &used, "OK: terminated PID ");
    append_u32(output, cap, &used, arg_pid);
    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
