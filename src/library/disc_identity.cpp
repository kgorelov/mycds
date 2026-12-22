#include "library/disc_identity.hpp"

#include "library/library_error.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>

namespace mycds::library {

namespace {

constexpr std::uint32_t rotr32(std::uint32_t x, unsigned int n) noexcept {
    return (x >> n) | (x << (32U - n));
}

constexpr std::uint32_t rotl32(std::uint32_t x, unsigned int n) noexcept {
    return (x << n) | (x >> (32U - n));
}

constexpr std::uint32_t load_be32(const std::uint8_t* p) noexcept {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

constexpr void store_be32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>((v >> 24) & 0xFFU);
    p[1] = static_cast<std::uint8_t>((v >> 16) & 0xFFU);
    p[2] = static_cast<std::uint8_t>((v >> 8) & 0xFFU);
    p[3] = static_cast<std::uint8_t>(v & 0xFFU);
}

constexpr void store_be64(std::uint8_t* p, std::uint64_t v) noexcept {
    for (int i = 7; i >= 0; --i) {
        p[i] = static_cast<std::uint8_t>(v & 0xFFU);
        v >>= 8;
    }
}

std::string bytes_to_hex(std::span<const std::uint8_t> bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2U);
    for (const std::uint8_t b : bytes) {
        out.push_back(kHex[(b >> 4) & 0x0FU]);
        out.push_back(kHex[b & 0x0FU]);
    }
    return out;
}

int hex_digit_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool parse_uuid_bytes(std::string_view uuid, std::array<std::uint8_t, 16>& out) noexcept {
    if (uuid.size() != 36U) {
        return false;
    }
    std::size_t byte_idx = 0;
    for (std::size_t i = 0; i < uuid.size();) {
        if (i == 8U || i == 13U || i == 18U || i == 23U) {
            if (uuid[i] != '-') {
                return false;
            }
            ++i;
            continue;
        }
        const int hi = hex_digit_value(uuid[i]);
        const int lo = hex_digit_value(uuid[i + 1U]);
        if (hi < 0 || lo < 0 || byte_idx >= 16U) {
            return false;
        }
        out[byte_idx++] = static_cast<std::uint8_t>((hi << 4) | lo);
        i += 2U;
    }
    return byte_idx == 16U;
}

std::string format_uuid_bytes(const std::array<std::uint8_t, 16>& b) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(36U);
    for (std::size_t i = 0; i < 16U; ++i) {
        if (i == 4U || i == 6U || i == 8U || i == 10U) {
            out.push_back('-');
        }
        out.push_back(kHex[(b[i] >> 4) & 0x0FU]);
        out.push_back(kHex[b[i] & 0x0FU]);
    }
    return out;
}

// Self-contained FIPS 180-4 SHA-1 (used strictly for RFC 4122/9562 UUIDv5).
std::array<std::uint8_t, 20> sha1_bytes(std::span<const std::uint8_t> data) noexcept {
    std::uint32_t h0 = 0x67452301U;
    std::uint32_t h1 = 0xEFCDAB89U;
    std::uint32_t h2 = 0x98BADCFEU;
    std::uint32_t h3 = 0x10325476U;
    std::uint32_t h4 = 0xC3D2E1F0U;

    const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8ULL;
    auto process_block = [&](const std::uint8_t block[64]) noexcept {
        std::uint32_t w[80]{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = load_be32(block + i * 4U);
        }
        for (std::size_t i = 16; i < 80; ++i) {
            w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        std::uint32_t a = h0;
        std::uint32_t b = h1;
        std::uint32_t c = h2;
        std::uint32_t d = h3;
        std::uint32_t e = h4;
        for (std::size_t i = 0; i < 80; ++i) {
            std::uint32_t f = 0;
            std::uint32_t k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5A827999U;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1U;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCU;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6U;
            }
            const std::uint32_t temp = rotl32(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl32(b, 30);
            b = a;
            a = temp;
        }
        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
        h4 += e;
    };

    std::size_t offset = 0;
    while (data.size() - offset >= 64U) {
        process_block(data.data() + offset);
        offset += 64U;
    }

    std::uint8_t tail[128]{};
    const std::size_t rem = data.size() - offset;
    if (rem > 0) {
        std::memcpy(tail, data.data() + offset, rem);
    }
    tail[rem] = 0x80U;
    const std::size_t padded_len = (rem < 56U) ? 64U : 128U;
    store_be64(tail + padded_len - 8U, bit_len);
    process_block(tail);
    if (padded_len == 128U) {
        process_block(tail + 64U);
    }

    std::array<std::uint8_t, 20> out{};
    store_be32(out.data() + 0U, h0);
    store_be32(out.data() + 4U, h1);
    store_be32(out.data() + 8U, h2);
    store_be32(out.data() + 12U, h3);
    store_be32(out.data() + 16U, h4);
    return out;
}

std::uint32_t lowercase_codepoint(std::uint32_t cp) noexcept {
    if (cp >= 'A' && cp <= 'Z') {
        return cp + ('a' - 'A');
    }
    if ((cp >= 0x00C0U && cp <= 0x00D6U) || (cp >= 0x00D8U && cp <= 0x00DEU)) {
        return cp + 0x20U;
    }
    if ((cp >= 0x0100U && cp <= 0x012EU) ||
        (cp >= 0x0132U && cp <= 0x0136U) ||
        (cp >= 0x014AU && cp <= 0x0176U)) {
        return (cp % 2U == 0U) ? (cp + 1U) : cp;
    }
    if ((cp >= 0x0139U && cp <= 0x0147U) ||
        (cp >= 0x0179U && cp <= 0x017DU)) {
        return (cp % 2U == 1U) ? (cp + 1U) : cp;
    }
    if (cp == 0x0178U) {
        return 0x00FFU;
    }
    if (cp >= 0x0391U && cp <= 0x03ABU && cp != 0x03A2U) {
        return cp + 0x20U;
    }
    if (cp >= 0x0400U && cp <= 0x040FU) {
        return cp + 0x50U;
    }
    if (cp >= 0x0410U && cp <= 0x042FU) {
        return cp + 0x20U;
    }
    if ((cp >= 0x0460U && cp <= 0x0480U) ||
        (cp >= 0x048AU && cp <= 0x04BEU) ||
        (cp >= 0x04D0U && cp <= 0x04FEU)) {
        return (cp % 2U == 0U) ? (cp + 1U) : cp;
    }
    if (cp >= 0x04C1U && cp <= 0x04CDU) {
        return (cp % 2U == 1U) ? (cp + 1U) : cp;
    }
    return cp;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7FU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | ((cp >> 6) & 0x1FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | ((cp >> 12) & 0x0FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | ((cp >> 18) & 0x07U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

const char* track_type_token(mycds::TrackType type) noexcept {
    switch (type) {
        case mycds::TrackType::Audio: return "audio";
        case mycds::TrackType::Data: return "data";
        case mycds::TrackType::Unknown: return "unknown";
    }
    return "unknown";
}

} // namespace

std::array<std::uint8_t, 32> sha256_bytes(std::span<const std::byte> data) noexcept {
    static constexpr std::array<std::uint32_t, 64> k = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };

    std::array<std::uint32_t, 8> h = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };

    auto process_block = [&](const std::uint8_t block[64]) noexcept {
        std::uint32_t w[64]{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = load_be32(block + i * 4U);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        std::uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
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
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    };

    const auto* raw = reinterpret_cast<const std::uint8_t*>(data.data());
    const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8ULL;

    std::size_t offset = 0;
    while (data.size() - offset >= 64U) {
        process_block(raw + offset);
        offset += 64U;
    }

    std::uint8_t tail[128]{};
    const std::size_t rem = data.size() - offset;
    if (rem > 0) {
        std::memcpy(tail, raw + offset, rem);
    }
    tail[rem] = 0x80U;
    const std::size_t padded_len = (rem < 56U) ? 64U : 128U;
    store_be64(tail + padded_len - 8U, bit_len);
    process_block(tail);
    if (padded_len == 128U) {
        process_block(tail + 64U);
    }

    std::array<std::uint8_t, 32> digest{};
    for (std::size_t i = 0; i < 8; ++i) {
        store_be32(digest.data() + i * 4U, h[i]);
    }
    return digest;
}

std::string sha256_hex(std::span<const std::byte> data) {
    const auto digest = sha256_bytes(data);
    return bytes_to_hex(digest);
}

std::string sha256_hex(std::string_view text) {
    return sha256_hex(std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(text.data()),
        text.size()));
}

bool is_valid_uuid(std::string_view value) noexcept {
    std::array<std::uint8_t, 16> tmp{};
    return parse_uuid_bytes(value, tmp);
}

std::string uuid_v5(std::string_view namespace_uuid, std::string_view name) {
    std::array<std::uint8_t, 16> ns_bytes{};
    if (!parse_uuid_bytes(namespace_uuid, ns_bytes)) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Invalid UUID namespace: " + std::string(namespace_uuid));
    }

    std::vector<std::uint8_t> buffer;
    buffer.reserve(ns_bytes.size() + name.size());
    buffer.insert(buffer.end(), ns_bytes.begin(), ns_bytes.end());
    const auto* name_bytes = reinterpret_cast<const std::uint8_t*>(name.data());
    buffer.insert(buffer.end(), name_bytes, name_bytes + name.size());

    const auto hash = sha1_bytes(buffer);
    std::array<std::uint8_t, 16> uuid_bytes{};
    std::memcpy(uuid_bytes.data(), hash.data(), 16U);

    // Set version = 5 (0101xxxx) and RFC 4122/9562 variant (10xxxxxx).
    uuid_bytes[6] = static_cast<std::uint8_t>((uuid_bytes[6] & 0x0FU) | 0x50U);
    uuid_bytes[8] = static_cast<std::uint8_t>((uuid_bytes[8] & 0x3FU) | 0x80U);
    return format_uuid_bytes(uuid_bytes);
}

std::string normalize_edition(std::string_view edition) {
    std::string folded;
    folded.reserve(edition.size());

    bool pending_space = false;
    std::size_t i = 0;
    while (i < edition.size()) {
        const auto b0 = static_cast<unsigned char>(edition[i]);
        if (b0 <= 0x7FU) {
            if (std::isspace(b0) != 0) {
                if (!folded.empty()) {
                    pending_space = true;
                }
                ++i;
                continue;
            }
            if (pending_space) {
                folded.push_back(' ');
                pending_space = false;
            }
            folded.push_back(static_cast<char>(lowercase_codepoint(b0)));
            ++i;
            continue;
        }

        if (pending_space) {
            folded.push_back(' ');
            pending_space = false;
        }

        std::uint32_t cp = 0;
        std::size_t seq_len = 1;
        if ((b0 & 0xE0U) == 0xC0U && i + 1U < edition.size()) {
            const auto b1 = static_cast<unsigned char>(edition[i + 1U]);
            if ((b1 & 0xC0U) == 0x80U) {
                cp = ((b0 & 0x1FU) << 6) | (b1 & 0x3FU);
                seq_len = 2;
            }
        } else if ((b0 & 0xF0U) == 0xE0U && i + 2U < edition.size()) {
            const auto b1 = static_cast<unsigned char>(edition[i + 1U]);
            const auto b2 = static_cast<unsigned char>(edition[i + 2U]);
            if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
                cp = ((b0 & 0x0FU) << 12) | ((b1 & 0x3FU) << 6) | (b2 & 0x3FU);
                seq_len = 3;
            }
        } else if ((b0 & 0xF8U) == 0xF0U && i + 3U < edition.size()) {
            const auto b1 = static_cast<unsigned char>(edition[i + 1U]);
            const auto b2 = static_cast<unsigned char>(edition[i + 2U]);
            const auto b3 = static_cast<unsigned char>(edition[i + 3U]);
            if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
                cp = ((b0 & 0x07U) << 18) | ((b1 & 0x3FU) << 12) |
                     ((b2 & 0x3FU) << 6) | (b3 & 0x3FU);
                seq_len = 4;
            }
        }

        if (seq_len > 1U) {
            // Trim/collapse UTF-8 non-breaking space (U+00A0).
            if (cp == 0x00A0U) {
                if (!folded.empty()) {
                    pending_space = true;
                }
            } else {
                append_utf8(folded, lowercase_codepoint(cp));
            }
            i += seq_len;
        } else {
            folded.push_back(static_cast<char>(b0));
            ++i;
        }
    }
    return folded;
}

std::string compute_toc_signature(
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks) {
    if (tracks.empty()) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Cannot compute TOC signature for a disc with zero tracks");
    }

    std::vector<const mycds::TrackInfo*> ordered;
    ordered.reserve(tracks.size());
    for (const auto& trk : tracks) {
        ordered.push_back(&trk);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const mycds::TrackInfo* a, const mycds::TrackInfo* b) {
                  return a->number < b->number;
              });

    std::ostringstream oss;
    oss << "mycds-toc-v1:"
        << disc_info.firstTrack << ':'
        << disc_info.lastTrack << ':'
        << disc_info.endLba;
    for (const auto* trk : ordered) {
        oss << ':' << trk->number
            << ',' << track_type_token(trk->type)
            << ',' << trk->index01Lba;
    }
    return sha256_hex(oss.str());
}

std::string compute_metadata_only_toc_signature(
    const std::vector<mycds::TrackInfo>& tracks,
    const mycds::DiscMetadata& disc_metadata,
    const std::vector<mycds::TrackMetadata>& track_metadata) {
    std::vector<const mycds::TrackInfo*> ordered_tracks;
    ordered_tracks.reserve(tracks.size());
    for (const auto& trk : tracks) {
        ordered_tracks.push_back(&trk);
    }
    std::sort(ordered_tracks.begin(), ordered_tracks.end(),
              [](const mycds::TrackInfo* a, const mycds::TrackInfo* b) {
                  return a->number < b->number;
              });

    auto find_title = [&](int number) -> std::string_view {
        for (const auto& tm : track_metadata) {
            if (tm.trackNumber == number) {
                return tm.title;
            }
        }
        return {};
    };

    std::ostringstream oss;
    oss << "mycds-meta-toc-v1:"
        << normalize_edition(disc_metadata.performer) << '\0'
        << normalize_edition(disc_metadata.title);
    for (const auto* trk : ordered_tracks) {
        const std::int64_t duration_sectors =
            (trk->endLba > trk->index01Lba) ? (trk->endLba - trk->index01Lba) : 0;
        oss << '|' << trk->number
            << ',' << duration_sectors
            << ',' << normalize_edition(find_title(trk->number));
    }
    return sha256_hex(oss.str());
}

std::string compute_toc_signature(
    DiscKind kind,
    const mycds::DiscInfo& disc_info,
    const std::vector<mycds::TrackInfo>& tracks,
    const mycds::DiscMetadata& disc_metadata,
    const std::vector<mycds::TrackMetadata>& track_metadata) {
    if (kind == DiscKind::MetadataOnly) {
        return compute_metadata_only_toc_signature(tracks, disc_metadata, track_metadata);
    }
    return compute_toc_signature(disc_info, tracks);
}

std::string compute_disc_uid(
    std::string_view toc_signature,
    std::string_view edition) {
    if (toc_signature.empty()) {
        throw LibraryError(
            LibraryErrorKind::InvalidArgument,
            "Cannot compute DiscUid from empty tocSignature");
    }
    std::string name;
    const std::string norm_edition = normalize_edition(edition);
    name.reserve(toc_signature.size() + 1U + norm_edition.size());
    name.append(toc_signature);
    name.push_back('\0');
    name.append(norm_edition);
    return uuid_v5(kMyCdsDiscNamespace, name);
}

std::string compute_disc_uid(const DiscCreateParams& params) {
    const std::string toc_sig = compute_toc_signature(
        params.kind,
        params.discInfo,
        params.tracks,
        params.metadata.discMetadata,
        params.metadata.trackMetadata);
    return compute_disc_uid(toc_sig, params.metadata.edition);
}

} // namespace mycds::library
