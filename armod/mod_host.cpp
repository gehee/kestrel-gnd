// The program that runs a mod's script in a process of its own (modhost/), as it was built with this one: its file
// is in here, and is started from memory.
#include "armod/program.hpp"

namespace armod {

std::string mod_host_file, mod_host_other;

#ifdef MOD_HOST_ELF
extern "C" const unsigned char kestrel_mod_host[], kestrel_mod_host_end[];
__asm__(".section .rodata\n.balign 16\n.global kestrel_mod_host\nkestrel_mod_host:\n.incbin \"" MOD_HOST_ELF "\"\n"
        ".global kestrel_mod_host_end\nkestrel_mod_host_end:\n.byte 0\n.previous\n");
std::string mod_host_elf() {
    if (!mod_host_other.empty()) return mod_host_other;
    return std::string((const char*)kestrel_mod_host, (size_t)(kestrel_mod_host_end - kestrel_mod_host));
}
#else
std::string mod_host_elf() { return std::string(); }
#endif

}  // namespace armod
