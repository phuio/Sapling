// Reads or writes a machine's state, one field at a time. Each class lists its own fields once,
// in its state() function, which serves for both directions.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

class StateIO {
public:
    StateIO() : saving(true) {}
    explicit StateIO(std::vector<uint8_t> d) : saving(false), data(std::move(d)) {}
    const bool saving;
    uint32_t version = 0;           // of the file being read or written
    bool ok = true;                 // false once a read has run off the end
    std::vector<uint8_t> data;
    bool finished() const { return ok && (saving || at == data.size()); }

    template <class... T> void operator()(T &...v) { (io(v), ...); }

private:
    size_t at = 0;
    void raw(void *p, size_t n) {
        if (saving) data.insert(data.end(), static_cast<uint8_t *>(p), static_cast<uint8_t *>(p) + n);
        else if (!ok || n > data.size() - at) { ok = false; memset(p, 0, n); }
        else { memcpy(p, &data[at], n); at += n; }
    }
    void io(bool &b) { uint8_t v = b; raw(&v, 1); b = v != 0; }
    template <class T> std::enable_if_t<std::is_arithmetic<T>::value> io(T &v) { raw(&v, sizeof v); }
    template <class T> std::enable_if_t<std::is_enum<T>::value> io(T &v) { int32_t n = int32_t(v); raw(&n, 4); v = T(n); }
    template <class T, size_t N> void io(T (&a)[N]) { for (T &v : a) io(v); }
    template <size_t N> void io(std::array<uint8_t, N> &a) { raw(a.data(), N); }
    template <class C> void list(C &c, uint32_t most) {
        uint32_t n = uint32_t(c.size());
        io(n);
        if (n > most) ok = false;
        if (!saving) c.resize(ok ? n : 0);
        if (ok && n) raw(&c[0], n);
    }
    void io(std::string &s) { list(s, 4096); }
    void io(std::vector<uint8_t> &v) { list(v, 1 << 16); }
};

// Keeps a value that's used as an index within bounds, whatever the file said.
template <class T> void bound(T &v, int lo, int hi) { if (v < lo) v = T(lo); else if (v > hi) v = T(hi); }
