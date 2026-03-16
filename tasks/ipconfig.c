/* ipconfig – display IP address information for all adapters. */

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

static BOOL append_hex_byte(char* buf, size_t cap, size_t* used, BYTE b) {
    const char hex[] = "0123456789ABCDEF";
    char s[3];
    s[0] = hex[(b >> 4) & 0xF];
    s[1] = hex[b & 0xF];
    s[2] = '\0';
    return append_text(buf, cap, used, s);
}

/* ---- IP_ADAPTER_INFO layout (manual definition avoids iphlpapi.h) ------- */

#define ZNT_MAX_ADAPTER_NAME 256
#define ZNT_MAX_ADAPTER_DESC 128
#define ZNT_MAX_ADAPTER_ADDR 8

typedef struct _ZNT_IP_ADDR_STRING {
    struct _ZNT_IP_ADDR_STRING* Next;
    char IpAddress[16];
    char IpMask[16];
    DWORD Context;
} ZNT_IP_ADDR_STRING;

/* GetIpAddrTable row – all fixed-width fields, no alignment concerns. */
typedef struct {
    DWORD dwAddr;
    DWORD dwIndex;
    DWORD dwMask;
    DWORD dwBCastAddr;
    DWORD dwReasmSize;
    unsigned short unused1;
    unsigned short wType;
} ZNT_IPADDRROW;

typedef struct {
    DWORD dwNumEntries;
    ZNT_IPADDRROW table[1];
} ZNT_IPADDRTABLE;

typedef ULONG (WINAPI *fn_GetIpAddrTable)(ZNT_IPADDRTABLE*, PULONG, BOOL);

/* MIB_IFROW for interface description lookup */
#define ZNT_MAX_IF_DESCR 256
#define ZNT_MAXLEN_PHYSADDR 8

typedef struct {
    WCHAR wszName[256];
    DWORD dwIndex;
    DWORD dwType;
    DWORD dwMtu;
    DWORD dwSpeed;
    DWORD dwPhysAddrLen;
    BYTE  bPhysAddr[ZNT_MAXLEN_PHYSADDR];
    DWORD dwAdminStatus;
    DWORD dwOperStatus;
    DWORD dwLastChange;
    DWORD dwInOctets;
    DWORD dwInUcastPkts;
    DWORD dwInNUcastPkts;
    DWORD dwInDiscards;
    DWORD dwInErrors;
    DWORD dwInUnknownProtos;
    DWORD dwOutOctets;
    DWORD dwOutUcastPkts;
    DWORD dwOutNUcastPkts;
    DWORD dwOutDiscards;
    DWORD dwOutErrors;
    DWORD dwOutQLen;
    DWORD dwDescrLen;
    BYTE  bDescr[ZNT_MAX_IF_DESCR];
} ZNT_IFROW;

typedef ULONG (WINAPI *fn_GetIfEntry)(ZNT_IFROW*);

/* Render IPv4 from DWORD (network byte order). */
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

/* ---- entry -------------------------------------------------------------- */

__declspec(dllexport) int go(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    HMODULE hIp;
    fn_GetIpAddrTable pGetIpAddrTable;
    fn_GetIfEntry pGetIfEntry;
    ZNT_IPADDRTABLE* table = NULL;
    ULONG size = 0;
    ULONG rc;
    DWORD i;
    char hostname[256];
    DWORD hostname_len = sizeof(hostname);
    char* output;
    size_t used = 0;
    const size_t cap = 32768;

    output = (char*)LocalAlloc(LPTR, cap);
    if (!output) return 1;

    /* Computer name */
    append_text(output, cap, &used, "IP CONFIGURATION\r\n");
    append_text(output, cap, &used, "----------------\r\n");

    if (GetComputerNameA(hostname, &hostname_len)) {
        append_text(output, cap, &used, "Host Name . . . . . . : ");
        append_text(output, cap, &used, hostname);
        append_text(output, cap, &used, "\r\n\r\n");
    }

    hIp = LoadLibraryA("iphlpapi.dll");
    if (!hIp) {
        append_text(output, cap, &used, "ERROR: cannot load iphlpapi.dll");
        zant_set_output(output);
        LocalFree(output);
        return 2;
    }

    pGetIpAddrTable = (fn_GetIpAddrTable)GetProcAddress(hIp, "GetIpAddrTable");
    pGetIfEntry     = (fn_GetIfEntry)GetProcAddress(hIp, "GetIfEntry");
    if (!pGetIpAddrTable) {
        FreeLibrary(hIp);
        append_text(output, cap, &used, "ERROR: GetIpAddrTable not found");
        zant_set_output(output);
        LocalFree(output);
        return 3;
    }

    rc = pGetIpAddrTable(NULL, &size, FALSE);
    if (rc != ERROR_INSUFFICIENT_BUFFER || size == 0) {
        FreeLibrary(hIp);
        append_text(output, cap, &used, "ERROR: GetIpAddrTable sizing failed");
        zant_set_output(output);
        LocalFree(output);
        return 4;
    }

    table = (ZNT_IPADDRTABLE*)LocalAlloc(LPTR, size);
    if (!table) {
        FreeLibrary(hIp);
        LocalFree(output);
        return 5;
    }

    rc = pGetIpAddrTable(table, &size, FALSE);
    if (rc != 0) {
        LocalFree(table);
        FreeLibrary(hIp);
        append_text(output, cap, &used, "ERROR: GetIpAddrTable failed");
        zant_set_output(output);
        LocalFree(output);
        return 6;
    }

    for (i = 0; i < table->dwNumEntries; ++i) {
        ZNT_IPADDRROW* row = &table->table[i];

        append_text(output, cap, &used, "Adapter Index . . . . : ");
        append_u32(output, cap, &used, row->dwIndex);
        append_text(output, cap, &used, "\r\n");

        /* Try to resolve interface description via GetIfEntry */
        if (pGetIfEntry) {
            ZNT_IFROW ifrow;
            DWORD j;
            ifrow.dwIndex = row->dwIndex;
            if (pGetIfEntry(&ifrow) == 0 && ifrow.dwDescrLen > 0) {
                append_text(output, cap, &used, "Description . . . . . : ");
                /* bDescr is ASCII, dwDescrLen is its length */
                for (j = 0; j < ifrow.dwDescrLen && ifrow.bDescr[j] != '\0'; ++j) {
                    char c[2];
                    c[0] = (char)ifrow.bDescr[j];
                    c[1] = '\0';
                    append_text(output, cap, &used, c);
                }
                append_text(output, cap, &used, "\r\n");

                /* MAC address */
                if (ifrow.dwPhysAddrLen > 0) {
                    append_text(output, cap, &used, "Physical Address. . . : ");
                    for (j = 0; j < ifrow.dwPhysAddrLen; ++j) {
                        if (j > 0) append_text(output, cap, &used, "-");
                        append_hex_byte(output, cap, &used, ifrow.bPhysAddr[j]);
                    }
                    append_text(output, cap, &used, "\r\n");
                }
            }
        }

        append_text(output, cap, &used, "IPv4 Address. . . . . : ");
        append_ip(output, cap, &used, row->dwAddr);
        append_text(output, cap, &used, "\r\n");

        append_text(output, cap, &used, "Subnet Mask . . . . . : ");
        append_ip(output, cap, &used, row->dwMask);
        append_text(output, cap, &used, "\r\n\r\n");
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
