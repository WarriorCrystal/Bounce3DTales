#include "midp.h"
#include "platform.h"

#include <algorithm>
#include <cstdlib>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

using java::Object;
using java::make;

namespace {
int screen_w = 240, screen_h = 320;
javax::microedition::lcdui::Image* screen = nullptr;
javax::microedition::lcdui::Canvas* current = nullptr;
bool quitting = false;
int64_t last_frame = 0;
const int FRAME_MS = 25;

// ---- font -------------------------------------------------------------------
// font.bin: three styles (italic, bold, plain as the game numbers them), each
// {u16 height, u16 baseline, u32 count, count glyph records, bitmaps}.
struct Glyph {
    uint16_t code;
    int8_t x, y;
    uint8_t w, h, advance, pad;
    uint32_t offset;
};
struct Face {
    int height = 20, baseline = 15;
    std::vector<Glyph> glyphs;
    std::vector<uint8_t> pixels;
    const Glyph* find(uint16_t c) const {
        size_t lo = 0, hi = glyphs.size();
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            if (glyphs[mid].code < c) lo = mid + 1;
            else hi = mid;
        }
        if (lo < glyphs.size() && glyphs[lo].code == c) return &glyphs[lo];
        return c != '?' && c != 0x200f ? find('?') : nullptr;
    }
};
Face faces[3];
bool fonts_loaded = false;

void load_fonts() {
    if (fonts_loaded) return;
    fonts_loaded = true;
    std::vector<uint8_t> data;
    if (!plat::read_resource("font.bin", data)) plat::fatal("font.bin is missing");
    size_t pos = 0;
    auto read = [&](void* to, size_t n) {
        if (pos + n > data.size()) plat::fatal("font.bin is damaged");
        std::memcpy(to, data.data() + pos, n);
        pos += n;
    };
    for (Face& f : faces) {
        uint16_t height, baseline;
        uint32_t count, size;
        read(&height, 2);
        read(&baseline, 2);
        read(&count, 4);
        read(&size, 4);
        f.height = height;
        f.baseline = baseline;
        f.glyphs.resize(count);
        read(f.glyphs.data(), count * sizeof(Glyph));
        f.pixels.resize(size);
        read(f.pixels.data(), size);
    }
}

// ---- pixels -----------------------------------------------------------------
inline uint32_t over(uint32_t dst, uint32_t src, uint32_t a) {
    uint32_t na = 255 - a;
    uint32_t rb = ((src & 0xff00ff) * a + (dst & 0xff00ff) * na + 0x800080) >> 8;
    uint32_t g = ((src & 0x00ff00) * a + (dst & 0x00ff00) * na + 0x008000) >> 8;
    return 0xff000000u | (rb & 0xff00ff) | (g & 0x00ff00);
}
inline void blend(uint32_t& dst, uint32_t src) {
    uint32_t a = src >> 24;
    if (a == 255) dst = src;
    else if (a) dst = over(dst, src, a);
}

// int32_t is `long` on the 3DS, so std::min/max would not mix it with int.
inline int imax(int a, int b) { return a > b ? a : b; }
inline int imin(int a, int b) { return a < b ? a : b; }

struct Box {
    int x0, y0, x1, y1;
    bool empty() const { return x0 >= x1 || y0 >= y1; }
};
}  // namespace

namespace javax { namespace microedition {
namespace lcdui {

static Box bounds(const Graphics& g) {
    return {imax(0, g.cx), imax(0, g.cy), imin(g.target->w, g.cx + g.cw), imin(g.target->h, g.cy + g.ch)};
}

int32_t Canvas::m_getWidth____I() { return screen_w; }
int32_t Canvas::m_getHeight____I() { return screen_h; }
int32_t Canvas::m_getGameAction__I__I(int32_t key) {
    switch (key) {
        case -1: return 1;
        case -2: return 6;
        case -3: return 2;
        case -4: return 5;
        case -5: return 8;
        default: return 0;
    }
}

int32_t Font::m_getHeight____I() {
    load_fonts();
    return faces[style].height;
}
int32_t Font::m_substringWidth__String_I_I__I(Object* s, int32_t off, int32_t len) {
    load_fonts();
    std::u16string t = java::text(s);
    if (off < 0 || len < 0 || off + len > int(t.size())) java::throw_bounds(off);
    int width = 0;
    for (int i = off; i < off + len; i++)
        if (const Glyph* g = faces[style].find(t[i])) width += g->advance;
    return width;
}
Object* Font::m_getFont__I_I_I__Font(int32_t, int32_t style, int32_t) {
    Font* f = make<Font>();
    f->style = (style & 2) ? 0 : (style & 1) ? 1 : 2;
    return f;
}

Image::~Image() { std::free(px); }
Image* Image::create(int w, int h) {
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) java::throw_object(make<java::lang::IllegalArgumentException>());
    Image* im = make<Image>();
    im->w = w;
    im->h = h;
    im->px = static_cast<uint32_t*>(std::malloc(size_t(w) * h * 4));
    if (!im->px) plat::fatal("out of memory for an image");
    gc::external(size_t(w) * h * 4);
    return im;
}
Object* Image::m_createImage__I_I__Image(int32_t w, int32_t h) {
    Image* im = create(w, h);
    std::fill(im->px, im->px + size_t(w) * h, 0xffffffffu);
    im->mutable_ = true;
    im->opaque = true;
    return im;
}
static Image* decode(const uint8_t* bytes, int size) {
    int w, h, channels;
    uint8_t* rgba = stbi_load_from_memory(bytes, size, &w, &h, &channels, 4);
    if (!rgba) java::throw_object(make<java::lang::IllegalArgumentException>());
    Image* im = Image::create(w, h);
    im->opaque = true;
    for (int i = 0; i < w * h; i++) {
        const uint8_t* p = rgba + i * 4;
        im->px[i] = uint32_t(p[3]) << 24 | uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2];
        if (p[3] != 255) im->opaque = false;
    }
    stbi_image_free(rgba);
    return im;
}
Object* Image::m_createImage__String__Image(Object* name) {
    std::string path = java::utf8(name);
    if (!path.empty() && path[0] == '/') path.erase(0, 1);
    std::vector<uint8_t> bytes;
    if (!plat::read_resource(path, bytes)) java::throw_object(make<java::io::IOException>());
    return decode(bytes.data(), int(bytes.size()));
}
Object* Image::m_createImage__AB_I_I__Image(Object* data, int32_t off, int32_t len) {
    int size = java::array_length(data);
    if (off < 0 || len < 0 || off > size - len) java::throw_bounds(off);
    return decode(reinterpret_cast<uint8_t*>(static_cast<java::Array<int8_t>*>(data)->data()) + off, len);
}
Object* Image::m_createImage__Image__Image(Object* source) {
    Image* s = java::obj<Image>(source);
    Image* im = create(s->w, s->h);
    std::memcpy(im->px, s->px, size_t(s->w) * s->h * 4);
    im->opaque = s->opaque;
    return im;
}
Object* Image::m_createRGBImage__AI_I_I_Z__Image(Object* rgb, int32_t w, int32_t h, int32_t alpha) {
    if (w <= 0 || h <= 0 || java::array_length(rgb) < w * h) java::throw_bounds(w);
    Image* im = create(w, h);
    const int32_t* src = static_cast<java::Array<int32_t>*>(rgb)->data();
    im->opaque = true;
    for (int i = 0; i < w * h; i++) {
        im->px[i] = alpha ? uint32_t(src[i]) : uint32_t(src[i]) | 0xff000000u;
        if ((im->px[i] >> 24) != 255) im->opaque = false;
    }
    return im;
}
static Graphics* graphics_for(Image* im) {
    Graphics* g = make<Graphics>();
    g->target = im;
    g->cw = im->w;
    g->ch = im->h;
    return g;
}
Object* Image::m_getGraphics____Graphics() {
    if (!mutable_) java::throw_object(make<java::lang::IllegalStateException>());
    return graphics_for(this);
}
void Image::m_getRGB__AI_I_I_I_I_I_I__V(Object* out, int32_t off, int32_t scan, int32_t x, int32_t y,
                                        int32_t width, int32_t height) {
    if (x < 0 || y < 0 || width < 0 || height < 0 || x + width > w || y + height > h) java::throw_bounds(x);
    for (int row = 0; row < height; row++)
        for (int col = 0; col < width; col++)
            java::at<int32_t>(out, off + row * scan + col) = int32_t(px[(y + row) * w + x + col]);
}

void Graphics::m_setClip__I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h) {
    cx = x;
    cy = y;
    cw = imax(w, 0);
    ch = imax(h, 0);
}
static void fill_box(Graphics& g, int x0, int y0, int x1, int y1, uint32_t argb) {
    Box c = bounds(g);
    x0 = imax(x0, c.x0);
    y0 = imax(y0, c.y0);
    x1 = imin(x1, c.x1);
    y1 = imin(y1, c.y1);
    for (int y = y0; y < y1; y++) {
        uint32_t* row = g.target->px + y * g.target->w;
        if ((argb >> 24) == 255) std::fill(row + x0, row + imax(x0, x1), argb);
        else
            for (int x = x0; x < x1; x++) blend(row[x], argb);
    }
}
void Graphics::m_fillRect__I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (w > 0 && h > 0) fill_box(*this, x, y, x + w, y + h, color);
}
void Graphics::m_drawRect__I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (w < 0 || h < 0) return;
    fill_box(*this, x, y, x + w + 1, y + 1, color);
    fill_box(*this, x, y + h, x + w + 1, y + h + 1, color);
    fill_box(*this, x, y + 1, x + 1, y + h, color);
    fill_box(*this, x + w, y + 1, x + w + 1, y + h, color);
}

// Scanline fill sampling pixel centres, so shapes sharing an edge leave no seam.
void Graphics::polygon(const float* xs, const float* ys, int n, uint32_t argb) {
    if (n < 3 || n > 32) return;
    Box c = bounds(*this);
    float top = ys[0], bottom = ys[0];
    for (int i = 1; i < n; i++) {
        top = std::min(top, ys[i]);
        bottom = std::max(bottom, ys[i]);
    }
    int y0 = imax(c.y0, int(std::ceil(top - 0.5f)));
    int y1 = imin(c.y1, int(std::ceil(bottom - 0.5f)));
    for (int y = y0; y < y1; y++) {
        float sy = y + 0.5f, hits[32];
        int count = 0;
        for (int i = 0, j = n - 1; i < n; j = i++)
            if ((ys[i] <= sy) != (ys[j] <= sy))
                hits[count++] = xs[i] + (sy - ys[i]) * (xs[j] - xs[i]) / (ys[j] - ys[i]);
        std::sort(hits, hits + count);
        uint32_t* row = target->px + y * target->w;
        for (int k = 0; k + 1 < count; k += 2) {
            int x0 = imax(c.x0, int(std::ceil(hits[k] - 0.5f)));
            int x1 = imin(c.x1, int(std::ceil(hits[k + 1] - 0.5f)));
            if (x0 >= x1) continue;
            if ((argb >> 24) == 255) std::fill(row + x0, row + x1, argb);
            else
                for (int x = x0; x < x1; x++) blend(row[x], argb);
        }
    }
}
void Graphics::m_fillTriangle__I_I_I_I_I_I__V(int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3) {
    float xs[3] = {float(x1), float(x2), float(x3)}, ys[3] = {float(y1), float(y2), float(y3)};
    polygon(xs, ys, 3, color);
}
void Graphics::m_fillArc__I_I_I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h, int32_t start, int32_t sweep) {
    if (w <= 0 || h <= 0 || !sweep) return;
    Box c = bounds(*this);
    if (sweep < 0) {
        start += sweep;
        sweep = -sweep;
    }
    bool full = sweep >= 360;
    start %= 360;
    if (start < 0) start += 360;
    float rx = w * 0.5f, ry = h * 0.5f, mx = x + rx, my = y + ry;
    int y0 = imax(c.y0, y), y1 = imin(c.y1, y + h);
    for (int py = y0; py < y1; py++) {
        float dy = (py + 0.5f - my) / ry;
        float half = 1.0f - dy * dy;
        if (half <= 0) continue;
        half = std::sqrt(half) * rx;
        int x0 = imax(c.x0, int(std::ceil(mx - half - 0.5f)));
        int x1 = imin(c.x1, int(std::ceil(mx + half - 0.5f)));
        uint32_t* row = target->px + py * target->w;
        for (int px = x0; px < x1; px++) {
            if (!full) {
                // MIDP angles run anticlockwise from 3 o'clock, in the ellipse's own proportions.
                float angle = std::atan2(-dy, (px + 0.5f - mx) / rx) * 57.29578f;
                float from = angle - start;
                while (from < 0) from += 360;
                if (from > sweep) continue;
            }
            row[px] = color;
        }
    }
}

void Graphics::m_drawRegion__Image_I_I_I_I_I_I_I_I__V(Object* src, int32_t sx, int32_t sy, int32_t w, int32_t h,
                                                     int32_t transform, int32_t x, int32_t y, int32_t anchor) {
    Image* im = java::obj<Image>(src);
    if (sx < 0) { w += sx; sx = 0; }
    if (sy < 0) { h += sy; sy = 0; }
    w = imin(w, im->w - sx);
    h = imin(h, im->h - sy);
    if (w <= 0 || h <= 0) return;
    bool turned = transform >= 4;
    int dw = turned ? h : w, dh = turned ? w : h;
    if (anchor & 1) x -= dw / 2;
    else if (anchor & 8) x -= dw;
    if (anchor & 2) y -= dh / 2;
    else if (anchor & 32) y -= dh;
    Box c = bounds(*this);
    int x0 = imax(c.x0, x), x1 = imin(c.x1, x + dw);
    int y0 = imax(c.y0, y), y1 = imin(c.y1, y + dh);
    if (x0 >= x1) return;
    for (int py = y0; py < y1; py++) {
        uint32_t* out = target->px + py * target->w;
        if (transform == 0) {
            const uint32_t* in = im->px + (sy + py - y) * im->w + sx + (x0 - x);
            if (im->opaque) std::memcpy(out + x0, in, (x1 - x0) * 4);
            else
                for (int px = x0; px < x1; px++) blend(out[px], *in++);
            continue;
        }
        for (int px = x0; px < x1; px++) {
            int u = px - x, v = py - y, a, b;
            switch (transform) {
                case 1: a = u; b = h - 1 - v; break;          // mirror + rotate 180
                case 2: a = w - 1 - u; b = v; break;          // mirror
                case 3: a = w - 1 - u; b = h - 1 - v; break;  // rotate 180
                case 4: a = v; b = u; break;                  // mirror + rotate 270
                case 5: a = v; b = h - 1 - u; break;          // rotate 90
                case 6: a = w - 1 - v; b = u; break;          // rotate 270
                default: a = w - 1 - v; b = h - 1 - u; break; // mirror + rotate 90
            }
            blend(out[px], im->px[(sy + b) * im->w + sx + a]);
        }
    }
}

void Graphics::m_drawRGB__AI_I_I_I_I_I_I_Z__V(Object* rgb, int32_t off, int32_t scan, int32_t x, int32_t y,
                                             int32_t w, int32_t h, int32_t alpha) {
    Box c = bounds(*this);
    int y0 = imax(c.y0, y), y1 = imin(c.y1, y + h);
    int x0 = imax(c.x0, x), x1 = imin(c.x1, x + w);
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            uint32_t value = uint32_t(java::at<int32_t>(rgb, off + (py - y) * scan + (px - x)));
            blend(target->px[py * target->w + px], alpha ? value : value | 0xff000000u);
        }
}

void Graphics::m_drawSubstring__String_I_I_I_I_I__V(Object* s, int32_t off, int32_t len, int32_t x, int32_t y,
                                                   int32_t anchor) {
    if (!font || len <= 0) return;
    int width = font->m_substringWidth__String_I_I__I(s, off, len);
    const Face& face = faces[font->style];
    if (anchor & 1) x -= width / 2;
    else if (anchor & 8) x -= width;
    int base = y;
    if (!(anchor & 64)) {
        base += face.baseline;
        if (anchor & 32) base -= face.height;
    }
    Box c = bounds(*this);
    std::u16string t = java::text(s);
    for (int i = off; i < off + len; i++) {
        const Glyph* g = face.find(t[i]);
        if (!g) continue;
        int gx = x + g->x, gy = base + g->y;
        for (int v = 0; v < g->h; v++) {
            if (gy + v < c.y0 || gy + v >= c.y1) continue;
            const uint8_t* in = face.pixels.data() + g->offset + v * g->w;
            uint32_t* out = target->px + (gy + v) * target->w;
            for (int u = 0; u < g->w; u++)
                if (in[u] && gx + u >= c.x0 && gx + u < c.x1) out[gx + u] = over(out[gx + u], color, in[u]);
        }
        x += g->advance;
    }
}

Object* Display::m_getDisplay__MIDlet__Display(Object*) {
    static Object* display = nullptr;
    if (!display) {
        gc::add_root(&display);
        display = make<Display>();
    }
    return display;
}
void Display::m_setCurrent__Displayable__V(Object* d) {
    static bool rooted = false;
    if (!rooted) {
        gc::add_root(&current);
        rooted = true;
    }
    current = java::obj<Canvas>(d);
}

static Image* screen_image() {
    if (!screen) {
        gc::add_root(&screen);
        screen = Image::create(screen_w, screen_h);
        std::fill(screen->px, screen->px + size_t(screen_w) * screen_h, 0xff000000u);
        screen->mutable_ = true;
    }
    return screen;
}
namespace game {
Object* GameCanvas::m_getGraphics____Graphics() { return graphics_for(screen_image()); }
void GameCanvas::m_flushGraphics____V() {
    int64_t wait = last_frame + FRAME_MS - plat::millis();
    java::yield_ms(int(std::max<int64_t>(1, std::min<int64_t>(wait, FRAME_MS))));
    last_frame = plat::millis();
    Image* im = screen_image();
    plat::present(im->px, im->w, im->h);
}
}
}  // namespace lcdui

namespace media {
int32_t control::VolumeControl::m_setLevel__I__I(int32_t level) {
    Player* p = static_cast<Player*>(player);
    p->volume = imax(0, imin(level, 100));
    return p->volume;
}
void Player::m_start____V() {
    if (!closed) plat::music_play(track, loop, volume);
}
void Player::m_stop____V() {
    if (!closed) plat::music_stop();
}
void Player::m_close____V() { closed = true; }
int32_t Player::m_getState____I() { return closed ? 0 : plat::music_playing() ? 400 : 300; }
Object* Player::m_getControl__String__Control(Object*) {
    if (!control_) {
        control_ = make<control::VolumeControl>();
        control_->player = this;
    }
    return control_;
}
Object* Manager::m_createPlayer__InputStream_String__Player(Object* in, Object*) {
    java::io::InputStream* stream = java::obj<java::io::InputStream>(in);
    uint32_t hash = 2166136261u;  // FNV-1a of the MIDI file names the rendered track
    for (int c; (c = stream->m_read____I()) >= 0;) hash = (hash ^ uint32_t(c)) * 16777619u;
    Player* p = make<Player>();
    p->track = hash;
    return p;
}
}  // namespace media

namespace midlet {
void MIDlet::m_notifyDestroyed____V() { quitting = true; }
}

namespace rms {
static void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(v >> shift));
}
static void fail() { java::throw_object(make<RecordStoreException>()); }
void RecordStore::save() {
    std::vector<uint8_t> out;
    put32(out, uint32_t(records.size()));
    for (auto& r : records) {
        put32(out, uint32_t(r.size()));
        out.insert(out.end(), r.begin(), r.end());
    }
    if (!plat::write_save(file, out)) fail();
}
Object* RecordStore::m_openRecordStore__String_Z__RecordStore(Object* name, int32_t create) {
    RecordStore* s = make<RecordStore>();
    s->file = java::utf8(name) + ".rms";
    std::vector<uint8_t> data;
    if (!plat::read_save(s->file, data)) {
        if (!create) fail();
        s->save();
        return s;
    }
    size_t pos = 0;
    auto get32 = [&]() {
        if (pos + 4 > data.size()) fail();
        uint32_t v = uint32_t(data[pos]) << 24 | data[pos + 1] << 16 | data[pos + 2] << 8 | data[pos + 3];
        pos += 4;
        return v;
    };
    for (uint32_t n = get32(); n > 0; n--) {
        uint32_t len = get32();
        if (len > data.size() - pos) fail();
        s->records.emplace_back(data.begin() + pos, data.begin() + pos + len);
        pos += len;
    }
    return s;
}
static std::vector<uint8_t> slice(Object* data, int32_t off, int32_t len) {
    std::vector<uint8_t> r;
    for (int32_t i = 0; i < len; i++) r.push_back(uint8_t(java::at<int8_t>(data, off + i)));
    return r;
}
int32_t RecordStore::m_addRecord__AB_I_I__I(Object* data, int32_t off, int32_t len) {
    records.push_back(slice(data, off, len));
    save();
    return int32_t(records.size());
}
void RecordStore::m_setRecord__I_AB_I_I__V(int32_t id, Object* data, int32_t off, int32_t len) {
    if (id < 1 || id > int(records.size())) fail();
    records[id - 1] = slice(data, off, len);
    save();
}
Object* RecordStore::m_getRecord__I__AB(int32_t id) {
    if (id < 1 || id > int(records.size())) fail();
    const std::vector<uint8_t>& r = records[id - 1];
    java::Array<int8_t>* a = java::new_array_typed<int8_t>(int32_t(r.size()));
    if (!r.empty()) std::memcpy(a->data(), r.data(), r.size());
    return a;
}
}  // namespace rms
}}  // namespace javax::microedition

namespace com { namespace nokia { namespace mid { namespace ui {
void DirectGraphics::m_fillPolygon__AI_I_AI_I_I_I__V(Object* xs, int32_t xo, Object* ys, int32_t yo, int32_t n, int32_t argb) {
    float x[32], y[32];
    if (n < 3 || n > 32) return;
    for (int i = 0; i < n; i++) {
        x[i] = float(java::at<int32_t>(xs, xo + i));
        y[i] = float(java::at<int32_t>(ys, yo + i));
    }
    g->polygon(x, y, n, uint32_t(argb));
}
Object* DirectUtils::m_getDirectGraphics__Graphics__DirectGraphics(Object* g) {
    DirectGraphics* d = make<DirectGraphics>();
    d->g = java::obj<javax::microedition::lcdui::Graphics>(g);
    return d;
}
}}}}

namespace host {
void set_screen(int w, int h) {
    screen_w = w;
    screen_h = h;
}
void key(int code, bool down) {
    if (!current) return;
    try {
        if (down) current->m_keyPressed__I__V(code);
        else current->m_keyReleased__I__V(code);
    } catch (java::Thrown&) {
    }
}
void visible(bool shown) {
    if (!current) return;
    try {
        if (shown) current->m_showNotify____V();
        else current->m_hideNotify____V();
    } catch (java::Thrown&) {
    }
}
bool quit_requested() { return quitting; }
}
