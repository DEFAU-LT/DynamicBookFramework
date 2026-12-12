// SwfSplice: copy compiled AS2 classes into a base SWF.
//
//   SwfSplice <base.swf> <compiled.swf> <out.swf> [__Packages.BookMenu ...] [--fonts fonts.swf]
//
// Takes the DoInitAction bytecode of each named class from <compiled.swf> (what JPEXS wrote)
// and puts it into <base.swf> (vanilla book.swf). Every other tag stays byte-for-byte vanilla.
// Needed because JPEXS -replace also recompiles gfx.io.GameDelegate from its own stub.
// --fonts: also adds every DefineFont3 of fonts.swf (our bold/italic book fonts, tools/fontgen)
// to the start of the movie, with new character ids.
// Output is a CWS SWF like vanilla (zlib container with stored blocks: no compressor needed).

#include "Inflate.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using Bytes = std::vector<std::uint8_t>;

    struct Tag
    {
        std::uint16_t code;
        Bytes         body;
        bool          longForm;
    };

    struct Swf
    {
        std::uint8_t     version{};
        Bytes            header;  // RECT + frame rate + frame count
        std::vector<Tag> tags;
    };

    std::uint16_t U16(const Bytes& a_b, std::size_t a_p)
    {
        if (a_p + 2 > a_b.size()) throw std::runtime_error("truncated swf");
        return static_cast<std::uint16_t>(a_b[a_p] | (a_b[a_p + 1] << 8));
    }

    std::uint32_t U32(const Bytes& a_b, std::size_t a_p)
    {
        if (a_p + 4 > a_b.size()) throw std::runtime_error("truncated swf");
        return a_b[a_p] | (a_b[a_p + 1] << 8) | (a_b[a_p + 2] << 16) | (static_cast<std::uint32_t>(a_b[a_p + 3]) << 24);
    }

    void Put16(Bytes& a_b, std::uint32_t a_v)
    {
        a_b.push_back(static_cast<std::uint8_t>(a_v));
        a_b.push_back(static_cast<std::uint8_t>(a_v >> 8));
    }

    void Put32(Bytes& a_b, std::uint32_t a_v)
    {
        Put16(a_b, a_v & 0xFFFF);
        Put16(a_b, a_v >> 16);
    }

    Bytes ReadFile(const std::string& a_path)
    {
        std::ifstream f(a_path, std::ios::binary);
        if (!f) throw std::runtime_error("cannot open " + a_path);
        return Bytes(std::istreambuf_iterator<char>(f), {});
    }

    Swf Load(const std::string& a_path)
    {
        const Bytes file = ReadFile(a_path);
        if (file.size() < 8) throw std::runtime_error(a_path + ": too small");
        Bytes body;
        if (file[0] == 'C' && file[1] == 'W' && file[2] == 'S') {
            body = swf::ZlibInflate(file.data() + 8, file.size() - 8, U32(file, 4));
        } else if (file[0] == 'F' && file[1] == 'W' && file[2] == 'S') {
            body.assign(file.begin() + 8, file.end());
        } else {
            throw std::runtime_error(a_path + ": not a SWF (or LZMA-compressed, unsupported)");
        }

        Swf swf;
        swf.version = file[3];
        const int         nbits = body.at(0) >> 3;
        const std::size_t headerLen = (5 + 4 * nbits + 7) / 8 + 4;
        swf.header.assign(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(headerLen));

        std::size_t pos = headerLen;
        while (pos < body.size()) {
            const std::uint16_t codeLen = U16(body, pos);
            pos += 2;
            Tag         tag{ static_cast<std::uint16_t>(codeLen >> 6), {}, (codeLen & 0x3F) == 0x3F };
            std::size_t len = codeLen & 0x3F;
            if (tag.longForm) {
                len = U32(body, pos);
                pos += 4;
            }
            if (pos + len > body.size()) throw std::runtime_error(a_path + ": tag past end of file");
            tag.body.assign(body.begin() + static_cast<std::ptrdiff_t>(pos), body.begin() + static_cast<std::ptrdiff_t>(pos + len));
            pos += len;
            const bool end = tag.code == 0;
            swf.tags.push_back(std::move(tag));
            if (end) break;
        }
        return swf;
    }

    std::map<std::string, std::uint16_t> Exports(const Swf& a_swf)
    {
        std::map<std::string, std::uint16_t> names;
        for (const auto& tag : a_swf.tags) {
            if (tag.code != 56) continue;  // ExportAssets
            const auto  count = U16(tag.body, 0);
            std::size_t p = 2;
            for (std::uint16_t i = 0; i < count; ++i) {
                const auto  id = U16(tag.body, p);
                std::size_t end = p + 2;
                while (end < tag.body.size() && tag.body[end] != 0) ++end;
                names[std::string(tag.body.begin() + static_cast<std::ptrdiff_t>(p + 2), tag.body.begin() + static_cast<std::ptrdiff_t>(end))] = id;
                p = end + 1;
            }
        }
        return names;
    }

    Tag* InitAction(Swf& a_swf, std::uint16_t a_spriteId)
    {
        for (auto& tag : a_swf.tags) {
            if (tag.code == 59 && U16(tag.body, 0) == a_spriteId) return &tag;  // DoInitAction
        }
        return nullptr;
    }

    void Save(const Swf& a_swf, const std::string& a_path)
    {
        Bytes body = a_swf.header;
        for (const auto& tag : a_swf.tags) {
            const bool longForm = tag.longForm || tag.body.size() >= 0x3F;
            Put16(body, static_cast<std::uint32_t>(tag.code << 6) | (longForm ? 0x3F : static_cast<std::uint32_t>(tag.body.size())));
            if (longForm) Put32(body, static_cast<std::uint32_t>(tag.body.size()));
            body.insert(body.end(), tag.body.begin(), tag.body.end());
        }
        Bytes out{ 'C', 'W', 'S', a_swf.version };
        Put32(out, static_cast<std::uint32_t>(body.size() + 8));  // uncompressed length, like vanilla
        const Bytes packed = swf::ZlibStore(body.data(), body.size());
        out.insert(out.end(), packed.begin(), packed.end());

        std::ofstream f(a_path, std::ios::binary | std::ios::trunc);
        if (!f) throw std::runtime_error("cannot write " + a_path);
        f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        std::cout << "wrote " << a_path << " (" << out.size() << " bytes)\n";
    }
}

namespace
{
    // Adds the DefineFont3 tags of a_fonts at the start of a_base (after the header tags).
    void AddFonts(Swf& a_base, const Swf& a_fonts)
    {
        constexpr std::uint16_t kFirstId = 0x7000;  // far above the ids book.swf uses
        std::vector<Tag>        fonts;
        std::uint16_t           id = kFirstId;
        for (const auto& tag : a_fonts.tags) {
            if (tag.code != 75 || tag.body.size() < 2) continue;  // DefineFont3
            Tag copy = tag;
            copy.body[0] = static_cast<std::uint8_t>(id);
            copy.body[1] = static_cast<std::uint8_t>(id >> 8);
            copy.longForm = true;
            fonts.push_back(std::move(copy));
            ++id;
        }
        auto at = a_base.tags.begin();
        while (at != a_base.tags.end() && (at->code == 69 || at->code == 77 || at->code == 9 || at->code == 65 || at->code == 41)) {
            ++at;  // FileAttributes, Metadata, SetBackgroundColor, ScriptLimits, ProductInfo
        }
        a_base.tags.insert(at, fonts.begin(), fonts.end());
        std::cout << "added " << fonts.size() << " fonts\n";
    }
}

int main(int argc, char** argv)
{
    if (argc < 4) {
        std::cerr << "usage: SwfSplice <base.swf> <compiled.swf> <out.swf> [__Packages.Class ...] [--fonts fonts.swf]\n";
        return 2;
    }
    try {
        Swf       base = Load(argv[1]);
        Swf       compiled = Load(argv[2]);
        const auto baseIds = Exports(base);
        const auto compiledIds = Exports(compiled);

        std::vector<std::string> classes;
        std::string              fontsPath;
        for (int i = 4; i < argc; ++i) {
            if (std::string(argv[i]) == "--fonts" && i + 1 < argc) {
                fontsPath = argv[++i];
            } else {
                classes.emplace_back(argv[i]);
            }
        }
        if (classes.empty()) classes.emplace_back("__Packages.BookMenu");

        for (const auto& name : classes) {
            const auto b = baseIds.find(name);
            const auto c = compiledIds.find(name);
            if (b == baseIds.end()) throw std::runtime_error(name + " is not exported by the base swf");
            if (c == compiledIds.end()) throw std::runtime_error(name + " is not exported by the compiled swf");
            Tag* target = InitAction(base, b->second);
            Tag* source = InitAction(compiled, c->second);
            if (!target || !source) throw std::runtime_error(name + ": DoInitAction not found");

            Bytes body;
            Put16(body, b->second);
            body.insert(body.end(), source->body.begin() + 2, source->body.end());
            target->body = std::move(body);
            std::cout << "spliced " << name << ": " << source->body.size() - 2 << " bytes of bytecode\n";
        }
        if (!fontsPath.empty()) {
            AddFonts(base, Load(fontsPath));
        }
        Save(base, argv[3]);
    } catch (const std::exception& e) {
        std::cerr << "SwfSplice: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
