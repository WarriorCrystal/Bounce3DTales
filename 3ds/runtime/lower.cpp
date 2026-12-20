#include "lower.h"

using javax::microedition::lcdui::Font;
using javax::microedition::lcdui::Graphics;
using javax::microedition::lcdui::Image;

namespace lower {
namespace {
const int TOP = 194, HEIGHT = 40, LEFT = 8, WIDTH = 148, GAP = 8;

Image* image(const char* name) {
    return static_cast<Image*>(Image::m_createImage__String__Image(java::make_string(name)));
}

// The logo ships on a white square: make the white that touches its border
// transparent, and fade the anti-aliased pixels along that edge.
void cut_out(Image* im) {
    const int w = im->w, h = im->h;
    auto whiteness = [&](int i) {
        uint32_t p = im->px[i];
        int r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
        int low = r < g ? r : g;
        return low < b ? low : b;
    };
    std::vector<uint8_t> outside(size_t(w) * h, 0);
    std::vector<int> pending;
    auto visit = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        int i = y * w + x;
        if (outside[i] || whiteness(i) < 235) return;
        outside[i] = 1;
        pending.push_back(i);
    };
    for (int x = 0; x < w; x++) { visit(x, 0); visit(x, h - 1); }
    for (int y = 0; y < h; y++) { visit(0, y); visit(w - 1, y); }
    while (!pending.empty()) {
        int i = pending.back();
        pending.pop_back();
        visit(i % w - 1, i / w);
        visit(i % w + 1, i / w);
        visit(i % w, i / w - 1);
        visit(i % w, i / w + 1);
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int i = y * w + x;
            if (outside[i]) {
                im->px[i] = 0;
            } else if ((x > 0 && outside[i - 1]) || (x + 1 < w && outside[i + 1]) || (y > 0 && outside[i - w]) ||
                       (y + 1 < h && outside[i + w])) {
                int alpha = (255 - whiteness(i)) * 2;
                if (alpha < 255) im->px[i] = (im->px[i] & 0xffffff) | uint32_t(alpha) << 24;
            }
        }
    im->opaque = false;
}

void text(Graphics* g, const char* s, int x, int y, int anchor, int color) {
    java::Object* string = java::make_string(s);
    int length = int(java::text(string).size());
    g->m_setColor__I__V(0x123a5a);
    g->m_drawSubstring__String_I_I_I_I_I__V(string, 0, length, x + 1, y + 1, anchor);
    g->m_setColor__I__V(color);
    g->m_drawSubstring__String_I_I_I_I_I__V(string, 0, length, x, y, anchor);
}

// A filled rectangle with rounded corners.
void panel(Graphics* g, int x, int y, int w, int h, int color) {
    const int r = 10;
    g->m_setColor__I__V(color);
    g->m_fillRect__I_I_I_I__V(x + r, y, w - 2 * r, h);
    g->m_fillRect__I_I_I_I__V(x, y + r, w, h - 2 * r);
    for (int i = 0; i < 4; i++)
        g->m_fillArc__I_I_I_I_I_I__V(i & 1 ? x + w - 2 * r : x, i & 2 ? y + h - 2 * r : y, 2 * r, 2 * r, 0, 360);
}
}  // namespace

void render(Image* target, int held, const char* notice) {
    Graphics* g = static_cast<Graphics*>(target->m_getGraphics____Graphics());
    Font* bold = static_cast<Font*>(Font::m_getFont__I_I_I__Font(64, 1, 0));
    g->m_setFont__Font__V(bold);

    for (int y = 0; y < 240; y += 4) {  // sky
        int t = y * 255 / 240;
        g->m_setColor__I__V((74 + t * 50 / 255) << 16 | (146 + t * 68 / 255) << 8 | (228 + t * 22 / 255));
        g->m_fillRect__I_I_I_I__V(0, y, 320, 4);
    }
    Image* islands = image("/ae.png");
    Image* plants = image("/af.png");
    g->m_drawRegion__Image_I_I_I_I_I_I_I_I__V(islands, 0, 166, 108, 35, 0, -30, 104, 20);
    g->m_drawRegion__Image_I_I_I_I_I_I_I_I__V(islands, 0, 166, 108, 35, 2, 246, 8, 20);
    g->m_drawRegion__Image_I_I_I_I_I_I_I_I__V(plants, 123, 0, 62, 96, 0, 4, 30, 20);
    g->m_drawRegion__Image_I_I_I_I_I_I_I_I__V(plants, 123, 0, 62, 96, 2, 254, 40, 20);

    Image* logo = image("/j.png");
    cut_out(logo);
    g->m_drawRegion__Image_I_I_I_I_I_I_I_I__V(logo, 0, 0, logo->w, logo->h, 0, 160, 69, 3);

    if (notice) {
        text(g, notice, 160, 152, 17, 0xffe060);
    } else {
        text(g, "D-Pad: roll     A / Up: jump", 160, 140, 17, 0xffffff);
        text(g, "B / START: pause     Y L R: form", 160, 164, 17, 0xffffff);
    }

    const char* labels[] = {"Pause / Back", "Change form"};
    for (int i = 0; i < 2; i++) {
        int x = LEFT + i * (WIDTH + GAP);
        panel(g, x, TOP, WIDTH, HEIGHT, 0x5a1800);
        panel(g, x + 2, TOP + 2, WIDTH - 4, HEIGHT - 4, held == i ? 0xffb030 : 0xd84808);
        text(g, labels[i], x + WIDTH / 2, TOP + (HEIGHT - 20) / 2, 17, 0xffffff);
    }
}

int button_at(int x, int y) {
    if (y < TOP || y >= TOP + HEIGHT) return -1;
    for (int i = 0; i < 2; i++) {
        int left = LEFT + i * (WIDTH + GAP);
        if (x >= left && x < left + WIDTH) return i;
    }
    return -1;
}
int key_of(int button) { return button == 0 ? -7 : '*'; }
}  // namespace lower
