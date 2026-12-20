// MIDP 2.0 and Nokia UI classes used by the game, drawn in software.
#pragma once
#include "java.h"

namespace javax { namespace microedition {
namespace lcdui {
using java::Object;

struct Displayable : java::lang::Object {};
struct Command : java::lang::Object {};
struct CommandListener {
    virtual void m_commandAction__Command_Displayable__V(Object*, Object*) = 0;
    virtual ~CommandListener() {}
};

struct Canvas : Displayable {
    virtual void m_keyPressed__I__V(int32_t) {}
    virtual void m_keyReleased__I__V(int32_t) {}
    virtual void m_showNotify____V() {}
    virtual void m_hideNotify____V() {}
    virtual void m_paint__Graphics__V(Object*) {}
    int32_t m_getWidth____I();
    int32_t m_getHeight____I();
    void m_setFullScreenMode__Z__V(int32_t) {}
    int32_t m_getGameAction__I__I(int32_t key);
};

struct Font : java::lang::Object {
    int style = 0;
    int32_t m_getHeight____I();
    int32_t m_substringWidth__String_I_I__I(Object* s, int32_t off, int32_t len);
    static Object* m_getFont__I_I_I__Font(int32_t face, int32_t style, int32_t size);
};

struct Image : java::lang::Object {
    int w = 0, h = 0;
    uint32_t* px = nullptr;  // ARGB, outside the Java heap
    bool mutable_ = false, opaque = false;
    ~Image() override;
    static Image* create(int w, int h);
    int32_t m_getWidth____I() { return w; }
    int32_t m_getHeight____I() { return h; }
    Object* m_getGraphics____Graphics();
    void m_getRGB__AI_I_I_I_I_I_I__V(Object* out, int32_t off, int32_t scan, int32_t x, int32_t y, int32_t width, int32_t height);
    static Object* m_createImage__I_I__Image(int32_t w, int32_t h);
    static Object* m_createImage__String__Image(Object* name);
    static Object* m_createImage__AB_I_I__Image(Object* data, int32_t off, int32_t len);
    static Object* m_createImage__Image__Image(Object* source);
    static Object* m_createRGBImage__AI_I_I_Z__Image(Object* rgb, int32_t w, int32_t h, int32_t alpha);
};

struct Graphics : java::lang::Object {
    Image* target = nullptr;
    Font* font = nullptr;
    int cx = 0, cy = 0, cw = 0, ch = 0;  // clip as the game set it
    uint32_t color = 0xff000000;
    void m_setColor__I__V(int32_t rgb) { color = 0xff000000u | uint32_t(rgb); }
    void m_setFont__Font__V(Object* f) { font = static_cast<Font*>(f); }
    int32_t m_getClipX____I() { return cx; }
    int32_t m_getClipY____I() { return cy; }
    int32_t m_getClipWidth____I() { return cw; }
    int32_t m_getClipHeight____I() { return ch; }
    void m_setClip__I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h);
    void m_fillRect__I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h);
    void m_drawRect__I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h);
    void m_fillArc__I_I_I_I_I_I__V(int32_t x, int32_t y, int32_t w, int32_t h, int32_t start, int32_t sweep);
    void m_fillTriangle__I_I_I_I_I_I__V(int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3);
    void m_drawRegion__Image_I_I_I_I_I_I_I_I__V(Object* src, int32_t sx, int32_t sy, int32_t w, int32_t h,
                                               int32_t transform, int32_t x, int32_t y, int32_t anchor);
    void m_drawRGB__AI_I_I_I_I_I_I_Z__V(Object* rgb, int32_t off, int32_t scan, int32_t x, int32_t y,
                                        int32_t w, int32_t h, int32_t alpha);
    void m_drawSubstring__String_I_I_I_I_I__V(Object* s, int32_t off, int32_t len, int32_t x, int32_t y, int32_t anchor);
    void polygon(const float* xs, const float* ys, int n, uint32_t argb);
};

struct Display : java::lang::Object {
    static Object* m_getDisplay__MIDlet__Display(Object* midlet);
    void m_setCurrent__Displayable__V(Object* d);
};

namespace game {
struct GameCanvas : Canvas {
    void init__Z__V(int32_t) {}
    Object* m_getGraphics____Graphics();
    void m_flushGraphics____V();
    void m_paint__Graphics__V(Object*) override {}
};
}
}  // namespace lcdui

namespace media {
using java::Object;
struct Control : java::lang::Object {};
namespace control {
struct VolumeControl : Control {
    Object* player = nullptr;
    int32_t m_setLevel__I__I(int32_t level);
};
}
struct Player : java::lang::Object {
    uint32_t track = 0;
    int volume = 100;
    bool loop = false, closed = false;
    control::VolumeControl* control_ = nullptr;
    void m_prefetch____V() {}
    void m_start____V();
    void m_stop____V();
    void m_deallocate____V() {}
    void m_close____V();
    int32_t m_getState____I();
    void m_setLoopCount__I__V(int32_t n) { loop = n < 0; }
    Object* m_getControl__String__Control(Object* name);
};
struct Manager {
    static Object* m_createPlayer__InputStream_String__Player(Object* in, Object* type);
};
}  // namespace media

namespace midlet {
struct MIDlet : java::lang::Object {
    void init____V() {}
    virtual void m_startApp____V() = 0;
    virtual void m_pauseApp____V() = 0;
    virtual void m_destroyApp__Z__V(int32_t) = 0;
    java::Object* m_getAppProperty__String__String(java::Object*) { return nullptr; }
    void m_notifyDestroyed____V();
    void m_notifyPaused____V() {}
    int32_t m_platformRequest__String__Z(java::Object*) { return 0; }
};
}

namespace rms {
using java::Object;
struct RecordStoreException : java::lang::Exception {};
struct RecordStore : java::lang::Object {
    std::string file;
    std::vector<std::vector<uint8_t>> records;
    void save();
    int32_t m_getNumRecords____I() { return int32_t(records.size()); }
    int32_t m_addRecord__AB_I_I__I(Object* data, int32_t off, int32_t len);
    void m_setRecord__I_AB_I_I__V(int32_t id, Object* data, int32_t off, int32_t len);
    Object* m_getRecord__I__AB(int32_t id);
    void m_closeRecordStore____V() {}
    static Object* m_openRecordStore__String_Z__RecordStore(Object* name, int32_t create);
};
}  // namespace rms
}}  // namespace javax::microedition

namespace com { namespace nokia { namespace mid { namespace ui {
struct DirectGraphics : java::lang::Object {
    javax::microedition::lcdui::Graphics* g = nullptr;
    void m_fillPolygon__AI_I_AI_I_I_I__V(java::Object* xs, int32_t xo, java::Object* ys, int32_t yo, int32_t n, int32_t argb);
};
struct DirectUtils {
    static java::Object* m_getDirectGraphics__Graphics__DirectGraphics(java::Object* g);
};
struct DeviceControl {
    static void m_setLights__I_I__V(int32_t, int32_t) {}
};
}}}}

// ---- what the platform main loop drives -------------------------------------
namespace host {
void set_screen(int w, int h);
void key(int code, bool down);
void visible(bool shown);
bool quit_requested();
}
