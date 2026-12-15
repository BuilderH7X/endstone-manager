#pragma once

#include "companion/Sha256.hpp"

namespace bridge {
inline std::string hexBytes(const std::array<unsigned char, 32> &bytes)
{
    return crypto::toHex(bytes);
}

inline std::string randomHex()
{
    return crypto::randomHex();
}

inline std::string proof(std::string_view key, std::string_view message)
{
    return crypto::hmacSha256Hex(key, message);
}
} // namespace bridge
