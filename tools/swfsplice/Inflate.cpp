#include "Inflate.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace swf
{
    namespace
    {
        constexpr int kMaxBits = 15;

        struct Huffman
        {
            std::array<std::uint16_t, kMaxBits + 1> count{};
            std::vector<std::uint16_t>              symbol;
        };

        class Reader
        {
        public:
            Reader(const std::uint8_t* a_data, std::size_t a_size) :
                _data(a_data), _size(a_size) {}

            int Bit()
            {
                if (_bitCount == 0) {
                    if (_pos >= _size) {
                        throw std::runtime_error("inflate: unexpected end of data");
                    }
                    _bitBuf = _data[_pos++];
                    _bitCount = 8;
                }
                const int bit = _bitBuf & 1;
                _bitBuf >>= 1;
                --_bitCount;
                return bit;
            }

            int Bits(int a_need)
            {
                int value = 0;
                for (int i = 0; i < a_need; ++i) {
                    value |= Bit() << i;
                }
                return value;
            }

            void AlignToByte() { _bitCount = 0; }

            std::uint8_t Byte()
            {
                if (_pos >= _size) {
                    throw std::runtime_error("inflate: unexpected end of data");
                }
                return _data[_pos++];
            }

        private:
            const std::uint8_t* _data;
            std::size_t         _size;
            std::size_t         _pos{ 0 };
            unsigned            _bitBuf{ 0 };
            int                 _bitCount{ 0 };
        };

        Huffman Build(const std::uint16_t* a_lengths, int a_n)
        {
            Huffman h;
            h.symbol.assign(static_cast<std::size_t>(a_n), 0);
            for (int s = 0; s < a_n; ++s) {
                ++h.count[a_lengths[s]];
            }
            std::array<std::uint16_t, kMaxBits + 1> offs{};
            for (int len = 1; len < kMaxBits; ++len) {
                offs[len + 1] = static_cast<std::uint16_t>(offs[len] + h.count[len]);
            }
            for (int s = 0; s < a_n; ++s) {
                if (a_lengths[s] != 0) {
                    h.symbol[offs[a_lengths[s]]++] = static_cast<std::uint16_t>(s);
                }
            }
            return h;
        }

        int Decode(Reader& a_in, const Huffman& a_h)
        {
            int code = 0, first = 0, index = 0;
            for (int len = 1; len <= kMaxBits; ++len) {
                code |= a_in.Bit();
                const int count = a_h.count[len];
                if (code - count < first) {
                    return a_h.symbol[static_cast<std::size_t>(index + (code - first))];
                }
                index += count;
                first += count;
                first <<= 1;
                code <<= 1;
            }
            throw std::runtime_error("inflate: bad huffman code");
        }

        constexpr std::uint16_t kLenBase[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        constexpr std::uint16_t kLenExtra[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        constexpr std::uint16_t kDistBase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
            4097, 6145, 8193, 12289, 16385, 24577 };
        constexpr std::uint16_t kDistExtra[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

        void Codes(Reader& a_in, std::vector<std::uint8_t>& a_out, const Huffman& a_lit, const Huffman& a_dist)
        {
            for (;;) {
                int sym = Decode(a_in, a_lit);
                if (sym < 256) {
                    a_out.push_back(static_cast<std::uint8_t>(sym));
                } else if (sym == 256) {
                    return;
                } else {
                    sym -= 257;
                    if (sym >= 29) {
                        throw std::runtime_error("inflate: bad length symbol");
                    }
                    const std::size_t len = kLenBase[sym] + static_cast<std::size_t>(a_in.Bits(kLenExtra[sym]));
                    const int         dsym = Decode(a_in, a_dist);
                    if (dsym >= 30) {
                        throw std::runtime_error("inflate: bad distance symbol");
                    }
                    const std::size_t dist = kDistBase[dsym] + static_cast<std::size_t>(a_in.Bits(kDistExtra[dsym]));
                    if (dist > a_out.size()) {
                        throw std::runtime_error("inflate: distance too far back");
                    }
                    const std::size_t from = a_out.size() - dist;
                    for (std::size_t i = 0; i < len; ++i) {
                        a_out.push_back(a_out[from + i]);
                    }
                }
            }
        }

        void Fixed(Reader& a_in, std::vector<std::uint8_t>& a_out)
        {
            static const auto tables = [] {
                std::array<std::uint16_t, 288> lengths{};
                int                            s = 0;
                for (; s < 144; ++s) lengths[s] = 8;
                for (; s < 256; ++s) lengths[s] = 9;
                for (; s < 280; ++s) lengths[s] = 7;
                for (; s < 288; ++s) lengths[s] = 8;
                std::array<std::uint16_t, 30> dl{};
                dl.fill(5);
                return std::pair{ Build(lengths.data(), 288), Build(dl.data(), 30) };
            }();
            Codes(a_in, a_out, tables.first, tables.second);
        }

        void Dynamic(Reader& a_in, std::vector<std::uint8_t>& a_out)
        {
            static constexpr std::uint8_t kOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            const int                     nlen = a_in.Bits(5) + 257;
            const int                     ndist = a_in.Bits(5) + 1;
            const int                     ncode = a_in.Bits(4) + 4;
            if (nlen > 286 || ndist > 30) {
                throw std::runtime_error("inflate: bad code counts");
            }
            std::array<std::uint16_t, 320> lengths{};
            for (int i = 0; i < ncode; ++i) {
                lengths[kOrder[i]] = static_cast<std::uint16_t>(a_in.Bits(3));
            }
            const Huffman lencode = Build(lengths.data(), 19);

            lengths.fill(0);
            int index = 0;
            while (index < nlen + ndist) {
                int sym = Decode(a_in, lencode);
                if (sym < 16) {
                    lengths[index++] = static_cast<std::uint16_t>(sym);
                } else {
                    std::uint16_t len = 0;
                    int           repeat = 0;
                    if (sym == 16) {
                        if (index == 0) {
                            throw std::runtime_error("inflate: repeat with no previous length");
                        }
                        len = lengths[index - 1];
                        repeat = 3 + a_in.Bits(2);
                    } else if (sym == 17) {
                        repeat = 3 + a_in.Bits(3);
                    } else {
                        repeat = 11 + a_in.Bits(7);
                    }
                    if (index + repeat > nlen + ndist) {
                        throw std::runtime_error("inflate: too many lengths");
                    }
                    while (repeat--) {
                        lengths[index++] = len;
                    }
                }
            }
            const Huffman lit = Build(lengths.data(), nlen);
            const Huffman dist = Build(lengths.data() + nlen, ndist);
            Codes(a_in, a_out, lit, dist);
        }
    }

    std::vector<std::uint8_t> ZlibInflate(const std::uint8_t* a_data, std::size_t a_size, std::size_t a_sizeHint)
    {
        if (a_size < 2 || (a_data[0] & 0x0F) != 8 || ((a_data[0] << 8) | a_data[1]) % 31 != 0) {
            throw std::runtime_error("inflate: not a zlib stream");
        }
        Reader                    in(a_data + 2, a_size - 2);
        std::vector<std::uint8_t> out;
        out.reserve(a_sizeHint);
        int last = 0;
        do {
            last = in.Bit();
            const int type = in.Bits(2);
            if (type == 0) {
                in.AlignToByte();
                const unsigned len = in.Byte() | (in.Byte() << 8);
                const unsigned nlen = in.Byte() | (in.Byte() << 8);
                if ((len ^ 0xFFFF) != nlen) {
                    throw std::runtime_error("inflate: stored block length mismatch");
                }
                for (unsigned i = 0; i < len; ++i) {
                    out.push_back(in.Byte());
                }
            } else if (type == 1) {
                Fixed(in, out);
            } else if (type == 2) {
                Dynamic(in, out);
            } else {
                throw std::runtime_error("inflate: bad block type");
            }
        } while (!last);
        return out;
    }

    std::vector<std::uint8_t> ZlibStore(const std::uint8_t* a_data, std::size_t a_size)
    {
        std::vector<std::uint8_t> out{ 0x78, 0x01 };
        std::size_t               pos = 0;
        do {
            const std::size_t len = std::min<std::size_t>(a_size - pos, 0xFFFF);
            const bool        last = pos + len == a_size;
            out.push_back(last ? 1 : 0);
            out.push_back(static_cast<std::uint8_t>(len));
            out.push_back(static_cast<std::uint8_t>(len >> 8));
            out.push_back(static_cast<std::uint8_t>(~len));
            out.push_back(static_cast<std::uint8_t>(~len >> 8));
            out.insert(out.end(), a_data + pos, a_data + pos + len);
            pos += len;
        } while (pos < a_size);

        std::uint32_t a = 1, b = 0;
        for (std::size_t i = 0; i < a_size; ++i) {
            a = (a + a_data[i]) % 65521;
            b = (b + a) % 65521;
        }
        const std::uint32_t adler = (b << 16) | a;
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<std::uint8_t>(adler >> shift));
        }
        return out;
    }
}
