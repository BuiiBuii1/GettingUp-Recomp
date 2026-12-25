#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

namespace host {
// tight rows of blue, green, red, alpha
struct Picture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bgra;
};
bool ReadPng(const std::filesystem::path& path, Picture& out);
bool WritePng(const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* bgra, uint32_t pitch);
// one level of BC1 (kind 1), BC2 (2) or BC3 (3)
Picture DecodeBlocks(int kind, uint32_t width, uint32_t height, const uint8_t* blocks);
}  // namespace host
