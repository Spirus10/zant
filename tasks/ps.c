/* ps – enumerate running processes via toolhelp32 snapshot. */

#include <windows.h>
#include <tlhelp32.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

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

static void pad_to(char* buf, size_t cap, size_t* used, size_t width) {
    while (*used + 1 < cap && width > 0) {
        buf[*used] = ' ';
        *used += 1;
        width--;
    }
    buf[*used] = '\0';
}

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    HANDLE hSnapshot;
    PROCESSENTRY32 pe;
    char* output;
    size_t used = 0;
    const size_t cap = 131072;  /* 128 KB – systems can have many processes */
    char pid_buf[16];
    size_t pid_len;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) {
        append_text(output, cap, &used, "ERROR: CreateToolhelp32Snapshot failed");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    pe.dwSize = sizeof(pe);

    append_text(output, cap, &used, "PID       PPID      THREADS   NAME\r\n");
    append_text(output, cap, &used, "--------- --------- --------- --------------------\r\n");

    if (Process32First(hSnapshot, &pe)) {
        do {
            /* PID column */
            pid_len = 0;
            append_u32(pid_buf, sizeof(pid_buf), &pid_len, pe.th32ProcessID);
            append_text(output, cap, &used, pid_buf);
            if (pid_len < 10) pad_to(output, cap, &used, 10 - pid_len);

            /* PPID column */
            pid_len = 0;
            append_u32(pid_buf, sizeof(pid_buf), &pid_len, pe.th32ParentProcessID);
            append_text(output, cap, &used, pid_buf);
            if (pid_len < 10) pad_to(output, cap, &used, 10 - pid_len);

            /* Thread count */
            pid_len = 0;
            append_u32(pid_buf, sizeof(pid_buf), &pid_len, pe.cntThreads);
            append_text(output, cap, &used, pid_buf);
            if (pid_len < 10) pad_to(output, cap, &used, 10 - pid_len);

            /* Process name */
            append_text(output, cap, &used, pe.szExeFile);
            append_text(output, cap, &used, "\r\n");
        } while (Process32Next(hSnapshot, &pe));
    }

    CloseHandle(hSnapshot);
    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
