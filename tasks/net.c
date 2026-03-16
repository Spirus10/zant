/* net – enumerate active TCP connections (netstat-style). */

#include <windows.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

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

static void pad_to(char* buf, size_t cap, size_t* used, size_t width) {
    while (*used + 1 < cap && width > 0) {
        buf[*used] = ' ';
        *used += 1;
        width--;
    }
    buf[*used] = '\0';
}

/* Render an IPv4 address from a DWORD in network byte order. */
static BOOL append_ip(char* buf, size_t cap, size_t* used, DWORD addr) {
    BYTE* b = (BYTE*)&addr;
    return append_u32(buf, cap, used, b[0]) &&
           append_text(buf, cap, used, ".") &&
           append_u32(buf, cap, used, b[1]) &&
           append_text(buf, cap, used, ".") &&
           append_u32(buf, cap, used, b[2]) &&
           append_text(buf, cap, used, ".") &&
           append_u32(buf, cap, used, b[3]);
}

/* TCP table ports are stored in network byte order – swap manually. */
static WORD swap16(DWORD raw) {
    WORD v = (WORD)raw;
    return (WORD)(((v >> 8) & 0xFF) | ((v & 0xFF) << 8));
}

/* Render ip:port into a temp buffer and append with padding. */
static BOOL append_endpoint(char* buf, size_t cap, size_t* used, DWORD addr, DWORD port, size_t col) {
    char tmp[32];
    size_t tlen = 0;
    append_ip(tmp, sizeof(tmp), &tlen, addr);
    append_text(tmp, sizeof(tmp), &tlen, ":");
    append_u32(tmp, sizeof(tmp), &tlen, (DWORD)swap16(port));
    append_text(buf, cap, used, tmp);
    if (tlen < col) pad_to(buf, cap, used, col - tlen);
    return TRUE;
}

/* ---- minimal TCP table types (avoids iphlpapi.h include) ---------------- */

#define ZNT_TCP_CLOSED      1
#define ZNT_TCP_LISTEN      2
#define ZNT_TCP_SYN_SENT    3
#define ZNT_TCP_SYN_RCVD    4
#define ZNT_TCP_ESTAB       5
#define ZNT_TCP_FIN_WAIT1   6
#define ZNT_TCP_FIN_WAIT2   7
#define ZNT_TCP_CLOSE_WAIT  8
#define ZNT_TCP_CLOSING     9
#define ZNT_TCP_LAST_ACK   10
#define ZNT_TCP_TIME_WAIT  11

typedef struct { DWORD dwState; DWORD dwLocalAddr; DWORD dwLocalPort; DWORD dwRemoteAddr; DWORD dwRemotePort; } ZNT_TCPROW;
typedef struct { DWORD dwNumEntries; ZNT_TCPROW table[1]; } ZNT_TCPTABLE;
typedef ULONG (WINAPI *fn_GetTcpTable)(ZNT_TCPTABLE*, PULONG, BOOL);

static const char* state_name(DWORD s) {
    switch (s) {
        case ZNT_TCP_CLOSED:     return "CLOSED";
        case ZNT_TCP_LISTEN:     return "LISTEN";
        case ZNT_TCP_SYN_SENT:   return "SYN_SENT";
        case ZNT_TCP_SYN_RCVD:   return "SYN_RCVD";
        case ZNT_TCP_ESTAB:      return "ESTABLISHED";
        case ZNT_TCP_FIN_WAIT1:  return "FIN_WAIT1";
        case ZNT_TCP_FIN_WAIT2:  return "FIN_WAIT2";
        case ZNT_TCP_CLOSE_WAIT: return "CLOSE_WAIT";
        case ZNT_TCP_CLOSING:    return "CLOSING";
        case ZNT_TCP_LAST_ACK:   return "LAST_ACK";
        case ZNT_TCP_TIME_WAIT:  return "TIME_WAIT";
        default:                 return "UNKNOWN";
    }
}

/* ---- entry -------------------------------------------------------------- */

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    HMODULE hIp;
    fn_GetTcpTable pGetTcpTable;
    ZNT_TCPTABLE* table = NULL;
    ULONG size = 0;
    ULONG rc;
    DWORD i;
    char* output;
    size_t used = 0;
    const size_t cap = 131072;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    hIp = LoadLibraryA("iphlpapi.dll");
    if (!hIp) {
        append_text(output, cap, &used, "ERROR: cannot load iphlpapi.dll");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    pGetTcpTable = (fn_GetTcpTable)GetProcAddress(hIp, "GetTcpTable");
    if (!pGetTcpTable) {
        FreeLibrary(hIp);
        append_text(output, cap, &used, "ERROR: GetTcpTable not found");
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    /* First call to determine buffer size. */
    rc = pGetTcpTable(NULL, &size, TRUE);
    if (rc != ERROR_INSUFFICIENT_BUFFER || size == 0) {
        FreeLibrary(hIp);
        append_text(output, cap, &used, "ERROR: GetTcpTable sizing failed");
        zant_set_output(output);
        LocalFree(output);
        return 4;
    }

    table = (ZNT_TCPTABLE*)LocalAlloc(LPTR, size);
    if (!table) {
        FreeLibrary(hIp);
        LocalFree(output);
        return 5;
    }

    rc = pGetTcpTable(table, &size, TRUE);
    if (rc != 0) {
        LocalFree(table);
        FreeLibrary(hIp);
        append_text(output, cap, &used, "ERROR: GetTcpTable failed");
        zant_set_output(output);
        LocalFree(output);
        return 6;
    }

    append_text(output, cap, &used, "TCP CONNECTIONS\r\n");
    append_text(output, cap, &used, "---------------\r\n");
    append_text(output, cap, &used, "LOCAL ADDRESS        REMOTE ADDRESS       STATE\r\n");

    for (i = 0; i < table->dwNumEntries; ++i) {
        ZNT_TCPROW* row = &table->table[i];
        append_endpoint(output, cap, &used, row->dwLocalAddr, row->dwLocalPort, 21);
        append_endpoint(output, cap, &used, row->dwRemoteAddr, row->dwRemotePort, 21);
        append_text(output, cap, &used, state_name(row->dwState));
        append_text(output, cap, &used, "\r\n");
    }

    LocalFree(table);
    FreeLibrary(hIp);

    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
