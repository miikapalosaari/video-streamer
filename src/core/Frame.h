#pragma once
#include <vector>
#include <cstdint>

struct Frame {
	std::vector<uint8_t> y;
	std::vector<uint8_t> u;
	std::vector<uint8_t> v;
};
