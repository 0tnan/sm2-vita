"""Print the section and program headers of a 32-bit little-endian ELF."""
import struct, sys

def main():
    data = open(sys.argv[1], "rb").read()
    (e_type, e_machine, e_version, e_entry, e_phoff, e_shoff, e_flags, e_ehsize,
     e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx) = struct.unpack_from("<HHIIIIIHHHHHH", data, 16)
    print("entry 0x%08X flags 0x%08X phnum %d shnum %d" % (e_entry, e_flags, e_phnum, e_shnum))
    for i in range(e_phnum):
        p = struct.unpack_from("<8I", data, e_phoff + i * e_phentsize)
        print("  PH type %d off 0x%06X vaddr 0x%08X filesz 0x%06X memsz 0x%06X flags %d" % (p[0], p[1], p[2], p[4], p[5], p[6]))
    secs = [struct.unpack_from("<10I", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    if not secs:
        return
    stro = secs[e_shstrndx][4]
    for s in secs:
        name = data[stro + s[0]:data.index(b"\0", stro + s[0])].decode()
        print("  %-12s type %2d addr 0x%08X off 0x%06X size 0x%06X (%7d) flags 0x%X" % (name, s[1], s[3], s[4], s[5], s[5], s[2]))

main()
