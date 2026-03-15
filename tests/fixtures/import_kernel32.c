#include <windows.h>

int main(void) {
    return GetCurrentProcessId() != 0 ? 77 : 0;
}
