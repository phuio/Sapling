#include "files.h"
#include <algorithm>
#include <cstdlib>
#include <zlib.h>

std::string imageType(const std::string &name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return "";
    // It must be the name of a file: not just an extension, as in list.php?filter=.zip, or *.zip.
    size_t base = name.find_last_of('/');
    std::string stem = name.substr(base == std::string::npos ? 0 : base + 1);
    if (stem[0] == '.' || stem.find('*') != std::string::npos) return "";
    std::string e = name.substr(dot + 1);
    for (auto &c : e) c = tolower((unsigned char)c);
    for (const char *t : {"ssd", "dsd", "adf", "ads", "adm", "adl", "uef", "zip"}) if (e == t) return e;
    return "";
}

bool hasMark(const std::string &name, const char *mark) {
    std::string n = name.substr(name.find_last_of('/') + 1);
    for (auto &c : n) c = toupper((unsigned char)c);
    size_t at = n.find(mark);
    // A whole word: _RUN, but not _RUNNER.
    return at != std::string::npos && !isalnum((unsigned char)n.c_str()[at + std::char_traits<char>::length(mark)]);
}

std::string keepMarks(const std::string &image, const std::string &zip) {
    std::string out = image;
    for (const char *m : {"_RUN", "-E00"})
        if (hasMark(zip, m) && !hasMark(image, m)) out.insert(out.find_last_of('.'), m);
    return out;
}

static std::string decode(const std::string &s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += char(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else o += s[i] == '+' ? ' ' : s[i];
    }
    return o;
}

std::string imageInLink(const std::string &url, bool lookInQuery) {
    std::string u = url.substr(0, url.find('#'));
    size_t q = u.find('?');
    if (!imageType(u.substr(0, q)).empty()) return u;
    if (!lookInQuery || q == std::string::npos) return "";
    for (size_t at = q + 1; at < u.size();) {
        size_t end = u.find('&', at);
        if (end == std::string::npos) end = u.size();
        std::string item = u.substr(at, end - at);
        size_t eq = item.find('=');
        if (eq != std::string::npos) {
            std::string v = decode(item.substr(eq + 1));
            bool web = v.compare(0, 7, "http://") == 0 || v.compare(0, 8, "https://") == 0;
            size_t colon = v.find(':');
            // Not another scheme, such as an online emulator's own shorthand.
            if (!imageType(v.substr(0, v.find('?'))).empty() && (web || colon == std::string::npos)) return v;
        }
        at = end + 1;
    }
    return "";
}

std::vector<NamedFile> imagesInZip(const std::vector<uint8_t> &z, bool electron) {
    std::vector<NamedFile> out;
    auto u16 = [&](size_t i) -> uint32_t { return i + 2 <= z.size() ? z[i] | z[i + 1] << 8 : 0; };
    auto u32 = [&](size_t i) -> uint32_t { return u16(i) | u16(i + 2) << 16; };
    if (z.size() < 22) return out;
    // The directory is at the end, before an optional comment.
    size_t end = z.size() - 22, limit = end > 65557 ? end - 65557 : 0;
    while (u32(end) != 0x06054B50) { if (end == limit) return out; end--; }
    size_t at = u32(end + 16);
    for (uint32_t n = u16(end + 10); n && at + 46 <= z.size() && u32(at) == 0x02014B50; n--) {
        uint32_t flags = u16(at + 8), method = u16(at + 10), packed = u32(at + 20), size = u32(at + 24);
        uint32_t nameLen = u16(at + 28), local = u32(at + 42);
        size_t nameAt = at + 46;
        at = nameAt + nameLen + u16(at + 30) + u16(at + 32);
        if (nameAt + nameLen > z.size()) break;
        std::string name(z.begin() + nameAt, z.begin() + nameAt + nameLen);
        name = name.substr(name.find_last_of("/\\") + 1);       // npos + 1 is 0
        std::string type = imageType(name);
        if (type.empty() || type == "zip" || name[0] == '.' || (flags & 1) || size == 0 || size > (2u << 20)) continue;
        if (size_t(local) + 30 > z.size() || u32(local) != 0x04034B50) continue;
        size_t body = size_t(local) + 30 + u16(local + 26) + u16(local + 28);
        if (body > z.size() || packed > z.size() - body) continue;
        NamedFile f{name, std::vector<uint8_t>(size)};
        if (method == 0 && packed == size) std::copy(z.begin() + body, z.begin() + body + size, f.data.begin());
        else if (method == 8) {
            z_stream s = {};
            if (inflateInit2(&s, -15) != Z_OK) continue;
            s.next_in = const_cast<Bytef *>(&z[body]);
            s.avail_in = packed;
            s.next_out = f.data.data();
            s.avail_out = size;
            int r = inflate(&s, Z_FINISH);
            inflateEnd(&s);
            if (r != Z_STREAM_END || s.total_out != size) continue;
        } else continue;
        out.push_back(std::move(f));
    }
    // Some ZIPs hold the same game several ways. Pick the kind that suits the machine best.
    auto rank = [&](const NamedFile &f) {
        std::string t = imageType(f.name);
        int kind = t == "uef" ? 1 : t == "ssd" || t == "dsd" ? 0 : 2;       // DFS, tape, ADFS
        return electron ? (kind + 2) % 3 : kind;                            // tape, ADFS, DFS
    };
    std::sort(out.begin(), out.end(), [&](auto &a, auto &b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a.name < b.name;
    });
    while (!out.empty() && rank(out.back()) != rank(out.front())) out.pop_back();
    return out;
}
