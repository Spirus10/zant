#include <windows.h>
#include <lmcons.h>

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

    return 91;
}
