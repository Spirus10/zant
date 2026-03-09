#include <iostream>
#include <fstream>
#include <vector>
#include <windows.h>
#include <winnt.h>

const char* load_coff_file(const char* filename) {
    
    std::ifstream file(filename, std::ios::binary | std::ios::ate);

    if(!file.is_open()) {
        std::cerr << "Unable to open COFF file." << std::endl;
        return nullptr;
    }

    size_t file_size = file.tellg();
    file.seekg(0, std::ios::beg);

    char* buffer = new char[file_size];

    if(!buffer) {
        std::cerr << "Failed to allocate memory for COFF file." << std::endl;
        return nullptr;
    }

    file.read(buffer, file_size);
    file.close();

    return buffer;

}

size_t get_coff_size(const char* filename) {

    std::ifstream file(filename, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "Failed to open file to get size!" << std::endl;
        return 0;
    }

    size_t file_size = file.tellg();
    file.close();
    return file_size;
}

IMAGE_FILE_HEADER* parse_section_headers(const char* file_path) {
    std::ifstream file(file_path, std::ios::binary);

    if(!file.is_open()) {
        std::cerr << "Unable to open COFF file." << std::endl;
        return;
    }

    IMAGE_FILE_HEADER file_header;
    file.read(reinterpret_cast<char*>(&file_header), sizeof(file_header));

    std::cout << "Number of sections: " << file_header.NumberOfSections << std::endl;
    std::cout << "Size of optional header: " << file_header.SizeOfOptionalHeader << std::endl;

    file.close();
}

void* allocate_section_memory(size_t section_size, DWORD protection) {
    void* section_memory = VirtualAlloc(nullptr, section_size, MEM_COMMIT | MEM_RESERVE, protection);
    
    if(!section_memory) {
        std::cerr << "Memory Allocation for section failed!" << std::endl;
        return nullptr;
    }

    return section_memory
}

void copy_section_data(const char* section_data, size_t section_size, void* destination) {
    // Copies raw section data to allocated memory from `allocate_section_memory()`
    memcpy(destination, section_data, section_size);
}

DWORD get_section_protection(IMAGE_SECTION_HEADER& section) {
    DWORD protection = 0;

    // Check if section is executable
    if(section.Characteristics & IMAGE_SCN_MEM_EXECUTE) {
        if(section.Characteristics & IMAGE_SCN_MEM_READ) {
            protection = (section.Characteristics & IMAGE_SCN_MEM_WRITE) ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
        } else {
            protection = PAGE_EXECUTE;
        }
    } else {
        if(section.Characteristics & IMAGE_SCN_MEM_READ) {
            protection = (section.Characteristics & IMAGE_SCN_MEM_WRITE) ? PAGE_READWRITE : PAGE_READONLY;
        } else if(section.Characteristics & IMAGE_SCN_MEM_WRITE) {
            protection = PAGE_WRITECOPY;
        }
    }

    // Default if no attributes matched
    if (protection == 0) protection = PAGE_NOACCESS;

    return protection;
}

bool set_mem_protection(void* section_mem, size_t section_size, DWORD protection) {
    DWORD old_protection;
    if (!VirtualProtect(section_memory, section_size, protection, &old_protection) {
        std::cerr << "Failed to set memory protection!" << std::endl;
        return false;
    }
    return true;
}

struct Relocation_Entry {
    DWORD VirtualAddress;
    WORD Type; // Type of relocation (e.g., IMAGE_REL_I386_DIR32 for 32-bit absolute address)
}

std::vector<Relocation_Entry> parse_relocations(const char* coff_data, size_t coff_size) {
    // Assume COFF data is correctly loaded and parsed
    std::vector<Relocation_Entry> relocations;

    IMAGE_FILE_HEADER* file_header = reinterpret_cast<IMAGE_FILE_HEADER*>(coff_data);

    IMAGE_SECTION_HEADER* section_headers = reinterpret_cast<IMAGE_SECTION_HEADER*>(coff_data + sizeof(IMAGE_FILE_HEADER));
    
    for(int i = 0; i i< file_header->NumberOfSections; i++) {
        if(section_headers[i].PointerToRelocations != 0 && section_headers[i].NumberOfRelocations > 0 ) {
                     // Calculate the actual location of the relocation entries within the COFF file
            IMAGE_RELOCATION* relocation_table = reinterpret_cast<IMAGE_RELOCATION*>(
                coffData + sectionHeaders[i].PointerToRelocations
            );

            // Iterate through each relocation entry in this section
            for (int j = 0; j < sectionHeaders[i].NumberOfRelocations; j++) {
                // Create a RelocationEntry and fill in its details
                Relocation_Entry entry;
                entry.VirtualAddress = relocation_table[j].VirtualAddress;
                entry.Type = relocation_table[j].Type;
                relocations.push_back(entry);

        }
    }
    return relocations;
}

void apply_relocations(IMAGE_SECTION_HEADER* section_headers, size_t section_count, BYTE* base_address, IMAGE_RELOCATION&* relocations, size_t relocation_count) {
    for(size_t i = 0; i < relocation_count; i++) {
        DWORD* relocation_target = reinterpret_cast<DWORD*>(base_address + relocations[i].VirtualAddress);

        *relocation_target += reinterpret_cast<DWORD>(base_address);
    }
}

void execute_coff(const char* coff_data, size_t coff_size) {
    // Parse coff headers and sections
    IMAGE_SECTION_HEADER* section_headers = parse_section_headers(coff_data, coff_size);

    for(int i = 0; i < section_headers.NumberOfSections; i++) {

        size_t section_size = section_headers[i].SizeOfRawData;

        DWORD protection = GetSectionProtection(section_headers[i]);

        void* allocated_section = allocate_section_memory(section_size, protection);

        if(!allocated_section) continue;

        copy_section_data(coff_data + section_headers[i].PointerToRawData, section_size, allocated_section);

        set_mem_protection(allocated_section, section_size, protection);

    }

    IMAGE_RELOCATION* relocations = parse_relocations(coff_data, coff_size);
    apply_relocations(section_headers, number_of_sections, base_address, relocations, relocation_count);

    typedef void (*EntryPointFunc)();
    EntryPointFunc entry_point = reinterpret_cast<EntryPointFunc>(find_entry_point(base_address, section_headers));

    entry_point();
}

int main() {
    const char* coff_file_data = load_coff_file("hello.obj");
    size_t coff_file_size = get_coff_size("hello.obj");

    execute_coff(coff_file_data, coff_file_size);
    return 0;
}
