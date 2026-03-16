#pragma once

#include <windows.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) DWORD zant_argc(void);
__declspec(dllimport) DWORD zant_arg_len(DWORD index);
__declspec(dllimport) DWORD zant_copy_arg(DWORD index, char* buffer, DWORD capacity);
#endif

static BOOL zant_read_arg_string(DWORD index, char* buffer, DWORD capacity) {
#if defined(ZANT_RUNTIME_OUTPUT)
    if (buffer == NULL || capacity == 0) {
        return FALSE;
    }

    return zant_copy_arg(index, buffer, capacity) > 0;
#else
    (void)index;
    (void)buffer;
    (void)capacity;
    return FALSE;
#endif
}

static BOOL zant_read_arg_u32(DWORD index, DWORD* value) {
#if defined(ZANT_RUNTIME_OUTPUT)
    char digits[32];
    DWORD i = 0;
    DWORD parsed = 0;

    if (value == NULL || !zant_read_arg_string(index, digits, sizeof(digits))) {
        return FALSE;
    }

    if (digits[0] == '\0') {
        return FALSE;
    }

    while (digits[i] != '\0') {
        if (digits[i] < '0' || digits[i] > '9') {
            return FALSE;
        }
        parsed = (parsed * 10) + (DWORD)(digits[i] - '0');
        i += 1;
    }

    *value = parsed;
    return TRUE;
#else
    (void)index;
    (void)value;
    return FALSE;
#endif
}
