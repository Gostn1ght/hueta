#pragma once
#include <cstdint>
#include <limits>
#include <string>

// CSE_ALifeObject already serializes custom data in STATE_Write/STATE_Read.
// Keep its existing logic/configuration bytes and add one private INI section.
namespace netcoop_item_identity
{
inline std::string trim(const std::string& value)
{
	const auto first = value.find_first_not_of(" \t\r");
	return first == std::string::npos ? std::string() : value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}
struct Location
{
	unsigned sections = 0, keys = 0;
	std::size_t section_end = 0, key_start = 0, key_size = 0;
	std::string value;
};
inline Location locate(const std::string& text)
{
	Location found;
	bool active = false;
	for (std::size_t at = 0; at < text.size();)
	{
		const auto end = text.find('\n', at);
		const auto stop = end == std::string::npos ? text.size() : end;
		const auto line = trim(text.substr(at, stop - at));
		if (!line.empty() && line.front() == '[')
		{
			if (active) found.section_end = at;
			active = line == "[lz_netcoop_item_identity]";
			if (active) { ++found.sections; found.section_end = text.size(); }
		}
		else if (active)
		{
			const auto equal = line.find('=');
			if (equal != std::string::npos && trim(line.substr(0, equal)) == "uid")
			{
				++found.keys; found.key_start = at; found.key_size = stop - at;
				found.value = trim(line.substr(equal + 1));
			}
		}
		if (end == std::string::npos) break;
		at = end + 1;
	}
	return found;
}
inline std::uint64_t read(const std::string& text)
{
	const auto found = locate(text);
	if (found.sections != 1 || found.keys != 1 || found.value.empty()) return 0;
	std::uint64_t result = 0;
	for (char c : found.value)
	{
		if (c < '0' || c > '9' || result > ((std::numeric_limits<std::uint64_t>::max)() - unsigned(c - '0')) / 10) return 0;
		result = result * 10 + unsigned(c - '0');
	}
	return result;
}
inline bool store(std::string& text, std::uint64_t uid, std::size_t maximum)
{
	if (!uid) return false;
	const auto found = locate(text);
	if (found.sections > 1 || found.keys > 1) return false;
	std::string candidate = text;
	const auto line = std::string("uid = ") + std::to_string(uid);
	if (!found.sections)
	{
		if (!candidate.empty() && candidate.back() != '\n') candidate += '\n';
		candidate += "[lz_netcoop_item_identity]\n" + line + "\n";
	}
	else if (found.keys) candidate.replace(found.key_start, found.key_size, line);
	else candidate.insert(found.section_end, "\n" + line + "\n");
	if (candidate.size() > maximum || read(candidate) != uid) return false;
	text.swap(candidate);
	return true;
}
}
