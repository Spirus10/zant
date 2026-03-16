/* upload – write data to a file on disk. */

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
    HANDLE hFile;
    DWORD decoded_len;
    DWORD arg_data_len;
    DWORD written;
    char arg_filepath[MAX_PATH];
    char* arg_data;
    BYTE* decoded = NULL;
    char* output;
    size_t used = 0;
    const size_t cap = 1024;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    if (!zant_read_arg_string(0, arg_filepath, sizeof(arg_filepath))) {
        append_text(output, cap, &used, "ERROR: no destination path supplied");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    arg_data_len = zant_arg_len(1);
    if (arg_data_len == 0) {
        append_text(output, cap, &used, "ERROR: no upload data supplied");
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    arg_data = (char*)LocalAlloc(LPTR, arg_data_len + 1);
    if (!arg_data) {
        LocalFree(output);
        return 4;
    }

    if (zant_copy_arg(1, arg_data, arg_data_len + 1) == 0) {
        append_text(output, cap, &used, "ERROR: failed to read upload data");
        zant_set_output(output);
        LocalFree(arg_data);
        LocalFree(output);
        return 5;
    }

    if (!CryptStringToBinaryA(arg_data, arg_data_len, CRYPT_STRING_BASE64,
                              NULL, &decoded_len, NULL, NULL)) {
        append_text(output, cap, &used, "ERROR: invalid base64 upload data");
        zant_set_output(output);
        LocalFree(arg_data);
        LocalFree(output);
        return 6;
    }

    decoded = (BYTE*)LocalAlloc(LPTR, decoded_len == 0 ? 1 : decoded_len);
    if (!decoded) {
        LocalFree(arg_data);
        LocalFree(output);
        return 7;
    }

    if (!CryptStringToBinaryA(arg_data, arg_data_len, CRYPT_STRING_BASE64,
                              decoded, &decoded_len, NULL, NULL)) {
        append_text(output, cap, &used, "ERROR: failed to decode upload data");
        zant_set_output(output);
        LocalFree(decoded);
        LocalFree(arg_data);
        LocalFree(output);
        return 8;
    }

    hFile = CreateFileA(arg_filepath, GENERIC_WRITE, 0,
                        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        append_text(output, cap, &used, "ERROR: cannot create file: ");
        append_text(output, cap, &used, arg_filepath);
        zant_set_output(output);
        LocalFree(decoded);
        LocalFree(arg_data);
        LocalFree(output);
        return 9;
    }

    if (!WriteFile(hFile, decoded, decoded_len, &written, NULL) ||
        written != decoded_len) {
        CloseHandle(hFile);
        append_text(output, cap, &used, "ERROR: write failed");
        zant_set_output(output);
        LocalFree(decoded);
        LocalFree(arg_data);
        LocalFree(output);
        return 10;
    }

    CloseHandle(hFile);
    LocalFree(decoded);
    LocalFree(arg_data);

    append_text(output, cap, &used, "OK: wrote ");
    append_u32(output, cap, &used, written);
    append_text(output, cap, &used, " bytes to ");
    append_text(output, cap, &used, arg_filepath);
    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
