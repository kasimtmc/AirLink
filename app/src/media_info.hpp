// What a computer's media files say about themselves, for its gallery and music as paired devices
// (and plyGround's apps, through the API) see them: a picture's size, a song's tags, length and cover.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace airlink::media {

struct AudioTags {
    std::string title, artist, album;
    int track = 0;
    int64_t durationMs = 0;
};

// MP3 (ID3v2/v1), FLAC, Ogg Vorbis/Opus and MP4/M4A. False if the file isn't one of them (or
// can't be read); a tag it lacks stays empty. `cover`, if given, gets the embedded picture's bytes.
bool readAudio(const std::string& path, AudioTags& out, std::vector<uint8_t>* cover = nullptr);

// A picture's stored width and height (JPEG, PNG, GIF, WebP, BMP), from its header only.
bool imageSize(const std::string& path, int& width, int& height);

// By its name's extension: mp3, flac, ogg, opus, m4a, aac, wav, wma, …
bool isAudio(const std::string& name);

}  // namespace airlink::media
