/* ls – list directory contents via FindFirstFileA / FindNextFileA. */

#include <windows.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

#include "task_args.h"

/* ---- helpers ------------------------------------------------------------ */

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

static BOOL append_crlf(char* buf, size_t cap, size_t* used) {
    return append_text(buf, cap, used, "\r\n");
}

static BOOL append_u64(char* buf, size_t cap, size_t* used, ULONGLONG value) {
    char digits[24];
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

static BOOL normalize_search_path(char* path, size_t capacity) {
    DWORD attrs;
    size_t len;

    attrs = GetFileAttributesA(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return TRUE;
    }

    len = lstrlenA(path);
    if (len + 3 >= capacity) {
        return FALSE;
    }

    if (len > 0 && path[len - 1] != '\\' && path[len - 1] != '/') {
        path[len++] = '\\';
    }
    path[len++] = '*';
    path[len] = '\0';
    return TRUE;
}

/* Right-pad the current position with spaces so the next token starts at
   a fixed column width from the last line-start.  Keeps output aligned. */
static void pad_to(char* buf, size_t cap, size_t* used, size_t width) {
    while (*used + 1 < cap && width > 0) {
        buf[*used] = ' ';
        *used += 1;
        width--;
    }
    buf[*used] = '\0';
}

/* ---- entry -------------------------------------------------------------- */

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    WIN32_FIND_DATAA fd;
    HANDLE hFind;
    char arg_path[MAX_PATH];
    char* output;
    size_t used = 0;
    const size_t cap = 65536;
    ULONGLONG file_size;
    char size_buf[24];
    size_t size_len;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    if (!zant_read_arg_string(0, arg_path, sizeof(arg_path))) {
        lstrcpynA(arg_path, ".\\*", sizeof(arg_path));
    } else if (!normalize_search_path(arg_path, sizeof(arg_path))) {
        append_text(output, cap, &used, "ERROR: search path is too long");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    hFind = FindFirstFileA(arg_path, &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        append_text(output, cap, &used, "ERROR: cannot list directory");
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    append_text(output, cap, &used, "DIRECTORY LISTING\r\n");
    append_text(output, cap, &used, "-----------------\r\n");

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            append_text(output, cap, &used, "<DIR>         ");
        } else {
            file_size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            /* render size into a temp buffer then right-pad */
            size_len = 0;
            append_u64(size_buf, sizeof(size_buf), &size_len, file_size);
            append_text(output, cap, &used, size_buf);
            if (size_len < 14) pad_to(output, cap, &used, 14 - size_len);
        }
        append_text(output, cap, &used, fd.cFileName);
        append_crlf(output, cap, &used);
    } while (FindNextFileA(hFind, &fd));

    FindClose(hFind);
    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
