#pragma once

// Minimal zlib/DEFLATE decoder (RFC 1950/1951), enough to read compressed (CWS) SWF files
// without depending on zlib. Throws std::runtime_error on malformed input.

#include <cstdint>
#include <vector>

namespace swf
{
    // a_data: zlib stream (2-byte header + deflate data + adler32). a_sizeHint: expected output size.
    std::vector<std::uint8_t> ZlibInflate(const std::uint8_t* a_data, std::size_t a_size, std::size_t a_sizeHint = 0);

    // Valid zlib stream using stored (uncompressed) deflate blocks: any zlib reader accepts it.
    std::vector<std::uint8_t> ZlibStore(const std::uint8_t* a_data, std::size_t a_size);
}
