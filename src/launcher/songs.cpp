#include "songs.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifdef _WIN32
#include <mmreg.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.MediaProperties.h>
#include <winrt/Windows.Media.Transcoding.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.h>
#else
#include <SDL3/SDL_stdinc.h>
#endif

#include <toml++/toml.hpp>

#include "kernel/disc.h"

namespace songs {

namespace {

namespace fs = std::filesystem;

// by IPOD_SONG number, as the front end's resources pair them. 56 to 59 are in its files, but not on the iPod.
constexpr const char* kFiles[] = {
    "SurvivalOfTheFittest", "WelcometoNewRadius", "GettingUp_interview", "Rusiak_twisted", "Dulces_Theme", "SinnerMan",
    "ShookOnes_Inst", "Mike_shinoda", "Bohannon", "SurvivaloftheFittest_inst", "Legends_Theme", "ChinHigh_MegaMix",
    "Survival_MegaMix", "Kasabian_inst", "Del_inst", "GrandWiz", "Liquid_Liquid", "Biggie_MegaMix", "Biggie_inst",
    "VandalSquadLayloMix", "Pack_FM", "Dulces_Theme_inst", "BigMama_MegaMix", "PackFM_ClikClak_inst", "BigMama_edit",
    "Bohannon_inst", "Del_TheFunky", "Bombas_theme", "TooCold", "EricB_Rakim", "Rakim_MegaMix", "Subway_Surfing",
    "GlenB_KingT", "JanesAddiction", "Kasabian", "ShookOnes", "Kasabian_edit", "RJD2_FMV_01", "BlocParty_Helicopter",
    "Pharoah_Monch", "DJ_Vadim", "BoxCutterEmporium", "CCKTurf", "WalkonBy_inst", "Roots_Manuva", "RhymeFest_Wanted",
    "JanesAddiction_Inst", "Bomba_inst", "GettingUp_inst", "StillFreeCrew", "Eddie_Kendriks", "MikeShinoda_inst",
    "VANRTurf", "Biggie_with_Rap", "HelloMyNameisMr9_06"};
// the languages in the Western code page; the others keep the game's titles
constexpr const char* kTexts[] = {"strings.str", "strings_fra.str", "strings_ger.str", "strings_ita.str", "strings_spa.str"};

std::vector<Song> g_songs;
fs::path g_dir, g_assets;

struct Job {
    std::thread thread;
    std::atomic<bool> cancel = false, done = false;
    std::atomic<int> percent = 0;
    int number = 0;
    fs::path from;
    std::string title, artist, error;  // the thread's until done
} g_job;

fs::path Custom() { return g_dir / "custom"; }
fs::path MusicFile(const Song& s) { return Custom() / "music" / (std::string(s.file) + ".wma"); }
fs::path TextFile(const char* name) { return Custom() / "gameinfo" / "strings" / name; }
fs::path ListFile() { return Custom() / "songs.toml"; }

Song* Find(int number) {
    auto it = std::find_if(g_songs.begin(), g_songs.end(), [&](const Song& s) { return s.number == number; });
    return it == g_songs.end() ? nullptr : &*it;
}

#ifdef _WIN32
std::wstring Wide(const std::string& s, UINT page) {
    std::wstring w(size_t(MultiByteToWideChar(page, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(page, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
std::string Narrow(const std::wstring& w, UINT page) {
    std::string s(size_t(WideCharToMultiByte(page, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(page, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}
std::string ToWestern(const std::string& utf8) { return Narrow(Wide(utf8, CP_UTF8), 1252); }
std::string FromWestern(const std::string& s) { return Narrow(Wide(s, 1252), CP_UTF8); }
std::string Utf8(const fs::path& name) { return Narrow(name.wstring(), CP_UTF8); }
#else
// the Western code page's characters from 0x80 to 0x9F; the rest are Unicode's own numbers
constexpr uint32_t kWestern[32] = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                   0x2039, 0x0152, 0x8D,   0x017D, 0x8F,   0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                   0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
std::string ToWestern(const std::string& utf8) {
    std::string out;
    const char* p = utf8.c_str();
    while (uint32_t c = SDL_StepUTF8(&p, nullptr)) {
        const uint32_t* w = std::find(std::begin(kWestern), std::end(kWestern), c);
        if (w != std::end(kWestern)) out += char(0x80 + (w - kWestern));
        else out += c < 0x80 || (c >= 0xA0 && c < 0x100) ? char(c) : '?';
    }
    return out;
}
std::string FromWestern(const std::string& s) {
    std::string out;
    for (char ch : s) {
        uint32_t c = uint8_t(ch);
        char utf8[4];
        out.append(utf8, SDL_UCS4ToUTF8(c >= 0x80 && c < 0xA0 ? kWestern[c - 0x80] : c, utf8));
    }
    return out;
}
std::string Utf8(const fs::path& name) { return name.string(); }
#endif

// one line, no bracket that the game would take for the next text's name, whole characters within kMaxText
std::string Clean(std::string s) {
    for (char& c : s) {
        if (uint8_t(c) < 0x20) c = ' ';
        if (c == '[') c = '(';
        if (c == ']') c = ')';
    }
    size_t a = s.find_first_not_of(' ');
    if (a == std::string::npos) return {};
    s = s.substr(a, s.find_last_not_of(' ') - a + 1);
    if (s.size() > kMaxText) {
        size_t end = kMaxText;
        while (end && (uint8_t(s[end]) & 0xC0) == 0x80) end--;
        s.resize(end);
    }
    return s;
}

// name in the assets folder, whatever the case of its letters there
fs::path Existing(const std::string& name) {
    fs::path whole = g_assets / name;
#ifndef _WIN32
    std::error_code ec;
    if (fs::exists(whole, ec)) return whole;
    whole = g_assets;
    for (const fs::path& part : fs::path(name)) {
        fs::path next = whole / part;
        for (auto& e : fs::directory_iterator(whole, ec))
            if (!strcasecmp(e.path().filename().c_str(), part.c_str())) next = e.path();
        whole = next;
    }
#endif
    return whole;
}

// a text file of the game's own, from its folder or its disc image
bool ReadOriginal(const std::string& name, std::string& out) {
    std::ifstream f(Existing(name), std::ios::binary);
    if (f) {
        out.assign(std::istreambuf_iterator<char>(f), {});
        return true;
    }
    std::error_code ec;
    std::string path = name;
    std::replace(path.begin(), path.end(), '/', '\\');
    for (auto& e : fs::directory_iterator(g_assets, ec)) {
        if (_wcsicmp(e.path().extension().c_str(), L".iso")) continue;
        kernel::Disc disc;
        std::string why;
        std::vector<uint8_t> data;
        if (!disc.Open(e.path(), why) || !disc.Load(path, data)) continue;
        out.assign(data.begin(), data.end());
        return true;
    }
    return false;
}

// where the text named key stands, false when the file has none
bool Locate(const std::string& all, const std::string& key, size_t& begin, size_t& end) {
    std::string tag = "[" + key + "]";
    size_t at = all.find(tag);
    if (at == std::string::npos) return false;
    begin = at + tag.size();
    end = std::min(all.find_first_of("\r\n", begin), all.size());
    return true;
}

// under another name until it is whole
bool WriteWhole(const fs::path& to, const std::string& data) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::path tmp = to;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary);
        f.write(data.data(), std::streamsize(data.size()));
        if (!f.flush()) return false;
    }
    if (MoveFileExW(tmp.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    fs::remove(tmp, ec);
    return false;
}

bool Remove(const fs::path& path) {
    std::error_code ec;
    fs::remove(path, ec);
    return !fs::exists(path, ec);
}

constexpr char kCannotWrite[] = "The change could not be written. Close the game if it is running, and check that this folder is writable.";

// the list and the game's texts with the player's titles in them
std::string WriteLists() {
    toml::array list;
    for (const Song& s : g_songs)
        if (s.own) list.push_back(toml::table{{"number", s.number}, {"title", s.own_title}, {"artist", s.own_artist}, {"from", s.from}});
    if (list.empty()) {
        bool gone = Remove(ListFile());
        for (const char* name : kTexts) gone &= Remove(TextFile(name));
        std::error_code ec;  // the folders go when nothing else is in them
        for (const char* dir : {"gameinfo/strings", "gameinfo", "music", ""}) fs::remove(Custom() / dir, ec);
        return gone ? "" : kCannotWrite;
    }
    for (const char* name : kTexts) {
        std::string text;
        if (!ReadOriginal(std::string("gameinfo/strings/") + name, text)) continue;
        for (const Song& s : g_songs) {
            if (!s.own) continue;
            auto put = [&](const char* kind, const std::string& own) {
                size_t begin, end;
                if (Locate(text, kind + std::to_string(s.number), begin, end))
                    text.replace(begin, end - begin, ToWestern(own));
            };
            put("IPOD_SONG_", s.own_title);
            put("IPOD_ARTIST_", s.own_artist);
        }
        if (!WriteWhole(TextFile(name), text)) return kCannotWrite;
    }
    std::stringstream out;
    out << toml::table{{"song", std::move(list)}} << "\n";
    return WriteWhole(ListFile(), out.str()) ? "" : kCannotWrite;
}

// WMA 9 Standard, 44.1 kHz, stereo, 128 kbit/s in its blocks: all of the game's music, and all that its player takes
bool IsGameMusic(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    std::string head(8192, 0);
    f.read(head.data(), std::streamsize(head.size()));
    head.resize(size_t(f.gcount()));
    static const char kAsf[] = "\x30\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C";
    static const char kStream[] = "\x91\x07\xDC\xB7\xB7\xA9\xCF\x11\x8E\xE6\x00\xC0\x0C\x20\x53\x65";
    size_t at = head.find(std::string(kStream, 16));
    if (head.compare(0, 16, std::string(kAsf, 16)) || at == std::string::npos || at + 94 > head.size()) return false;
    if (head.find(std::string(kStream, 16), at + 1) != std::string::npos) return false;  // a second stream
    struct {
        uint16_t tag, channels;
        uint32_t rate, bytes;
        uint16_t block, bits;
    } w;  // WAVEFORMATEX
    static_assert(sizeof w == 16);
    std::memcpy(&w, head.data() + at + 78, 16);
    return w.tag == 0x161 && w.channels == 2 && w.rate == 44100 && w.bytes == 16002 && w.block == 5945;
}

#ifdef _WIN32
// none of Windows' own media interfaces are used there
bool OnWine() { return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr; }

std::string Convert(const fs::path& from, const fs::path& to) {
    using namespace winrt::Windows::Media;
    using namespace winrt::Windows::Storage;
    using winrt::Windows::Foundation::AsyncStatus;
    if (IsGameMusic(from)) {  // nothing is lost to a second conversion
        std::error_code ec;
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        return ec ? kCannotWrite : "";
    }
    if (OnWine())
        return "Music cannot be converted on Linux. Do it with this launcher on a Windows PC and copy its custom folder here.";
    try {
        StorageFile in = StorageFile::GetFileFromPathAsync(from.c_str()).get();
        StorageFolder folder = StorageFolder::GetFolderFromPathAsync(to.parent_path().c_str()).get();
        StorageFile out = folder.CreateFileAsync(to.filename().c_str(), CreationCollisionOption::ReplaceExisting).get();
        auto profile = MediaProperties::MediaEncodingProfile::CreateWma(MediaProperties::AudioEncodingQuality::High);
        auto audio = MediaProperties::AudioEncodingProperties::CreateWma(44100, 2, 128000);
        audio.Subtype(L"WMA8");  // Windows would write WMA Professional
        profile.Audio(audio);
        auto ready = Transcoding::MediaTranscoder().PrepareFileTranscodeAsync(in, out, profile).get();
        if (!ready.CanTranscode()) return "Windows cannot read this file as music. Try an MP3, FLAC, WAV, M4A or WMA file.";
        auto run = ready.TranscodeAsync();
        run.Progress([](auto&&, double p) { g_job.percent = std::clamp(int(p), 0, 99); });
        while (run.Status() == AsyncStatus::Started) {
            if (g_job.cancel) run.Cancel();
            Sleep(30);
        }
        if (run.Status() == AsyncStatus::Canceled || g_job.cancel) return "Nothing was changed.";
        run.GetResults();  // throws what went wrong
    } catch (const winrt::hresult_error& e) {
        if (g_job.cancel) return "Nothing was changed.";
        char code[96];
        std::snprintf(code, sizeof code, "This song could not be converted (error %08X). Try another file.", unsigned(e.code()));
        return code;
    }
    return IsGameMusic(to) ? "" : "This song could not be converted to the game's format. Try another file.";
}

void ReadTags(const fs::path& from, std::string& title, std::string& artist) {
    if (!OnWine()) try {
        auto tags = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(from.c_str()).get().Properties().GetMusicPropertiesAsync().get();
        title = Clean(winrt::to_string(tags.Title()));
        artist = Clean(winrt::to_string(tags.Artist()));
    } catch (const winrt::hresult_error&) {
    }
    if (title.empty()) title = Clean(Utf8(from.stem()));
}
#else
std::string Convert(const fs::path& from, const fs::path& to) {
    if (IsGameMusic(from)) {  // nothing is lost to a second conversion
        std::error_code ec;
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        return ec ? kCannotWrite : "";
    }
    return "Music cannot be converted on Linux yet. Do it with this launcher on a Windows PC and copy its custom folder here, or choose a "
           "WMA file that is already in the game's format.";
}

void ReadTags(const fs::path& from, std::string& title, std::string&) { title = Clean(Utf8(from.stem())); }
#endif

void StopThread() {
    if (g_job.thread.joinable()) g_job.thread.join();
}

fs::path Working() { return Custom() / "converting.wma"; }

}  // namespace

std::vector<Song>& All() { return g_songs; }

void Load(const fs::path& dir, const fs::path& assets) {
    g_dir = dir;
    g_assets = assets;
    g_songs.clear();
    std::string text;
    ReadOriginal(std::string("gameinfo/strings/") + kTexts[0], text);
    std::error_code ec;
    for (size_t i = 0; i < std::size(kFiles); i++) {
        Song s;
        s.number = int(i) + 1;
        s.file = kFiles[i];
        size_t begin, end;
        if (Locate(text, "IPOD_SONG_" + std::to_string(s.number), begin, end))
            s.title = FromWestern(text.substr(begin, end - begin));
        if (Locate(text, "IPOD_ARTIST_" + std::to_string(s.number), begin, end))
            s.artist = FromWestern(text.substr(begin, end - begin));
        if (s.title.empty()) s.title = s.file;
        s.own = fs::is_regular_file(MusicFile(s), ec);
        s.own_title = s.title;
        s.own_artist = s.artist;
        g_songs.push_back(std::move(s));
    }
    try {
        std::ifstream f(ListFile());
        toml::table t = toml::parse(f);
        if (const toml::array* list = t["song"].as_array()) {
            for (const toml::node& node : *list) {
                const toml::table* row = node.as_table();
                Song* s = row ? Find((*row)["number"].value_or(0)) : nullptr;
                if (!s || !s->own) continue;
                s->own_title = Clean((*row)["title"].value_or(s->title));
                s->own_artist = Clean((*row)["artist"].value_or(std::string()));
                s->from = (*row)["from"].value_or(std::string());
            }
        }
    } catch (const toml::parse_error&) {  // the songs still play, under the game's titles
    }
}

void Replace(int number, const fs::path& from) {
    if (g_job.number || !Find(number)) return;
    StopThread();
    g_job.number = number;
    g_job.from = from;
    g_job.percent = 0;
    g_job.cancel = g_job.done = false;
    g_job.thread = std::thread([] {
#ifdef _WIN32
        if (!OnWine()) winrt::init_apartment();
#endif
        std::error_code ec;
        fs::path source = fs::absolute(g_job.from, ec).make_preferred();
        fs::create_directories(Custom() / "music", ec);
        g_job.error = ec ? kCannotWrite : Convert(source, Working());
        if (g_job.error.empty()) ReadTags(source, g_job.title, g_job.artist);
        g_job.done = true;
    });
}

void Cancel() { g_job.cancel = true; }
void Stop() {
    if (!g_job.number) return;
    Cancel();
    std::string error;
    while (!Update(error)) Sleep(10);
}
bool Cancelled() { return g_job.cancel && !g_job.error.empty(); }
int Converting() { return g_job.number; }
int Percent() { return g_job.percent; }

bool Update(std::string& error) {
    if (!g_job.done) return false;
    StopThread();
    g_job.done = false;
    Song* s = Find(g_job.number);
    g_job.number = 0;
    error = g_job.error;
    if (error.empty() && s) {
        if (MoveFileExW(Working().c_str(), MusicFile(*s).c_str(), MOVEFILE_REPLACE_EXISTING)) {
            s->own = true;
            s->own_title = g_job.title;
            s->own_artist = g_job.artist;
            s->from = Utf8(g_job.from.filename());
            error = WriteLists();
        } else {
            error = kCannotWrite;
        }
    }
    Remove(Working());
    if (std::none_of(g_songs.begin(), g_songs.end(), [](const Song& q) { return q.own; })) WriteLists();
    return true;
}

std::string Rename(int number, const std::string& title, const std::string& artist) {
    Song* s = Find(number);
    if (!s || !s->own) return {};
    std::string name = Clean(title);
    s->own_title = name.empty() ? s->title : name;
    s->own_artist = Clean(artist);
    return WriteLists();
}

std::string Restore(int number) {
    Song* s = Find(number);
    if (!s || !s->own) return {};
    if (!Remove(MusicFile(*s))) return kCannotWrite;
    s->own = false;
    s->own_title = s->title;
    s->own_artist = s->artist;
    s->from.clear();
    return WriteLists();
}

std::string RestoreAll() {
    std::string error;
    for (Song& s : g_songs)
        if (s.own && !Remove(MusicFile(s))) error = kCannotWrite;
    for (Song& s : g_songs) {
        std::error_code ec;
        s.own = fs::is_regular_file(MusicFile(s), ec);
        if (s.own) continue;
        s.own_title = s.title;
        s.own_artist = s.artist;
        s.from.clear();
    }
    std::string lists = WriteLists();
    return error.empty() ? lists : error;
}

}  // namespace songs
