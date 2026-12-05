#pragma once
#include "netcoop_item_state.h"
#include <string>
#include <vector>

namespace netcoop_prop_state
{
struct Packet
{
	std::vector<std::uint8_t> bytes;
	std::size_t at = 0;
	void w_u8(std::uint8_t n) { bytes.push_back(n); }
	void w_u16(std::uint16_t n) { w_u8(std::uint8_t(n)); w_u8(std::uint8_t(n >> 8)); }
	void w_u64(std::uint64_t n) { for (unsigned i = 0; i < 8; ++i) w_u8(std::uint8_t(n >> (i * 8))); }
	void r_u8(std::uint8_t& n) { n = bytes[at++]; }
	void r_u16(std::uint16_t& n) { n = std::uint16_t(bytes[at] | (std::uint16_t(bytes[at + 1]) << 8)); at += 2; }
	void r_u64(std::uint64_t& n) { n = 0; for (unsigned i = 0; i < 8; ++i) n |= std::uint64_t(bytes[at++]) << (i * 8); }
	std::uint32_t r_elapsed() const { return std::uint32_t(bytes.size() - at); }
};
inline std::string encode(const netcoop::item_state::State& state)
{
	Packet packet;
	const auto mask = netcoop::item_state::applicable(state);
	packet.w_u16(mask); netcoop::item_state::write(packet, state, mask);
	std::string result;
	for (auto byte : packet.bytes) { result += "0123456789abcdef"[byte >> 4]; result += "0123456789abcdef"[byte & 15]; }
	return result;
}
inline bool decode(const std::string& text, std::uint64_t expected_uid, netcoop::item_state::State& output)
{
	if (!expected_uid || text.size() < 4 || text.size() > 1024 || text.size() % 2) return false;
	Packet packet;
	unsigned value = 0;
	for (std::size_t i = 0; i < text.size(); ++i)
	{
		const char c = text[i];
		const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
		if (digit < 0) return false;
		value = (value << 4) | unsigned(digit);
		if (i % 2) { packet.w_u8(std::uint8_t(value)); value = 0; }
	}
	std::uint16_t mask = 0; packet.r_u16(mask);
	netcoop::item_state::State candidate;
	if (!netcoop::item_state::read(packet, candidate, mask) || packet.r_elapsed() ||
		candidate.uid != expected_uid || mask != netcoop::item_state::applicable(candidate)) return false;
	output = candidate;
	return true;
}
}
