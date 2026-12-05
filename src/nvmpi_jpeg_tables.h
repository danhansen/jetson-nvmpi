#pragma once
#include <array>
#include <cstddef>
#include <vector>

using jpeg_tables = std::array<std::vector<unsigned char>, 12>;
// Save table definitions from baseline, single-scan JPEG headers. When a
// packet crosses decoder instances, supply the tables its scan inherits.
bool jpegPrepareTables(const unsigned char *data, std::size_t size, bool crossing,
                       const jpeg_tables &previous, jpeg_tables &updates,
                       std::vector<unsigned char> &normalized);
