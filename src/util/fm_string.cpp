// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "util/string.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

std::wstring colorizeText(const std::wstring &s, std::vector<video::SColor> &colors,
		const video::SColor &initial_color)
{
	std::wstring output;
	colors.clear();
	size_t i = 0;
	video::SColor color = initial_color;
	while (i < s.length()) {
		if (s[i] == L'\v' && i + 7 < s.length()) {
			parseColorString(wide_to_utf8(s.substr(i + 1, 7)), color, true);
			i += 8;
			continue;
		}
		output += s[i];
		colors.push_back(color);

		++i;
	}

	return output;
}

// removes escape sequences
std::wstring sanitizeChatString(const std::wstring &s)
{
	std::wstring output;
	size_t i = 0;
	while (i < s.length()) {
		if (s[i] == L'\v') {
			i += 7;
			continue;
		}
		output += s[i];
		++i;
	}
	return output;
}

bool char_icompare(char c1, char c2)
{
	return (std::tolower(static_cast<unsigned char>(c1)) <
			std::tolower(static_cast<unsigned char>(c2)));
}

bool string_icompare(const std::string &a, const std::string &b)
{
	return std::lexicographical_compare(
			a.begin(), a.end(), b.begin(), b.end(), char_icompare);
}
