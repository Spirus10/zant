/* Reports the current token identity, groups, privileges, and integrity level. */

#include <windows.h>
#include <sddl.h>

#if defined(ZANT_RUNTIME_OUTPUT)
__declspec(dllimport) void zant_set_output(const char* text);
#endif

/**
 * Appends a UTF-8 string to the caller-owned output buffer.
 *
 * @param buffer Destination character buffer.
 * @param capacity Total capacity of `buffer` in bytes.
 * @param used In/out count of bytes currently written into `buffer`.
 * @param text Null-terminated UTF-8 string to append.
 * @return `TRUE` when the string fits and was appended successfully.
 */
static BOOL append_text(char* buffer, size_t capacity, size_t* used, const char* text) {
    size_t i = 0;

    if (*used >= capacity) {
        return FALSE;
    }

    while (text[i] != '\0') {
        if (*used + 1 >= capacity) {
            return FALSE;
        }
        buffer[*used] = text[i];
        *used += 1;
        i += 1;
    }

    buffer[*used] = '\0';
    return TRUE;
}

static BOOL append_crlf(char* buffer, size_t capacity, size_t* used) {
    return append_text(buffer, capacity, used, "\r\n");
}

/**
 * Formats an unsigned decimal value without depending on the CRT.
 *
 * @param buffer Destination character buffer.
 * @param capacity Total capacity of `buffer` in bytes.
 * @param used In/out count of bytes currently written into `buffer`.
 * @param value Unsigned integer value to append in decimal form.
 * @return `TRUE` when the number fits and was appended successfully.
 */
static BOOL append_u32(char* buffer, size_t capacity, size_t* used, DWORD value) {
    char digits[16];
    size_t count = 0;

    if (value == 0) {
        return append_text(buffer, capacity, used, "0");
    }

    while (value > 0 && count < sizeof(digits)) {
        digits[count++] = (char) ('0' + (value % 10));
        value /= 10;
    }

    while (count > 0) {
        char ch[2];
        ch[0] = digits[--count];
        ch[1] = '\0';
        if (!append_text(buffer, capacity, used, ch)) {
            return FALSE;
        }
    }

    return TRUE;
}

static BOOL append_domain_name(char* buffer, size_t capacity, size_t* used, const char* domain, const char* name) {
    if (domain[0] != '\0') {
        if (!append_text(buffer, capacity, used, domain) ||
            !append_text(buffer, capacity, used, "\\")) {
            return FALSE;
        }
    }

    return append_text(buffer, capacity, used, name);
}

/**
 * Resolves a SID into a friendly account and domain name pair.
 *
 * @param sid Security identifier to resolve.
 * @param name Output buffer for the account name.
 * @param name_len Capacity of `name` in bytes.
 * @param domain Output buffer for the account domain.
 * @param domain_len Capacity of `domain` in bytes.
 * @param use Output slot for the resolved SID type.
 * @return `TRUE` when the SID resolved successfully.
 */
static BOOL lookup_sid_name(
    PSID sid,
    char* name,
    DWORD name_len,
    char* domain,
    DWORD domain_len,
    SID_NAME_USE* use) {
    DWORD local_name_len = name_len;
    DWORD local_domain_len = domain_len;

    name[0] = '\0';
    domain[0] = '\0';
    *use = SidTypeUnknown;

    return LookupAccountSidA(
        NULL,
        sid,
        name,
        &local_name_len,
        domain,
        &local_domain_len,
        use);
}

static const char* sid_use_to_text(SID_NAME_USE use) {
    switch (use) {
        case SidTypeUser:
            return "User";
        case SidTypeGroup:
            return "Group";
        case SidTypeDomain:
            return "Domain";
        case SidTypeAlias:
            return "Alias";
        case SidTypeWellKnownGroup:
            return "WellKnownGroup";
        case SidTypeDeletedAccount:
            return "DeletedAccount";
        case SidTypeInvalid:
            return "Invalid";
        case SidTypeUnknown:
        default:
            return "Unknown";
    }
}

/* Reduces the raw group attribute flags to the most useful display label. */
static const char* group_attributes_to_text(DWORD attributes) {
    if (attributes & SE_GROUP_INTEGRITY) {
        return "Integrity";
    }
    if (attributes & SE_GROUP_ENABLED) {
        return "Enabled";
    }
    if (attributes & SE_GROUP_USE_FOR_DENY_ONLY) {
        return "DenyOnly";
    }
    if (attributes & SE_GROUP_LOGON_ID) {
        return "LogonId";
    }
    if (attributes & SE_GROUP_MANDATORY) {
        return "Mandatory";
    }
    return "-";
}

/* Maps integrity RIDs to the familiar Windows integrity level names. */
static const char* integrity_level_to_text(DWORD rid) {
    if (rid >= SECURITY_MANDATORY_SYSTEM_RID) {
        return "System";
    }
    if (rid >= SECURITY_MANDATORY_HIGH_RID) {
        return "High";
    }
    if (rid >= SECURITY_MANDATORY_MEDIUM_RID) {
        return "Medium";
    }
    if (rid >= SECURITY_MANDATORY_LOW_RID) {
        return "Low";
    }
    return "Untrusted";
}

/**
 * Appends the primary user section for the current token report.
 *
 * @param token Access token being inspected.
 * @param output Destination report buffer.
 * @param capacity Total capacity of `output` in bytes.
 * @param used In/out count of bytes currently written into `output`.
 * @return `TRUE` when the section was rendered successfully.
 */
static BOOL append_user_section(HANDLE token, char* output, size_t capacity, size_t* used) {
    BYTE buffer[512];
    DWORD needed = 0;
    TOKEN_USER* user = (TOKEN_USER*) buffer;
    char name[256];
    char domain[256];
    char* sid_text = NULL;
    SID_NAME_USE sid_use;

    if (!GetTokenInformation(token, TokenUser, user, sizeof(buffer), &needed)) {
        return FALSE;
    }

    if (!ConvertSidToStringSidA(user->User.Sid, &sid_text)) {
        return FALSE;
    }

    if (!lookup_sid_name(user->User.Sid, name, sizeof(name), domain, sizeof(domain), &sid_use)) {
        LocalFree(sid_text);
        return FALSE;
    }

    if (!append_text(output, capacity, used, "USER INFORMATION\r\n") ||
        !append_text(output, capacity, used, "----------------\r\n") ||
        !append_text(output, capacity, used, "Name              ") ||
        !append_domain_name(output, capacity, used, domain, name) ||
        !append_crlf(output, capacity, used) ||
        !append_text(output, capacity, used, "SID               ") ||
        !append_text(output, capacity, used, sid_text) ||
        !append_crlf(output, capacity, used) ||
        !append_text(output, capacity, used, "Type              ") ||
        !append_text(output, capacity, used, sid_use_to_text(sid_use)) ||
        !append_text(output, capacity, used, "\r\n\r\n")) {
        LocalFree(sid_text);
        return FALSE;
    }

    LocalFree(sid_text);
    return TRUE;
}

/**
 * Appends the group membership section for the current token report.
 *
 * @param token Access token being inspected.
 * @param output Destination report buffer.
 * @param capacity Total capacity of `output` in bytes.
 * @param used In/out count of bytes currently written into `output`.
 * @return `TRUE` when the section was rendered successfully.
 */
static BOOL append_groups_section(HANDLE token, char* output, size_t capacity, size_t* used) {
    DWORD needed = 0;
    TOKEN_GROUPS* groups = NULL;
    DWORD i;

    GetTokenInformation(token, TokenGroups, NULL, 0, &needed);
    if (needed == 0) {
        return FALSE;
    }

    groups = (TOKEN_GROUPS*) LocalAlloc(LPTR, needed);
    if (groups == NULL) {
        return FALSE;
    }

    if (!GetTokenInformation(token, TokenGroups, groups, needed, &needed)) {
        LocalFree(groups);
        return FALSE;
    }

    if (!append_text(output, capacity, used, "GROUP INFORMATION\r\n") ||
        !append_text(output, capacity, used, "-----------------\r\n")) {
        LocalFree(groups);
        return FALSE;
    }

    for (i = 0; i < groups->GroupCount; ++i) {
        char name[256];
        char domain[256];
        char* sid_text = NULL;
        SID_NAME_USE sid_use;
        SID_AND_ATTRIBUTES group = groups->Groups[i];

        if (!ConvertSidToStringSidA(group.Sid, &sid_text)) {
            continue;
        }

        if (lookup_sid_name(group.Sid, name, sizeof(name), domain, sizeof(domain), &sid_use)) {
            if (!append_domain_name(output, capacity, used, domain, name) ||
                !append_text(output, capacity, used, " | ") ||
                !append_text(output, capacity, used, sid_text) ||
                !append_text(output, capacity, used, " | ") ||
                !append_text(output, capacity, used, group_attributes_to_text(group.Attributes)) ||
                !append_crlf(output, capacity, used)) {
                LocalFree(sid_text);
                LocalFree(groups);
                return FALSE;
            }
        } else {
            if (!append_text(output, capacity, used, sid_text) ||
                !append_text(output, capacity, used, " | ") ||
                !append_text(output, capacity, used, group_attributes_to_text(group.Attributes)) ||
                !append_crlf(output, capacity, used)) {
                LocalFree(sid_text);
                LocalFree(groups);
                return FALSE;
            }
        }

        LocalFree(sid_text);
    }

    append_text(output, capacity, used, "\r\n");
    LocalFree(groups);
    return TRUE;
}

/**
 * Appends the privilege section for the current token report.
 *
 * @param token Access token being inspected.
 * @param output Destination report buffer.
 * @param capacity Total capacity of `output` in bytes.
 * @param used In/out count of bytes currently written into `output`.
 * @return `TRUE` when the section was rendered successfully.
 */
static BOOL append_privileges_section(HANDLE token, char* output, size_t capacity, size_t* used) {
    DWORD needed = 0;
    TOKEN_PRIVILEGES* privileges = NULL;
    DWORD i;

    GetTokenInformation(token, TokenPrivileges, NULL, 0, &needed);
    if (needed == 0) {
        return FALSE;
    }

    privileges = (TOKEN_PRIVILEGES*) LocalAlloc(LPTR, needed);
    if (privileges == NULL) {
        return FALSE;
    }

    if (!GetTokenInformation(token, TokenPrivileges, privileges, needed, &needed)) {
        LocalFree(privileges);
        return FALSE;
    }

    if (!append_text(output, capacity, used, "PRIVILEGES INFORMATION\r\n") ||
        !append_text(output, capacity, used, "----------------------\r\n")) {
        LocalFree(privileges);
        return FALSE;
    }

    for (i = 0; i < privileges->PrivilegeCount; ++i) {
        char privilege_name[128];
        DWORD privilege_name_len = sizeof(privilege_name);
        const char* state = "-";

        if (!LookupPrivilegeNameA(
                NULL,
                &privileges->Privileges[i].Luid,
                privilege_name,
                &privilege_name_len)) {
            continue;
        }

        if (privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED) {
            state = "Enabled";
        } else if (privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED_BY_DEFAULT) {
            state = "EnabledByDefault";
        }

        if (!append_text(output, capacity, used, privilege_name) ||
            !append_text(output, capacity, used, " | ") ||
            !append_text(output, capacity, used, state) ||
            !append_crlf(output, capacity, used)) {
            LocalFree(privileges);
            return FALSE;
        }
    }

    append_text(output, capacity, used, "\r\n");
    LocalFree(privileges);
    return TRUE;
}

/**
 * Appends the integrity level section for the current token report.
 *
 * @param token Access token being inspected.
 * @param output Destination report buffer.
 * @param capacity Total capacity of `output` in bytes.
 * @param used In/out count of bytes currently written into `output`.
 * @return `TRUE` when the section was rendered successfully.
 */
static BOOL append_integrity_section(HANDLE token, char* output, size_t capacity, size_t* used) {
    DWORD needed = 0;
    TOKEN_MANDATORY_LABEL* label = NULL;
    DWORD rid;

    GetTokenInformation(token, TokenIntegrityLevel, NULL, 0, &needed);
    if (needed == 0) {
        return FALSE;
    }

    label = (TOKEN_MANDATORY_LABEL*) LocalAlloc(LPTR, needed);
    if (label == NULL) {
        return FALSE;
    }

    if (!GetTokenInformation(token, TokenIntegrityLevel, label, needed, &needed)) {
        LocalFree(label);
        return FALSE;
    }

    rid = *GetSidSubAuthority(
        label->Label.Sid,
        (DWORD) (*GetSidSubAuthorityCount(label->Label.Sid) - 1));

    if (!append_text(output, capacity, used, "INTEGRITY LEVEL\r\n") ||
        !append_text(output, capacity, used, "---------------\r\n") ||
        !append_text(output, capacity, used, integrity_level_to_text(rid)) ||
        !append_text(output, capacity, used, " (") ||
        !append_u32(output, capacity, used, rid) ||
        !append_text(output, capacity, used, ")\r\n")) {
        LocalFree(label);
        return FALSE;
    }

    LocalFree(label);
    return TRUE;
}

/**
 * Entry point invoked by the COFF loader when this task runs in-memory.
 *
 * @return Process-style exit code describing success or the failing section.
 */
int main(void) {
#if defined(ZANT_RUNTIME_OUTPUT)
    HANDLE token = NULL;
    char* output = NULL;
    size_t used = 0;

    output = (char*) LocalAlloc(LPTR, 16384);
    if (output == NULL) {
        return 5;
    }

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        LocalFree(output);
        return 10;
    }

    if (!append_user_section(token, output, 16384, &used)) {
        CloseHandle(token);
        LocalFree(output);
        return 20;
    }

    if (!append_groups_section(token, output, 16384, &used)) {
        CloseHandle(token);
        LocalFree(output);
        return 30;
    }

    if (!append_privileges_section(token, output, 16384, &used)) {
        CloseHandle(token);
        LocalFree(output);
        return 40;
    }

    if (!append_integrity_section(token, output, 16384, &used)) {
        CloseHandle(token);
        LocalFree(output);
        return 50;
    }

    CloseHandle(token);
    zant_set_output(output);
    LocalFree(output);
    return 0;
#else
    return 91;
#endif
}
