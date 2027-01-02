// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_identity.h"

#include "util/hashing.h"
#include "util/hex.h"

#include <cstdint>

namespace
{

void append_u64_be(std::string *output, std::size_t size)
{
	const auto value = static_cast<std::uint64_t>(size);
	for (int shift = 56; shift >= 0; shift -= 8)
		output->push_back(static_cast<char>((value >> shift) & 0xff));
}

} // namespace

namespace fm_village_identity
{

std::optional<std::string> template_identity(
		std::string_view base_id, std::string_view canonical)
{
	if (base_id.empty() || base_id.size() > MAX_BASE_ID_BYTES || canonical.empty() ||
			canonical.size() > MAX_CANONICAL_BYTES)
		return std::nullopt;
	for (const unsigned char byte : base_id)
		if (byte > 0x7f)
			return std::nullopt;

	static constexpr char domain[] = "fm_village_identity_v1";
	std::string input;
	input.reserve(sizeof(domain) + 2 * sizeof(std::uint64_t) + base_id.size() +
				  canonical.size());
	input.append(domain, sizeof(domain)); // Include the domain's terminating NUL.
	append_u64_be(&input, base_id.size());
	input.append(base_id);
	append_u64_be(&input, canonical.size());
	input.append(canonical);
	return hex_encode(hashing::sha256(input)).substr(0, 24);
}

} // namespace fm_village_identity
