#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace bridge::crypto {

inline std::uint32_t rotr32(std::uint32_t x, std::uint32_t n) noexcept
{
    return (x >> n) | (x << (32 - n));
}

inline std::array<unsigned char, 32> sha256(std::string_view input)
{
    constexpr std::array<std::uint32_t, 64> k{
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };

    std::array<std::uint32_t, 8> h{
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };

    std::string padded(input);
    const std::uint64_t bitLen = static_cast<std::uint64_t>(input.size()) * 8ULL;
    padded.push_back(static_cast<char>(0x80));
    while ((padded.size() % 64) != 56)
        padded.push_back('\0');
    for (int shift = 56; shift >= 0; shift -= 8)
        padded.push_back(static_cast<char>((bitLen >> shift) & 0xffU));

    for (std::size_t chunk = 0; chunk < padded.size(); chunk += 64) {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16; ++i) {
            const auto *b = reinterpret_cast<const unsigned char *>(padded.data() + chunk + i * 4);
            w[i] = (std::uint32_t(b[0]) << 24) | (std::uint32_t(b[1]) << 16)
                 | (std::uint32_t(b[2]) << 8) | std::uint32_t(b[3]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto [a, b, c, d, e, f, g, hh] = h;
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = hh + S1 + ch + k[i] + w[i];
            const std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = S0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    std::array<unsigned char, 32> out{};
    for (std::size_t i = 0; i < 8; ++i) {
        out[i * 4 + 0] = static_cast<unsigned char>((h[i] >> 24) & 0xffU);
        out[i * 4 + 1] = static_cast<unsigned char>((h[i] >> 16) & 0xffU);
        out[i * 4 + 2] = static_cast<unsigned char>((h[i] >> 8) & 0xffU);
        out[i * 4 + 3] = static_cast<unsigned char>(h[i] & 0xffU);
    }
    return out;
}

inline std::string toHex(const std::array<unsigned char, 32> &bytes)
{
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const unsigned char byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

inline std::string hmacSha256Hex(std::string_view key, std::string_view message)
{
    if (key.empty()) return {};
    std::array<unsigned char, 64> keyBlock{};
    if (key.size() > 64) {
        const auto hashed = sha256(key);
        std::memcpy(keyBlock.data(), hashed.data(), hashed.size());
    } else {
        std::memcpy(keyBlock.data(), key.data(), key.size());
    }

    std::string inner;
    inner.reserve(64 + message.size());
    for (std::size_t i = 0; i < 64; ++i)
        inner.push_back(static_cast<char>(keyBlock[i] ^ 0x36U));
    inner.append(message);
    const auto innerHash = sha256(inner);

    std::string outer;
    outer.reserve(64 + 32);
    for (std::size_t i = 0; i < 64; ++i)
        outer.push_back(static_cast<char>(keyBlock[i] ^ 0x5cU));
    outer.append(reinterpret_cast<const char *>(innerHash.data()), innerHash.size());
    keyBlock.fill(0);
    return toHex(sha256(outer));
}

inline std::string randomHex()
{
    std::array<unsigned char, 32> bytes{};
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return {};
#else
    const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    std::size_t filled = 0;
    while (filled < bytes.size()) {
        const ssize_t n = ::read(fd, bytes.data() + filled, bytes.size() - filled);
        if (n <= 0) {
            ::close(fd);
            return {};
        }
        filled += static_cast<std::size_t>(n);
    }
    ::close(fd);
#endif
    return toHex(bytes);
}

} // namespace bridge::crypto
