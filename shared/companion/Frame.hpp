#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace bridge {
inline constexpr int version = 1;
inline constexpr int maxProtocolVersion = 2;
inline constexpr bool isSupportedProtocol(int v) { return v == version || v == maxProtocolVersion; }
inline constexpr std::size_t maxMessage = 256 * 1024;
inline constexpr std::size_t maxQueued = 32;
inline constexpr char endpointVar[] = "ENDSTONE_MANAGER_BRIDGE_PIPE";
inline constexpr char secretVar[] = "ENDSTONE_MANAGER_BRIDGE_KEY";
inline constexpr char serverVar[] = "ENDSTONE_MANAGER_BRIDGE_SERVER";
inline constexpr char sessionVar[] = "ENDSTONE_MANAGER_BRIDGE_SESSION";
inline constexpr char intervalVar[] = "ENDSTONE_MANAGER_BRIDGE_INTERVAL";
inline constexpr char worldVar[] = "ENDSTONE_MANAGER_BRIDGE_WORLD";
inline constexpr char locationVar[] = "ENDSTONE_MANAGER_BRIDGE_LOCATION";
inline constexpr char chatVar[] = "ENDSTONE_MANAGER_BRIDGE_CHAT";
inline constexpr char loaderVar[] = "ENDSTONE_MANAGER_BRIDGE_LOADER";
inline constexpr char companionProtocolBuild[] = "1.2.0";

inline std::string frame(std::string_view payload)
{
    if (payload.empty() || payload.size() > maxMessage) return {};
    auto size = static_cast<std::uint32_t>(payload.size());
    std::string result{
        static_cast<char>(size >> 24), static_cast<char>(size >> 16),
        static_cast<char>(size >> 8), static_cast<char>(size)};
    result += payload;
    return result;
}

// The callback runs before the next read. Returning false rejects the stream.
class Decoder {
public:
    template<class Consume>
    bool push(std::string_view bytes, Consume consume)
    {
        while (!bytes.empty()) {
            if (!bodySize_) {
                while (headerBytes_ < 4 && !bytes.empty()) {
                    length_ = (length_ << 8) | static_cast<unsigned char>(bytes.front());
                    ++headerBytes_;
                    bytes.remove_prefix(1);
                }
                if (headerBytes_ != 4) return true;
                if (!length_ || length_ > maxMessage) return false;
                bodySize_ = length_;
                body_.reserve(bodySize_);
            }
            const auto remaining = bodySize_ - body_.size();
            const auto count = bytes.size() < remaining ? bytes.size() : remaining;
            body_.append(bytes.substr(0, count));
            bytes.remove_prefix(count);
            if (body_.size() == bodySize_) {
                if (!consume(std::string_view(body_))) return false;
                body_.clear();
                bodySize_ = headerBytes_ = length_ = 0;
            }
        }
        return true;
    }

private:
    std::string body_;
    std::size_t bodySize_ = 0;
    unsigned headerBytes_ = 0;
    std::uint32_t length_ = 0;
};

inline bool hex(std::string_view value, std::size_t size)
{
    if (value.size() != size) return false;
    for (const char c : value)
        if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return false;
    return true;
}

inline std::string transcript(std::string_view role, std::string_view server, std::string_view session,
                              std::string_view clientNonce, std::string_view serverNonce, int protocolVersion = version)
{
    std::string result(protocolVersion == maxProtocolVersion ? "endstone-manager/v2" : "endstone-manager/v1");
    for (auto field : {role, server, session, clientNonce, serverNonce}) {
        result += '\0';
        result += field;
    }
    return result;
}

inline bool equalProof(std::string_view left, std::string_view right)
{
    if (left.size() != 64 || right.size() != 64) return false;
    unsigned difference = 0;
    for (std::size_t i = 0; i < 64; ++i)
        difference |= static_cast<unsigned char>(left[i]) ^ static_cast<unsigned char>(right[i]);
    return difference == 0;
}
}
