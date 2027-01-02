// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace fm_village_identity
{

inline constexpr std::size_t MAX_BASE_ID_BYTES = 64;
inline constexpr std::size_t MAX_CANONICAL_BYTES = 131072;

// Returns 96 bits of a domain-separated SHA-256 as 24 hexadecimal bytes.
// The Lua adapter bounds the family prefix to stay within 64 identifier bytes.
// The base ID is ASCII-only; canonical data may contain arbitrary bytes.
// Invalid, empty, or oversized input returns nullopt.
std::optional<std::string> template_identity(
		std::string_view base_id, std::string_view canonical);

} // namespace fm_village_identity
