// The picture the video hardware paints into: 0xFFRRGGBB pixels at 16 MHz,
// one TV line across, two buffer lines per field line so interlace fits.
#pragma once
#include <cstdint>
#include <vector>

struct Screen {
    static constexpr int W = 1024, H = 640;
    // The part a television would show.
    static constexpr int VX = 168, VY = 32, VW = 800, VH = 576;

    std::vector<uint32_t> px = std::vector<uint32_t>(W * H, 0xFF000000u);
    uint64_t frames = 0;

    // The area the machine is displaying, without the border, as of the last complete frame.
    struct Area {
        int x0 = W, y0 = H, x1 = 0, y1 = 0;
        bool empty() const { return x1 <= x0 || y1 <= y0; }
    } active;
    void displayed(int x, int fieldLine) {      // 8 pixels at x are part of the picture
        if (x < building.x0) building.x0 = x;
        if (x + 8 > building.x1) building.x1 = x + 8;
        if (fieldLine * 2 < building.y0) building.y0 = fieldLine * 2;
        if (fieldLine * 2 + 2 > building.y1) building.y1 = fieldLine * 2 + 2;
    }
    void frameDone() {
        active = building;
        building = Area();
        frames++;
    }

    uint32_t *line(int y) { return &px[size_t(y) * W]; }
    void blankFrom(int fieldLine) {
        for (size_t i = size_t(fieldLine) * 2 * W; i < px.size(); i++) px[i] = 0xFF000000u;
    }
    Area building;
    static uint32_t rgb(int c) {
        return 0xFF000000u | ((c & 1) ? 0xFF0000 : 0) | ((c & 2) ? 0x00FF00 : 0) | ((c & 4) ? 0x0000FF : 0);
    }
};
