#pragma once
#include <filesystem>

namespace key_prompts {

// a picture of its key for each of the game's button pictures, made again when a key changed; the folder, empty when
// nothing can be written
std::filesystem::path Make();

}  // namespace key_prompts
