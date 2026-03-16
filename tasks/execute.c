/* execute – spawn a process and capture its stdout/stderr output. */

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

static void parse_application_name(const char* cmdline, char* app, size_t app_cap) {
    size_t i = 0;
    size_t out = 0;
    if (app_cap == 0) return;
    app[0] = '\0';

    while (cmdline[i] == ' ' || cmdline[i] == '\t') i += 1;

    if (cmdline[i] == '"') {
        i += 1;
        while (cmdline[i] != '\0' && cmdline[i] != '"' && out + 1 < app_cap) {
            app[out++] = cmdline[i++];
        }
    } else {
        while (cmdline[i] != '\0' &&
               cmdline[i] != ' ' &&
               cmdline[i] != '\t' &&
               out + 1 < app_cap) {
            app[out++] = cmdline[i++];
        }
    }

    app[out] = '\0';
}

/* ---- entry -------------------------------------------------------------- */

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    SECURITY_ATTRIBUTES sa;
    HANDLE hReadPipe  = NULL;
    HANDLE hWritePipe = NULL;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char cmdline_buf[1024];
    char app_name[512];
    char resolved_app[MAX_PATH];
    char* output;
    size_t used = 0;
    const size_t cap = 131072;
    DWORD bytes_read, exit_code, resolved_len;
    DWORD i;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    if (!zant_read_arg_string(0, cmdline_buf, sizeof(cmdline_buf))) {
        append_text(output, cap, &used, "ERROR: no command line supplied");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    /* Create an inheritable pipe for child stdout+stderr. */
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        append_text(output, cap, &used, "ERROR: CreatePipe failed");
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    /* Prevent the read end from being inherited by the child. */
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    /* Copy the const command line into a mutable buffer – CreateProcessA
       may modify the command-line string in place. */
    /* Set up STARTUPINFO to redirect stdout and stderr to the pipe. */
    for (i = 0; i < sizeof(si); ++i) ((BYTE*)&si)[i] = 0;
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWritePipe;
    si.hStdError  = hWritePipe;
    si.hStdInput  = NULL;
    si.wShowWindow = SW_HIDE;

    for (i = 0; i < sizeof(pi); ++i) ((BYTE*)&pi)[i] = 0;

    parse_application_name(cmdline_buf, app_name, sizeof(app_name));
    resolved_len = 0;
    if (app_name[0] != '\0') {
        resolved_len = SearchPathA(NULL,
                                   app_name,
                                   NULL,
                                   sizeof(resolved_app),
                                   resolved_app,
                                   NULL);
    }

    if (!CreateProcessA(resolved_len > 0 ? resolved_app : NULL,
                        cmdline_buf,
                        NULL,
                        NULL,
                        TRUE,
                        CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(hReadPipe);
        CloseHandle(hWritePipe);
        append_text(output, cap, &used, "ERROR: CreateProcessA failed");
        zant_set_output(output);
        LocalFree(output);
        return 4;
    }

    /* Close the write end in the parent so ReadFile will return 0 when
       the child exits and closes its copy. */
    CloseHandle(hWritePipe);
    hWritePipe = NULL;

    /* Read child output into our buffer. */
    while (used + 1 < cap) {
        DWORD to_read = (DWORD)(cap - used - 1);
        if (to_read > 4096) to_read = 4096;

        if (!ReadFile(hReadPipe, output + used, to_read, &bytes_read, NULL) ||
            bytes_read == 0) {
            break;
        }
        used += bytes_read;
    }
    output[used] = '\0';

    /* Wait for the child, then collect its exit code. */
    WaitForSingleObject(pi.hProcess, 30000);
    if (GetExitCodeProcess(pi.hProcess, &exit_code)) {
        append_text(output, cap, &used, "\r\n--- exit code: ");
        append_u32(output, cap, &used, exit_code);
        append_text(output, cap, &used, " ---");
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hReadPipe);

    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
