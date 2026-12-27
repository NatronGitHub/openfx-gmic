// Build tool (not shipped): reads and writes the G'MIC standard library header,
// gmic_stdlib_community.h, for CMakeLists.txt (GPL builds), without a G'MIC interpreter.
//
// gmic.cpp embeds its standard library as the array data_gmic: a CImg-serialized list of one
// uint8 image, the library's text followed by a null byte, zlib-compressed. G'MIC's Makefile
// writes it with 'gmic it update<version>.gmic "(0)" a y serialize uint8,1,0 o -.h'.
//
// Usage:
//   gmic_stdlib_zlib inflate <gmic_stdlib_community.h> <output .gmic>
//     writes the library's text (without its trailing null bytes);
//   gmic_stdlib_zlib deflate <.gmic> <output gmic_stdlib_community.h> [<comment line>...]
//     writes the header, with the comment lines at its top (as .github/workflows/gmic_stdlib_header.py).
// The output is written to <output>.tmp, then renamed. Exit status 0 on success, 1 on error.
//
// G'MIC defines the format (its serialize command, which gmic_stdlib_commercial.sh also runs
// through the gmic command line). This tool re-implements it, as do one other reader and one other
// writer, in Python: tests/functional/render_plugins.py's stdlib_text_of() and
// .github/workflows/gmic_stdlib_header.py; if G'MIC changes the format, the change is made in all
// three. This tool requires a 1xNx1x1 image whose compressed size matches the data;
// stdlib_text_of() also reads an uncompressed one.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#include <zlib.h>

namespace {

bool fail(const std::string& msg)
{
    std::fprintf(stderr, "gmic_stdlib_zlib: %s\n", msg.c_str());
    return false;
}

bool readFile(const std::string& path, std::string& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return fail("cannot read " + path);
    }
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (f.bad()) {
        return fail("cannot read " + path);
    }
    return true;
}

bool writeFile(const std::string& path, const std::string& data)
{
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f || !f.write(data.data(), static_cast<std::streamsize>(data.size())) || !f.flush()) {
            return fail("cannot write " + tmp);
        }
    }
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        return fail("cannot rename " + tmp + " to " + path);
    }
    return true;
}

// The bytes of the data_gmic array of a header.
bool arrayBytes(const std::string& src, std::vector<unsigned char>& bytes)
{
    const char* const start = "data_gmic[] = {";
    const std::size_t b = src.find(start);
    if (b == std::string::npos) {
        return fail("no data_gmic array");
    }
    const std::size_t e = src.find('}', b);
    if (e == std::string::npos) {
        return fail("unterminated data_gmic array");
    }
    unsigned long v = 0;
    bool inNumber = false;
    for (std::size_t i = b + std::strlen(start); i <= e; ++i) {
        const char c = src[i];
        if (c >= '0' && c <= '9') {
            v = v * 10 + static_cast<unsigned long>(c - '0');
            inNumber = true;
            if (v > 255) {
                return fail("a value of data_gmic is not a byte");
            }
        } else if (inNumber) {
            bytes.push_back(static_cast<unsigned char>(v));
            v = 0;
            inNumber = false;
        }
    }
    return true;
}

bool inflateHeader(const std::string& in, const std::string& out)
{
    std::string src;
    std::vector<unsigned char> bytes;
    if (!readFile(in, src) || !arrayBytes(src, bytes)) {
        return false;
    }
    // "1 uint8 little_endian\n" then "<w> <h> <d> <s> #<compressed size>\n" then the data
    const std::string data(bytes.begin(), bytes.end());
    const std::size_t nl1 = data.find('\n');
    const std::size_t nl2 = nl1 == std::string::npos ? nl1 : data.find('\n', nl1 + 1);
    if (nl2 == std::string::npos || data.compare(0, nl1, "1 uint8 little_endian") != 0) {
        return fail(in + ": data_gmic is not a serialized list of one uint8 image");
    }
    // G'MIC's Makefile and deflate below write a 1xNx1x1 image ('a y'); at most 1 GiB
    unsigned long w = 0, h = 0, d = 0, s = 0, csize = 0;
    if (std::sscanf(data.c_str() + nl1 + 1, "%lu %lu %lu %lu #%lu", &w, &h, &d, &s, &csize) != 5 ||
        w != 1 || d != 1 || s != 1 || h == 0 || h > (1UL << 30) || csize != data.size() - nl2 - 1) {
        return fail(in + ": data_gmic is not a compressed 1xNx1x1 image of its size");
    }
    std::string text(h, '\0');
    uLongf len = static_cast<uLongf>(text.size());
    if (uncompress(reinterpret_cast<Bytef*>(&text[0]), &len,
                   reinterpret_cast<const Bytef*>(data.data() + nl2 + 1), static_cast<uLong>(csize)) != Z_OK ||
        len != text.size()) {
        return fail(in + ": cannot decompress data_gmic");
    }
    // the text ends with a null byte (G'MIC's '"(0)" a y'); strip every trailing one
    while (!text.empty() && text.back() == '\0') {
        text.pop_back();
    }
    return writeFile(out, text);
}

bool deflateHeader(const std::string& in, const std::string& out, const std::vector<std::string>& notes)
{
    std::string text;
    if (!readFile(in, text)) {
        return false;
    }
    text.push_back('\0');
    uLongf clen = compressBound(static_cast<uLong>(text.size()));
    std::vector<unsigned char> c(clen);
    if (compress2(c.data(), &clen, reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()), 9) != Z_OK) {
        return fail("cannot compress " + in);
    }
    std::ostringstream head;
    head << "1 uint8 little_endian\n1 " << text.size() << " 1 1 #" << clen << "\n";
    std::string buffer = head.str();
    buffer.append(reinterpret_cast<const char*>(c.data()), clen);

    std::ostringstream h;
    h << "/*\n #\n #  File        : gmic_stdlib_community.h\n #\n";
    for (const std::string& note : notes) {
        h << " #  " << note << "\n";
    }
    h << " #\n*/\n/* Define image 'gmic' of size 1x" << buffer.size() << "x1x1 and type 'const unsigned char' */\n"
      << "const unsigned char data_gmic[] = {\n";
    for (std::size_t i = 0; i < buffer.size(); ++i) {
        h << (i % 16 == 0 ? "  " : " ") << static_cast<unsigned>(static_cast<unsigned char>(buffer[i]));
        h << (i + 1 == buffer.size() ? " };\n" : (i % 16 == 15 ? ",\n" : ","));
    }
    h << "\nconst unsigned long size_data_gmic = (unsigned long)sizeof(data_gmic);\n";
    return writeFile(out, h.str());
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 4 && std::strcmp(argv[1], "inflate") == 0) {
        return inflateHeader(argv[2], argv[3]) ? 0 : 1;
    }
    if (argc >= 4 && std::strcmp(argv[1], "deflate") == 0) {
        return deflateHeader(argv[2], argv[3], std::vector<std::string>(argv + 4, argv + argc)) ? 0 : 1;
    }
    std::fprintf(stderr, "usage: gmic_stdlib_zlib inflate <header> <output .gmic>\n"
                         "       gmic_stdlib_zlib deflate <.gmic> <output header> [<comment line>...]\n");
    return 1;
}
