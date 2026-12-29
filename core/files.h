// Finding disc and tape images inside links and ZIP archives.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// "ssd", "uef" and so on for a file name this emulator can load, or "zip"; otherwise empty.
std::string imageType(const std::string &name);

// If a web link leads to an image, the address of that image: either the link itself, or one
// passed to an online emulator, as in play.html?disc=https://site/game.ssd. May be relative.
std::string imageInLink(const std::string &url, bool lookInQuery);

// Archives mark games that start in an unusual way: "_RUN" for tapes that begin with machine code,
// "-E00" for discs needing more memory than a Model B with a disc drive has free. The mark may be
// only on the ZIP file, so this copies it to the name of the image inside.
std::string keepMarks(const std::string &image, const std::string &zip);
bool hasMark(const std::string &name, const char *mark);

struct NamedFile { std::string name; std::vector<uint8_t> data; };
// The disc and tape images in a ZIP file, in name order. Folder names are dropped.
// Returns only one kind: discs for a BBC if there are any, or for an Electron a tape or ADFS disc.
std::vector<NamedFile> imagesInZip(const std::vector<uint8_t> &zip, bool electron = false);
