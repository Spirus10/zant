#include "coff_loader.h"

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
thread_local std::string* g_active_output_buffer = nullptr;

extern "C" void zant_noop_chkstk() {}

std::size_t align_up(std::size_t value, std::size_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

std::string read_symbol_name(const IMAGE_SYMBOL& symbol, const char* string_table, std::size_t string_table_size) {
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

void* resolve_special_symbol(const std::string& symbol_name, std::uint8_t* image_base) {
    if (symbol_name == "__ImageBase" || symbol_name == "_ImageBase") {
        return image_base;
    }

    if (symbol_name == "__chkstk" ||
        symbol_name == "_chkstk" ||
        symbol_name == "__chkstk_ms" ||
        symbol_name == "_chkstk_ms") {
        return reinterpret_cast<void*>(&zant_noop_chkstk);
    }

    return nullptr;
}

DWORD section_protection(const IMAGE_SECTION_HEADER& section) {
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
#else
    return 0;
#endif
}

struct SectionLayout {
    IMAGE_SECTION_HEADER header{};
    std::size_t image_offset = 0;
    std::size_t mapped_size = 0;
};

struct SymbolRecord {
    IMAGE_SYMBOL raw{};
    std::string name;
    bool is_auxiliary = false;
};

class CoffLoader {
public:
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
        if (unwind_table_ != nullptr) {
            RtlDeleteFunctionTable(unwind_table_);
        }
#endif

        if (image_base_ != nullptr) {
            VirtualFree(image_base_, 0, MEM_RELEASE);
        }
    }

    void load() {
        layout_sections();
        copy_sections();
        resolve_symbols();
        apply_relocations();
        register_unwind_info();
        protect_sections();
    }

    int execute(std::string_view requested_entrypoint) {
        const auto entry = find_entry_point(requested_entrypoint);
        FlushInstructionCache(GetCurrentProcess(), image_base_, image_size_);

#if defined(_M_X64)
        using EntryPoint = int (*)();
#elif defined(_M_IX86)
        using EntryPoint = int (__cdecl*)();
#else
#error Unsupported host architecture
#endif

        return reinterpret_cast<EntryPoint>(entry)();
    }

private:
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

    void layout_sections() {
        std::size_t cursor = 0;
        for (auto& section : sections_) {
            cursor = align_up(cursor, kPageSize);
            section.image_offset = cursor;
            cursor += align_up(section.mapped_size, kPageSize);
        }

        if (cursor == 0) {
            cursor = kPageSize;
        }

#if defined(_M_X64)
        import_thunk_offset_ = align_up(cursor, kPageSize);
        import_thunk_capacity_ = kPageSize;
        cursor = import_thunk_offset_ + import_thunk_capacity_;
#endif

        image_size_ = cursor;
        image_base_ = static_cast<std::uint8_t*>(
            VirtualAlloc(nullptr, image_size_, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (image_base_ == nullptr) {
            throw std::runtime_error("VirtualAlloc failed for image mapping");
        }
    }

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

    void* resolve_import(const std::string& symbol_name) {
        if (void* special = resolve_special_symbol(symbol_name, image_base_); special != nullptr) {
            return special;
        }

        const bool wants_iat_slot = symbol_name.rfind("__imp_", 0) == 0;
        const auto canonical_name = normalize_external_name(symbol_name);

        if (void* special = resolve_special_symbol(canonical_name, image_base_); special != nullptr) {
            if (wants_iat_slot) {
                const auto it = import_address_slots_.find(canonical_name);
                if (it != import_address_slots_.end()) {
                    return it->second.get();
                }

                auto slot = std::make_unique<void*>(special);
                auto* resolved = slot.get();
                import_address_slots_.emplace(canonical_name, std::move(slot));
                return resolved;
            }

            return special;
        }

        if (canonical_name.empty()) {
            return nullptr;
        }

        const auto cache_key = std::make_pair(canonical_name, wants_iat_slot);
        const auto cached = external_cache_.find(cache_key);
        if (cached != external_cache_.end()) {
            return cached->second;
        }

        FARPROC proc = nullptr;
        if (HMODULE current_module = GetModuleHandleA(nullptr)) {
            proc = GetProcAddress(current_module, canonical_name.c_str());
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

        if (proc == nullptr) {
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
        }

        if (proc == nullptr) {
            return nullptr;
        }

        void* resolved = reinterpret_cast<void*>(proc);
        if (wants_iat_slot) {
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

    void resolve_symbols() {
        resolved_symbols_.resize(symbols_.size(), nullptr);

        for (std::size_t i = 0; i < symbols_.size(); ++i) {
            const auto& symbol = symbols_[i];
            void* resolved = nullptr;

            if (symbol.is_auxiliary) {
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

    void apply_relocations() {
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

    void apply_relocation(
        const IMAGE_RELOCATION& relocation,
        std::size_t symbol_index,
        std::uint8_t* patch_address,
        const std::uint8_t* symbol_address) {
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
                auto resolved_target = symbol_address;
                auto delta =
                    static_cast<std::int64_t>(resolved_target - next_instruction) + existing;
                if (delta < INT32_MIN || delta > INT32_MAX) {
                    resolved_target = get_or_create_rel32_thunk(symbol_index, symbol_address);
                    delta = static_cast<std::int64_t>(resolved_target - next_instruction) + existing;
                    if (delta < INT32_MIN || delta > INT32_MAX) {
                        throw std::runtime_error("REL32 relocation is out of range");
                    }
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
#endif
    }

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

#if defined(_M_X64)
        if (import_thunk_capacity_ != 0) {
            DWORD old_protect = 0;
            if (!VirtualProtect(image_base_ + import_thunk_offset_,
                                import_thunk_capacity_,
                                PAGE_EXECUTE_READ,
                                &old_protect)) {
                throw std::runtime_error("VirtualProtect failed for import thunk page");
            }
        }
#endif
    }

#if defined(_M_X64)
    const std::uint8_t* get_or_create_rel32_thunk(std::size_t symbol_index, const std::uint8_t* target) {
        const auto& symbol = symbols_[symbol_index];
        const auto thunk_key = symbol.name;
        const auto existing = rel32_import_thunks_.find(thunk_key);
        if (existing != rel32_import_thunks_.end()) {
            return existing->second;
        }

        constexpr std::size_t kThunkSize = 12;
        if (import_thunk_capacity_ == 0 || (import_thunk_used_ + kThunkSize) > import_thunk_capacity_) {
            throw std::runtime_error("import thunk page exhausted");
        }

        auto* thunk = image_base_ + import_thunk_offset_ + import_thunk_used_;
        thunk[0] = 0x48;
        thunk[1] = 0xB8;
        *reinterpret_cast<std::uint64_t*>(thunk + 2) = reinterpret_cast<std::uint64_t>(target);
        thunk[10] = 0xFF;
        thunk[11] = 0xE0;

        import_thunk_used_ += kThunkSize;
        rel32_import_thunks_.emplace(thunk_key, thunk);
        return thunk;
    }
#endif

    void* find_entry_point(std::string_view requested_entrypoint) const {
        if (!requested_entrypoint.empty()) {
            for (std::size_t i = 0; i < symbols_.size(); ++i) {
                if (!symbols_[i].is_auxiliary &&
                    symbols_[i].name == requested_entrypoint &&
                    symbols_[i].raw.SectionNumber > 0) {
                    return resolved_symbols_[i];
                }
            }

            throw std::runtime_error("requested entrypoint was not found: " + std::string(requested_entrypoint));
        }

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
#if defined(_M_X64)
    std::unordered_map<std::string, std::uint8_t*> rel32_import_thunks_;
    std::size_t import_thunk_offset_ = 0;
    std::size_t import_thunk_capacity_ = 0;
    std::size_t import_thunk_used_ = 0;
#endif
    PRUNTIME_FUNCTION unwind_table_ = nullptr;
};

}  // namespace

extern "C" __declspec(dllexport) void zant_set_output(const char* text) {
    if (g_active_output_buffer != nullptr) {
        *g_active_output_buffer = text != nullptr ? text : "";
    }
}

namespace zant {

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

ExecuteCoffResult execute_coff_object(
    const std::vector<std::uint8_t>& object_bytes,
    std::string_view entrypoint,
    const std::vector<std::uint8_t>& args) {
    (void)args;

    ExecuteCoffResult result{};

    try {
        CoffLoader loader(object_bytes);
        loader.load();

        std::string output_buffer;
        g_active_output_buffer = &output_buffer;
        result.exit_code = loader.execute(entrypoint);
        g_active_output_buffer = nullptr;

        result.success = true;
        result.output_text = std::move(output_buffer);
        return result;
    } catch (const std::exception& ex) {
        g_active_output_buffer = nullptr;
        result.success = false;
        result.error_message = ex.what();
        return result;
    }
}

}  // namespace zant
