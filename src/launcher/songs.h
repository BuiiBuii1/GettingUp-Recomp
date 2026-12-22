#pragma once
// The player's own songs on the game's iPod. They are converted to the game's music format into the custom folder, which
// the game reads in place of its own files; the game's files stay as they are, so deleting that folder undoes it all.
#include <filesystem>
#include <string>
#include <vector>

namespace songs {

struct Song {
    int number = 0;             // IPOD_SONG_<number> in the game's texts
    const char* file = "";      // in the game's music folder
    std::string title, artist;  // the game's
    bool own = false;           // replaced by the player's
    std::string own_title, own_artist, from;
};

constexpr int kUnlocked = 5;     // on the iPod from the start, the rest are found in the game
constexpr size_t kMaxText = 60;  // bytes of a title or artist

std::vector<Song>& All();
// dir: beside the game; assets: the game's files or a disc image with them
void Load(const std::filesystem::path& dir, const std::filesystem::path& assets);

// on a thread: from takes the song's place, Update tells how it went
void Replace(int number, const std::filesystem::path& from);
void Cancel();
bool Cancelled();  // the last one was
void Stop();  // before the program ends
int Converting();  // the song's number, 0 for none
int Percent();
bool Update(std::string& error);  // each frame; true once when a replacement ends

// each returns what went wrong, empty when nothing did
std::string Rename(int number, const std::string& title, const std::string& artist);
std::string Restore(int number);
std::string RestoreAll();

}  // namespace songs
