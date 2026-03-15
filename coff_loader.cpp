#include <windows.h>
#include <winnt.h>

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t kPageSize = 0x1000;

/*
Loader overview
===============

This program treats a COFF object file (`.obj`) as a relocatable blob of code
and data, then performs the subset of "linker/loader" work required to execute
it inside the current process.

High-level flow:

    raw .obj bytes
         |
         v
    +-----------+    Parse IMAGE_FILE_HEADER, IMAGE_SECTION_HEADER[],
    |   parse   |    symbol table, string table
    +-----------+
         |
         v
    +-----------+    Reserve one contiguous image and assign each section
    |   layout  |    an in-memory offset
    +-----------+
         |
         v
    +-----------+    Copy each section's raw bytes into the mapped image
    |   copy    |    and zero-fill any remaining tail
    +-----------+
         |
         v
    +-----------+    Resolve symbols:
    |  resolve  |    - internal symbols -> addresses inside mapped image
    +-----------+    - external symbols -> exports from loaded modules
         |
         v
    +-----------+    Apply relocation records so embedded addresses/displacements
    | relocate  |    point at the resolved targets
    +-----------+
         |
         v
    +-----------+    Tighten each section to its final RX/RW/R permissions
    |  protect  |    and register unwind metadata on x64 when present
    +-----------+
         |
         v
    +-----------+    Find an entry symbol and call it like a normal function
    |  execute  |
    +-----------+

Conceptually, this is what a linker normally finishes ahead of time for an
executable image. Here we do enough of that work at runtime to execute a raw
object file directly.
*/

std::size_t align_up(std::size_t value, std::size_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

// Read the entire COFF object into memory so later parsing can use pointer math
// against one stable byte buffer.
std::vector<std::uint8_t> load_file_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        throw std::runtime_error("unable to open COFF file");
    }

    const auto size = static_cast<std::size_t>(file.tellg());
    std::vector<std::uint8_t> bytes(size);
    file.seekg(0, std::ios::beg);

    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("failed to read COFF file");
    }

    return bytes;
}

std::string read_symbol_name(const IMAGE_SYMBOL& symbol, const char* string_table, std::size_t string_table_size) {
    // COFF stores short names inline and long names in the string table.
    if (symbol.N.Name.Short != 0) {
        const char* start = reinterpret_cast<const char*>(symbol.N.ShortName);
        return std::string(start, strnlen_s(start, IMAGE_SIZEOF_SHORT_NAME));
    }

    const auto offset = static_cast<std::size_t>(symbol.N.Name.Long);
    if (offset < sizeof(DWORD) || offset >= string_table_size) {
        return {};
    }

    const char* start = string_table + offset;
    return std::string(start);
}

std::string normalize_external_name(std::string name) {
    // MSVC objects can reference imports using decoration such as:
    //   __imp_FunctionName
    //   _FunctionName@16
    // Normalize those into the export name expected by GetProcAddress.
    if (name.rfind("__imp_", 0) == 0) {
        name.erase(0, 6);
    }

    if (!name.empty() && name.front() == '_') {
        name.erase(0, 1);
    }

    const auto at = name.find('@');
    if (at != std::string::npos) {
        name.erase(at);
    }

    return name;
}

DWORD section_protection(const IMAGE_SECTION_HEADER& section) {
    // Convert COFF section flags into page protections for the final mapped image.
    const bool can_execute = (section.Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
    const bool can_read = (section.Characteristics & IMAGE_SCN_MEM_READ) != 0;
    const bool can_write = (section.Characteristics & IMAGE_SCN_MEM_WRITE) != 0;

    if (can_execute) {
        if (can_write) {
            return PAGE_EXECUTE_READWRITE;
        }
        if (can_read) {
            return PAGE_EXECUTE_READ;
        }
        return PAGE_EXECUTE;
    }

    if (can_write) {
        return PAGE_READWRITE;
    }

    if (can_read) {
        return PAGE_READONLY;
    }

    return PAGE_NOACCESS;
}

bool is_executable_section(const IMAGE_SECTION_HEADER& section) {
    return (section.Characteristics & IMAGE_SCN_CNT_CODE) != 0 ||
           (section.Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
}

// Each relocation type patches a fixed-width field at the relocation site.
// We use this for bounds checking before mutating mapped memory.
std::size_t relocation_width(WORD type) {
#if defined(_M_X64)
    switch (type) {
        case IMAGE_REL_AMD64_ADDR64:
            return sizeof(std::uint64_t);
        case IMAGE_REL_AMD64_ADDR32:
        case IMAGE_REL_AMD64_ADDR32NB:
        case IMAGE_REL_AMD64_REL32:
        case IMAGE_REL_AMD64_REL32_1:
        case IMAGE_REL_AMD64_REL32_2:
        case IMAGE_REL_AMD64_REL32_3:
        case IMAGE_REL_AMD64_REL32_4:
        case IMAGE_REL_AMD64_REL32_5:
        case IMAGE_REL_AMD64_SECREL:
            return sizeof(std::uint32_t);
        case IMAGE_REL_AMD64_SECTION:
            return sizeof(std::uint16_t);
        default:
            return 0;
    }
#elif defined(_M_IX86)
    switch (type) {
        case IMAGE_REL_I386_DIR32:
        case IMAGE_REL_I386_REL32:
        case IMAGE_REL_I386_SECREL:
            return sizeof(std::uint32_t);
        case IMAGE_REL_I386_SECTION:
            return sizeof(std::uint16_t);
        default:
            return 0;
    }
#endif
}

struct SectionLayout {
    // Original COFF header copied out of the file.
    IMAGE_SECTION_HEADER header{};
    // Offset of this section within our manually-built image.
    std::size_t image_offset = 0;
    // Number of bytes reserved for the mapped section.
    std::size_t mapped_size = 0;
};

struct SymbolRecord {
    // Raw symbol table entry as stored in the COFF file.
    IMAGE_SYMBOL raw{};
    // Decoded symbol name if this is a primary symbol record.
    std::string name;
    // True when this record is an auxiliary entry attached to the previous
    // primary symbol. Auxiliary records are metadata, not independent symbols.
    bool is_auxiliary = false;
};

class CoffLoader {
public:
    // Constructing the loader performs only parsing and validation. The object
    // is not yet executable at this point.
    explicit CoffLoader(std::vector<std::uint8_t> bytes) : coff_bytes_(std::move(bytes)) {
        if (coff_bytes_.size() < sizeof(IMAGE_FILE_HEADER)) {
            throw std::runtime_error("buffer is too small for IMAGE_FILE_HEADER");
        }

        header_ = reinterpret_cast<const IMAGE_FILE_HEADER*>(coff_bytes_.data());
        validate_header();
        parse_sections();
        parse_symbols();
    }

    ~CoffLoader() {
#if defined(_M_X64)
        // If we registered x64 unwind metadata for exception handling, remove it
        // before freeing the backing memory.
        if (unwind_table_ != nullptr) {
            RtlDeleteFunctionTable(unwind_table_);
        }
#endif

        // Release the manually mapped image.
        if (image_base_ != nullptr) {
            VirtualFree(image_base_, 0, MEM_RELEASE);
        }
    }

    /*
    Build the in-memory image in linker-like order:

        sections -> symbols -> relocations -> unwind metadata -> protections

    After this completes, the mapped memory contains executable code with its
    internal references fixed up.
    */
    void load() {
        layout_sections();
        copy_sections();
        resolve_symbols();
        apply_relocations();
        register_unwind_info();
        protect_sections();
    }

    // Transfer control into the loaded object's chosen entry symbol.
    void execute() {
        const auto entry = find_entry_point();

        // Ensure the CPU does not execute stale instructions from before the
        // mapped pages were populated.
        FlushInstructionCache(GetCurrentProcess(), image_base_, image_size_);

#if defined(_M_X64)
        using EntryPoint = int (*)();
#elif defined(_M_IX86)
        using EntryPoint = int (__cdecl*)();
#else
#error Unsupported host architecture
#endif

        const auto result = reinterpret_cast<EntryPoint>(entry)();
        std::cout << "Entry point returned " << result << '\n';
    }

private:
    // Validate that the file looks like a relocatable object for this host,
    // not a PE executable or an object for some other machine type.
    void validate_header() const {
#if defined(_M_X64)
        constexpr WORD kExpectedMachine = IMAGE_FILE_MACHINE_AMD64;
#elif defined(_M_IX86)
        constexpr WORD kExpectedMachine = IMAGE_FILE_MACHINE_I386;
#else
#error Unsupported host architecture
#endif

        if (header_->Machine != kExpectedMachine) {
            throw std::runtime_error("COFF machine type does not match the loader build");
        }

        if (header_->SizeOfOptionalHeader != 0) {
            throw std::runtime_error("expected a relocatable COFF object, not a PE image");
        }

        const auto symbol_table_end =
            static_cast<std::size_t>(header_->PointerToSymbolTable) +
            (static_cast<std::size_t>(header_->NumberOfSymbols) * sizeof(IMAGE_SYMBOL));

        if (header_->PointerToSymbolTable != 0 && symbol_table_end > coff_bytes_.size()) {
            throw std::runtime_error("symbol table extends past the end of the buffer");
        }
    }

    /*
    COFF layout on disk starts with:

        IMAGE_FILE_HEADER
        IMAGE_SECTION_HEADER[NumberOfSections]
        ... raw section data / relocation tables / symbols ...

    This stage copies out the section headers and computes the size we want to
    reserve for each mapped section.
    */
    void parse_sections() {
        const auto section_headers_offset = sizeof(IMAGE_FILE_HEADER) + header_->SizeOfOptionalHeader;
        const auto needed_bytes =
            section_headers_offset + (static_cast<std::size_t>(header_->NumberOfSections) * sizeof(IMAGE_SECTION_HEADER));

        if (needed_bytes > coff_bytes_.size()) {
            throw std::runtime_error("section header table extends past the end of the buffer");
        }

        const auto* headers = reinterpret_cast<const IMAGE_SECTION_HEADER*>(coff_bytes_.data() + section_headers_offset);
        sections_.reserve(header_->NumberOfSections);

        for (WORD i = 0; i < header_->NumberOfSections; ++i) {
            SectionLayout layout{};
            layout.header = headers[i];
            layout.mapped_size = std::max<std::size_t>(
                std::max<DWORD>(headers[i].SizeOfRawData, headers[i].Misc.VirtualSize),
                1);
            sections_.push_back(layout);
        }
    }

    /*
    Parse the COFF symbol table and its trailing string table.

    Important detail for students: COFF symbol tables are not a simple array of
    "real" symbols. Many primary symbols are followed by one or more auxiliary
    records. Those auxiliary records share the same physical table but carry
    metadata such as section definitions or function info. They must not be
    treated as separately resolvable externals.
    */
    void parse_symbols() {
        if (header_->PointerToSymbolTable == 0 || header_->NumberOfSymbols == 0) {
            throw std::runtime_error("COFF object does not contain a symbol table");
        }

        const auto* symbol_table =
            reinterpret_cast<const IMAGE_SYMBOL*>(coff_bytes_.data() + header_->PointerToSymbolTable);
        const auto string_table_offset =
            static_cast<std::size_t>(header_->PointerToSymbolTable) +
            (static_cast<std::size_t>(header_->NumberOfSymbols) * sizeof(IMAGE_SYMBOL));

        if (string_table_offset + sizeof(DWORD) > coff_bytes_.size()) {
            throw std::runtime_error("string table header is truncated");
        }

        const auto* string_table = reinterpret_cast<const char*>(coff_bytes_.data() + string_table_offset);
        const auto string_table_size = *reinterpret_cast<const DWORD*>(string_table);

        if (string_table_offset + string_table_size > coff_bytes_.size()) {
            throw std::runtime_error("string table extends past the end of the buffer");
        }

        symbols_.reserve(header_->NumberOfSymbols);
        DWORD auxiliary_entries_remaining = 0;
        for (DWORD i = 0; i < header_->NumberOfSymbols; ++i) {
            SymbolRecord record{};
            record.raw = symbol_table[i];
            record.is_auxiliary = auxiliary_entries_remaining != 0;
            if (!record.is_auxiliary) {
                record.name = read_symbol_name(symbol_table[i], string_table, string_table_size);
                auxiliary_entries_remaining = symbol_table[i].NumberOfAuxSymbols;
            } else {
                --auxiliary_entries_remaining;
            }
            symbols_.push_back(std::move(record));
        }
    }

    /*
    Build one contiguous image in virtual memory.

    We intentionally do not map each section at its file offset. Instead, we
    assign each section a fresh in-memory offset inside a reserved region:

        image_base_
        |
        +--> [section 0........]
        +--> [section 1........]
        +--> [section 2........]

    Using one image base makes later symbol resolution and RVA-style relocation
    handling straightforward.
    */
    void layout_sections() {
        std::size_t cursor = 0;
        for (auto& section : sections_) {
            cursor = align_up(cursor, kPageSize);
            section.image_offset = cursor;
            cursor += align_up(section.mapped_size, kPageSize);
        }

        image_size_ = cursor == 0 ? kPageSize : cursor;
        image_base_ = static_cast<std::uint8_t*>(
            VirtualAlloc(nullptr, image_size_, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (image_base_ == nullptr) {
            throw std::runtime_error("VirtualAlloc failed for image mapping");
        }
    }

    // Copy each section's raw bytes from the object file into the reserved
    // image and zero any slack space not backed by file data.
    void copy_sections() const {
        for (const auto& section : sections_) {
            auto* destination = image_base_ + section.image_offset;
            std::memset(destination, 0, section.mapped_size);

            if (section.header.SizeOfRawData == 0) {
                continue;
            }

            const auto raw_offset = static_cast<std::size_t>(section.header.PointerToRawData);
            const auto raw_size = static_cast<std::size_t>(section.header.SizeOfRawData);
            if (raw_offset + raw_size > coff_bytes_.size()) {
                throw std::runtime_error("section raw data extends past the end of the buffer");
            }

            std::memcpy(destination, coff_bytes_.data() + raw_offset, raw_size);
        }
    }

    // Resolve a symbol that is defined by this object itself.
    void* resolve_defined_symbol(const IMAGE_SYMBOL& symbol) const {
        if (symbol.SectionNumber == IMAGE_SYM_ABSOLUTE) {
            return reinterpret_cast<void*>(static_cast<std::uintptr_t>(symbol.Value));
        }

        if (symbol.SectionNumber <= 0 || symbol.SectionNumber > static_cast<SHORT>(sections_.size())) {
            return nullptr;
        }

        const auto& section = sections_[symbol.SectionNumber - 1];
        return image_base_ + section.image_offset + symbol.Value;
    }

    /*
    Resolve a symbol that is undefined in the object and must come from the
    host process.

    This loader uses a simple strategy suitable for classroom examples:
    search a small set of already-loaded or loadable Win32/CRT modules and ask
    GetProcAddress for the export.

    A production-grade COFF linker would instead understand import libraries,
    weak externals, archive members, and many more symbol resolution rules.
    */
    void* resolve_import(const std::string& symbol_name) {
        const bool wants_iat_slot = symbol_name.rfind("__imp_", 0) == 0;
        const auto canonical_name = normalize_external_name(symbol_name);

        if (canonical_name.empty()) {
            return nullptr;
        }

        const auto cache_key = std::make_pair(canonical_name, wants_iat_slot);
        const auto cached = external_cache_.find(cache_key);
        if (cached != external_cache_.end()) {
            return cached->second;
        }

        static const char* kCandidateModules[] = {
            "kernel32.dll",
            "user32.dll",
            "advapi32.dll",
            "ntdll.dll",
            "msvcrt.dll",
            "ucrtbase.dll",
            "vcruntime140.dll",
        };

        FARPROC proc = nullptr;
        for (const auto* module_name : kCandidateModules) {
            HMODULE module = GetModuleHandleA(module_name);
            if (module == nullptr) {
                module = LoadLibraryA(module_name);
            }

            if (module == nullptr) {
                continue;
            }

            proc = GetProcAddress(module, canonical_name.c_str());
            if (proc != nullptr) {
                break;
            }
        }

        if (proc == nullptr) {
            return nullptr;
        }

        void* resolved = reinterpret_cast<void*>(proc);
        if (wants_iat_slot) {
            // Some objects expect __imp_* symbols to point at an Import Address
            // Table style slot rather than directly at the function body.
            const auto it = import_address_slots_.find(canonical_name);
            if (it != import_address_slots_.end()) {
                resolved = it->second.get();
            } else {
                auto slot = std::make_unique<void*>(resolved);
                resolved = slot.get();
                import_address_slots_.emplace(canonical_name, std::move(slot));
            }
        }

        external_cache_.emplace(cache_key, resolved);
        return resolved;
    }

    /*
    Convert every symbol-table entry into a runtime address.

    Primary cases:
    - defined symbol: address inside our mapped image
    - undefined symbol with value 0: import to resolve from the process
    - debug symbol: ignored for execution

    Unsupported here:
    - common symbols (undefined with non-zero size)
    */
    void resolve_symbols() {
        resolved_symbols_.resize(symbols_.size(), nullptr);

        for (std::size_t i = 0; i < symbols_.size(); ++i) {
            const auto& symbol = symbols_[i];
            void* resolved = nullptr;

            if (symbol.is_auxiliary) {
                resolved_symbols_[i] = nullptr;
                continue;
            }

            if (symbol.raw.SectionNumber > 0 || symbol.raw.SectionNumber == IMAGE_SYM_ABSOLUTE) {
                resolved = resolve_defined_symbol(symbol.raw);
            } else if (symbol.raw.SectionNumber == IMAGE_SYM_UNDEFINED && symbol.raw.Value == 0) {
                resolved = resolve_import(symbol.name);
            } else if (symbol.raw.SectionNumber == IMAGE_SYM_DEBUG) {
                resolved = nullptr;
            }

            if (symbol.raw.SectionNumber == IMAGE_SYM_UNDEFINED && symbol.raw.Value != 0) {
                throw std::runtime_error("common symbols are not supported");
            }

            if (resolved == nullptr && symbol.raw.SectionNumber != IMAGE_SYM_DEBUG &&
                symbol.raw.SectionNumber != IMAGE_SYM_UNDEFINED) {
                throw std::runtime_error("failed to resolve a defined symbol");
            }

            if (resolved == nullptr && symbol.raw.SectionNumber == IMAGE_SYM_UNDEFINED && symbol.raw.Value == 0) {
                throw std::runtime_error("failed to resolve external symbol: " + symbol.name);
            }

            resolved_symbols_[i] = resolved;
        }
    }

    /*
    Walk every relocation table and patch the mapped image.

    Relocations are the critical step that turns "object code assembled as if it
    will be linked later" into code that can run right now.

    Each relocation says, in effect:

        "At section X + offset Y, rewrite the field there so it references
         symbol Z correctly for relocation type T."
    */
    void apply_relocations() const {
        for (const auto& section : sections_) {
            if (section.header.PointerToRelocations == 0 || section.header.NumberOfRelocations == 0) {
                continue;
            }

            const auto table_offset = static_cast<std::size_t>(section.header.PointerToRelocations);
            const auto table_size =
                static_cast<std::size_t>(section.header.NumberOfRelocations) * sizeof(IMAGE_RELOCATION);
            if (table_offset + table_size > coff_bytes_.size()) {
                throw std::runtime_error("relocation table extends past the end of the buffer");
            }

            const auto* relocations =
                reinterpret_cast<const IMAGE_RELOCATION*>(coff_bytes_.data() + table_offset);
            auto* section_base = image_base_ + section.image_offset;

            for (WORD i = 0; i < section.header.NumberOfRelocations; ++i) {
                const auto& relocation = relocations[i];
                if (relocation.SymbolTableIndex >= resolved_symbols_.size()) {
                    throw std::runtime_error("relocation references an out-of-range symbol");
                }

                auto* patch_address = section_base + relocation.VirtualAddress;
                auto* symbol_address =
                    reinterpret_cast<std::uint8_t*>(resolved_symbols_[relocation.SymbolTableIndex]);
                if (symbol_address == nullptr) {
                    throw std::runtime_error("relocation references an unresolved symbol");
                }

                const auto patch_size = relocation_width(relocation.Type);
                if (patch_size == 0) {
                    throw std::runtime_error("unsupported relocation width");
                }

                if (patch_address < section_base ||
                    (patch_address + patch_size) > (section_base + section.mapped_size)) {
                    throw std::runtime_error("relocation patch offset falls outside the mapped section");
                }

                apply_relocation(relocation, relocation.SymbolTableIndex, patch_address, symbol_address);
            }
        }
    }

    /*
    Apply a single relocation.

    Students should read this side-by-side with the PE/COFF relocation type
    definitions:

    - ADDR64 / DIR32: absolute pointer fixups
    - REL32: RIP/EIP-relative call/jump/data references
    - SECTION / SECREL: metadata-style references used by some compiler output

    The exact arithmetic depends on what the relocation encodes:
    absolute address, image-relative offset, or displacement from the next
    instruction.
    */
    void apply_relocation(
        const IMAGE_RELOCATION& relocation,
        std::size_t symbol_index,
        std::uint8_t* patch_address,
        const std::uint8_t* symbol_address) const {
#if defined(_M_X64)
        switch (relocation.Type) {
            case IMAGE_REL_AMD64_ADDR64:
                *reinterpret_cast<std::uint64_t*>(patch_address) +=
                    reinterpret_cast<std::uint64_t>(symbol_address);
                return;

            case IMAGE_REL_AMD64_ADDR32:
                *reinterpret_cast<std::uint32_t*>(patch_address) +=
                    static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(symbol_address));
                return;

            case IMAGE_REL_AMD64_ADDR32NB:
                *reinterpret_cast<std::uint32_t*>(patch_address) +=
                    static_cast<std::uint32_t>(symbol_address - image_base_);
                return;

            case IMAGE_REL_AMD64_REL32:
            case IMAGE_REL_AMD64_REL32_1:
            case IMAGE_REL_AMD64_REL32_2:
            case IMAGE_REL_AMD64_REL32_3:
            case IMAGE_REL_AMD64_REL32_4:
            case IMAGE_REL_AMD64_REL32_5: {
                const auto bias = relocation.Type - IMAGE_REL_AMD64_REL32;
                const auto next_instruction = patch_address + sizeof(std::int32_t) + bias;
                const auto existing = *reinterpret_cast<std::int32_t*>(patch_address);
                const auto delta =
                    static_cast<std::int64_t>(symbol_address - next_instruction) + existing;
                if (delta < INT32_MIN || delta > INT32_MAX) {
                    throw std::runtime_error("REL32 relocation is out of range");
                }
                *reinterpret_cast<std::int32_t*>(patch_address) = static_cast<std::int32_t>(delta);
                return;
            }

            case IMAGE_REL_AMD64_SECTION:
                *reinterpret_cast<std::uint16_t*>(patch_address) +=
                    static_cast<std::uint16_t>(std::max<SHORT>(symbols_[symbol_index].raw.SectionNumber, 0));
                return;

            case IMAGE_REL_AMD64_SECREL: {
                const auto rva = static_cast<std::uint32_t>(symbol_address - image_base_);
                const auto symbol_section = find_symbol_section(symbol_address);
                if (symbol_section == nullptr) {
                    throw std::runtime_error("SECREL relocation could not identify the target section");
                }
                *reinterpret_cast<std::uint32_t*>(patch_address) +=
                    rva - static_cast<std::uint32_t>(symbol_section->image_offset);
                return;
            }

            default:
                throw std::runtime_error("unsupported AMD64 relocation type");
        }
#elif defined(_M_IX86)
        switch (relocation.Type) {
            case IMAGE_REL_I386_DIR32:
                *reinterpret_cast<std::uint32_t*>(patch_address) +=
                    static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(symbol_address));
                return;

            case IMAGE_REL_I386_REL32: {
                const auto existing = *reinterpret_cast<std::int32_t*>(patch_address);
                const auto next_instruction = patch_address + sizeof(std::int32_t);
                const auto delta =
                    static_cast<std::int64_t>(symbol_address - next_instruction) + existing;
                if (delta < INT32_MIN || delta > INT32_MAX) {
                    throw std::runtime_error("REL32 relocation is out of range");
                }
                *reinterpret_cast<std::int32_t*>(patch_address) = static_cast<std::int32_t>(delta);
                return;
            }

            case IMAGE_REL_I386_SECTION:
                *reinterpret_cast<std::uint16_t*>(patch_address) +=
                    static_cast<std::uint16_t>(std::max<SHORT>(symbols_[symbol_index].raw.SectionNumber, 0));
                return;

            case IMAGE_REL_I386_SECREL: {
                const auto rva = static_cast<std::uint32_t>(symbol_address - image_base_);
                const auto symbol_section = find_symbol_section(symbol_address);
                if (symbol_section == nullptr) {
                    throw std::runtime_error("SECREL relocation could not identify the target section");
                }
                *reinterpret_cast<std::uint32_t*>(patch_address) +=
                    rva - static_cast<std::uint32_t>(symbol_section->image_offset);
                return;
            }

            default:
                throw std::runtime_error("unsupported I386 relocation type");
        }
#endif
    }

    // Identify which mapped section owns a runtime address. This is needed for
    // relocations such as SECREL that care about a symbol's offset within its
    // section rather than just its absolute address.
    const SectionLayout* find_symbol_section(const std::uint8_t* symbol_address) const {
        for (const auto& section : sections_) {
            const auto* start = image_base_ + section.image_offset;
            const auto* end = start + section.mapped_size;
            if (symbol_address >= start && symbol_address < end) {
                return &section;
            }
        }

        return nullptr;
    }

    /*
    On x64, exception unwinding uses runtime function entries typically emitted
    into `.pdata`. Because this object is manually mapped rather than loaded as a
    normal PE image, Windows does not know about that function table unless we
    register it ourselves.
    */
    void register_unwind_info() {
#if defined(_M_X64)
        const auto it = std::find_if(sections_.begin(), sections_.end(), [](const SectionLayout& section) {
            return std::string(reinterpret_cast<const char*>(section.header.Name),
                               strnlen_s(reinterpret_cast<const char*>(section.header.Name), IMAGE_SIZEOF_SHORT_NAME)) ==
                   ".pdata";
        });

        if (it == sections_.end()) {
            return;
        }

        const auto entry_count = it->header.SizeOfRawData / sizeof(RUNTIME_FUNCTION);
        if (entry_count == 0) {
            return;
        }

        auto* function_table = reinterpret_cast<RUNTIME_FUNCTION*>(image_base_ + it->image_offset);
        if (!RtlAddFunctionTable(function_table, static_cast<DWORD>(entry_count),
                                 reinterpret_cast<DWORD64>(image_base_))) {
            throw std::runtime_error("RtlAddFunctionTable failed for .pdata");
        }

        unwind_table_ = function_table;
        unwind_entry_count_ = static_cast<DWORD>(entry_count);
#endif
    }

    // After all writes and fixups are complete, reduce each section to its final
    // intended access rights. This mirrors normal loader hardening behavior.
    void protect_sections() const {
        for (const auto& section : sections_) {
            DWORD old_protect = 0;
            if (!VirtualProtect(image_base_ + section.image_offset,
                                align_up(section.mapped_size, kPageSize),
                                section_protection(section.header),
                                &old_protect)) {
                throw std::runtime_error("VirtualProtect failed");
            }
        }
    }

    /*
    Pick a callable entry symbol.

    For a teaching/demo loader, we use a pragmatic strategy:
    1. prefer common names such as `main`
    2. otherwise fall back to the first defined symbol inside an executable section

    A more explicit interface would require the caller to name the symbol they
    want executed.
    */
    void* find_entry_point() const {
        static const char* kPreferredNames[] = {
            "main",
            "_main",
            "go",
            "entry",
            "EntryPoint",
        };

        for (const auto* preferred_name : kPreferredNames) {
            for (std::size_t i = 0; i < symbols_.size(); ++i) {
                if (!symbols_[i].is_auxiliary &&
                    symbols_[i].name == preferred_name &&
                    symbols_[i].raw.SectionNumber > 0) {
                    return resolved_symbols_[i];
                }
            }
        }

        for (std::size_t i = 0; i < symbols_.size(); ++i) {
            if (symbols_[i].is_auxiliary || symbols_[i].raw.SectionNumber <= 0) {
                continue;
            }

            const auto& section = sections_[symbols_[i].raw.SectionNumber - 1];
            if (is_executable_section(section.header) && resolved_symbols_[i] != nullptr) {
                return resolved_symbols_[i];
            }
        }

        throw std::runtime_error("could not find an executable entry symbol");
    }

    std::vector<std::uint8_t> coff_bytes_;
    const IMAGE_FILE_HEADER* header_ = nullptr;
    std::vector<SectionLayout> sections_;
    std::vector<SymbolRecord> symbols_;
    std::vector<void*> resolved_symbols_;
    std::uint8_t* image_base_ = nullptr;
    std::size_t image_size_ = 0;

    struct PairHash {
        std::size_t operator()(const std::pair<std::string, bool>& value) const noexcept {
            return std::hash<std::string>{}(value.first) ^ (std::hash<bool>{}(value.second) << 1U);
        }
    };

    std::unordered_map<std::pair<std::string, bool>, void*, PairHash> external_cache_;
    std::unordered_map<std::string, std::unique_ptr<void*>> import_address_slots_;
    PRUNTIME_FUNCTION unwind_table_ = nullptr;
    DWORD unwind_entry_count_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    try {
        /*
        Command-line contract:

            coff_loader path\to\something.obj

        The loader does not parse PE executables or DLLs here. It expects a raw
        relocatable COFF object file.
        */
        if (argc != 2) {
            std::cerr << "Usage: coff_loader <path-to-obj>\n";
            return 2;
        }

        auto bytes = load_file_bytes(argv[1]);
        CoffLoader loader(std::move(bytes));
        loader.load();
        loader.execute();
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Loader error: " << ex.what() << '\n';
        return 1;
    }
}
