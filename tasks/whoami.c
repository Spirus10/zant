#include <windows.h>
#include <lmcons.h>

#if defined(MALICE_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

int main(void) {
    char hostname[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    DWORD hostname_len = MAX_COMPUTERNAME_LENGTH + 1;
    char username[UNLEN + 1] = {0};
    DWORD username_len = UNLEN + 1;

    if (!GetComputerNameA(hostname, &hostname_len)) {
        return 10;
    }

    if (!GetUserNameA(username, &username_len)) {
        return 20;
    }

    if (hostname_len == 0 || username_len <= 1) {
        return 30;
    }

    if (hostname[0] == '\0' || username[0] == '\0') {
        return 40;
    }

#if defined(MALICE_RUNTIME_OUTPUT)
    char result[(MAX_COMPUTERNAME_LENGTH + 1) + 1 + (UNLEN + 1)] = {0};
    if (wsprintfA(result, "%s\\%s", hostname, username) <= 0) {
        return 50;
    }

    zant_set_output(result);
    return 0;
#else
    return 91;
#endif
}
