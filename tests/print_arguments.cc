// A helper program for the tests: print_arguments <file> <arg>...
//
// Writes every <arg> to <file>, each followed by a NUL byte, so that empty
// arguments and line breaks stay apart. Exits 0, or 1 without <file> or when
// it can't write. Unlike printf, it also works under cmd.exe.

#include <fstream>
#include <ios>

int main(int argc, char **argv) {
    if (argc < 2) return 1;

    std::ofstream file(argv[1], std::ios::binary);
    for (int index = 2; index < argc; ++index) {
        file << argv[index] << '\0';
    }
    file.close();

    return file ? 0 : 1;
}
