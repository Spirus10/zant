/* download – read a file from disk and return its contents. */

#include <windows.h>
#include <wincrypt.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

#include "task_args.h"

#pragma comment(lib, "crypt32.lib")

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
    HANDLE hFile;
    DWORD file_size, bytes_read, encoded_len;
    char arg_filepath[MAX_PATH];
    char* encoded = NULL;
    char* file_buf = NULL;
    char* output;
    size_t used = 0;
    const size_t cap = 1024;
    const DWORD max_read = 5 * 1024 * 1024;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    if (!zant_read_arg_string(0, arg_filepath, sizeof(arg_filepath))) {
        append_text(output, cap, &used, "ERROR: no file path supplied");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    hFile = CreateFileA(arg_filepath, GENERIC_READ, FILE_SHARE_READ,
                        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        append_text(output, cap, &used, "ERROR: cannot open file: ");
        append_text(output, cap, &used, arg_filepath);
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    file_size = GetFileSize(hFile, NULL);
    if (file_size == INVALID_FILE_SIZE) {
        CloseHandle(hFile);
        append_text(output, cap, &used, "ERROR: cannot determine file size");
        zant_set_output(output);
        LocalFree(output);
        return 4;
    }

    if (file_size > max_read) {
        CloseHandle(hFile);
        append_text(output, cap, &used, "ERROR: file exceeds 5 MB transfer limit");
        zant_set_output(output);
        LocalFree(output);
        return 5;
    }

    file_buf = (char*)LocalAlloc(LPTR, file_size == 0 ? 1 : file_size);
    if (!file_buf) {
        CloseHandle(hFile);
        LocalFree(output);
        return 6;
    }

    if (!ReadFile(hFile, file_buf, file_size, &bytes_read, NULL) || bytes_read != file_size) {
        CloseHandle(hFile);
        append_text(output, cap, &used, "ERROR: ReadFile failed");
        zant_set_output(output);
        LocalFree(file_buf);
        LocalFree(output);
        return 7;
    }
    CloseHandle(hFile);

    if (!CryptBinaryToStringA((const BYTE*)file_buf, file_size,
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                              NULL, &encoded_len)) {
        append_text(output, cap, &used, "ERROR: base64 sizing failed");
        zant_set_output(output);
        LocalFree(file_buf);
        LocalFree(output);
        return 8;
    }

    encoded = (char*)LocalAlloc(LPTR, encoded_len);
    if (!encoded) {
        LocalFree(file_buf);
        LocalFree(output);
        return 9;
    }

    if (!CryptBinaryToStringA((const BYTE*)file_buf, file_size,
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                              encoded, &encoded_len)) {
        append_text(output, cap, &used, "ERROR: base64 encode failed");
        zant_set_output(output);
        LocalFree(encoded);
        LocalFree(file_buf);
        LocalFree(output);
        return 10;
    }

    zant_set_output(encoded);
    LocalFree(encoded);
    LocalFree(file_buf);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
