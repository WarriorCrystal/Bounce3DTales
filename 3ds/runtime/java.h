// The subset of Java SE (CLDC) that the converted game code uses.
// Method names are mangled as m_<name>__<argument types>__<return type>.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace gc {
void* alloc(size_t bytes, bool scan);
void collect();
void external(size_t bytes);  // memory owned by an object
void add_root(void* slot);
}

namespace java {
namespace lang { struct Object; struct String; struct Class; }
namespace io { struct InputStream; struct PrintStream; }
using Object = lang::Object;

namespace lang {
struct Object {
    // Monitor state for synchronized / wait / notify.
    uintptr_t owner = 0;
    int depth = 0;
    int waiters = 0;
    int signals = 0;

    virtual ~Object() {}
    static void* operator new(size_t n) { return gc::alloc(n, true); }
    static void* operator new(size_t, void* at) { return at; }
    static void operator delete(void*) {}
    static void operator delete(void*, size_t) {}

    void init____V() {}
    virtual int32_t m_equals__Object__Z(Object* other) { return other == this; }
    Object* m_getClass____Class();
    void m_wait____V();
    void m_wait__J__V(int64_t ms);
    void m_notify____V();
    void m_notifyAll____V();
};
}

// ---- exceptions -------------------------------------------------------------
struct Thrown { Object* object; };
void throw_object(Object* o) __attribute__((noreturn));
void throw_null() __attribute__((noreturn));
void throw_bounds(int32_t index) __attribute__((noreturn));
void throw_arithmetic() __attribute__((noreturn));

// ---- arrays -----------------------------------------------------------------
struct ArrayBase : lang::Object {
    int32_t length = 0;
};
template <class T> struct Array : ArrayBase {
    T* data() { return reinterpret_cast<T*>(reinterpret_cast<char*>(this) + header()); }
    static size_t header() { return (sizeof(Array<T>) + 7) & ~size_t(7); }
};
template <class T> Array<T>* new_array_typed(int32_t n) {
    if (n < 0) throw_bounds(n);
    size_t bytes = Array<T>::header() + size_t(n) * sizeof(T);
    void* mem = gc::alloc(bytes, std::is_pointer<T>::value);
    Array<T>* a = ::new (mem) Array<T>();
    a->length = n;
    return a;
}
template <class T> Object* new_array(int32_t n) { return new_array_typed<T>(n); }
inline int32_t array_length(Object* a) {
    if (!a) throw_null();
    return static_cast<ArrayBase*>(a)->length;
}
template <class T> inline T& at(Object* a, int32_t i) {
    if (!a) throw_null();
    Array<T>* arr = static_cast<Array<T>*>(a);
    if (uint32_t(i) >= uint32_t(arr->length)) throw_bounds(i);
    return arr->data()[i];
}

// ---- references -------------------------------------------------------------
template <class T> inline T* obj(Object* o) {
    if (!o) throw_null();
    if constexpr (std::is_base_of<lang::Object, T>::value) return static_cast<T*>(o);
    else return dynamic_cast<T*>(o);
}
template <class T> inline T* make() { return new T(); }
void throw_class_cast() __attribute__((noreturn));
template <class T> inline void checkcast(Object* o) {
    if (o && !dynamic_cast<T*>(o)) throw_class_cast();
}

// ---- arithmetic with Java's rules -------------------------------------------
template <class T> inline T idiv(T a, T b) {
    if (b == 0) throw_arithmetic();
    if (b == -1) return T(0 - typename std::make_unsigned<T>::type(a));
    return a / b;
}
template <class T> inline T irem(T a, T b) {
    if (b == 0) throw_arithmetic();
    if (b == -1) return 0;
    return a % b;
}
inline float frem(float a, float b) { return std::fmod(a, b); }
inline double frem(double a, double b) { return std::fmod(a, b); }
template <class F> inline int32_t to_int(F v) {
    if (v != v) return 0;
    if (v >= F(2147483647.0)) return INT32_MAX;
    if (v <= F(-2147483648.0)) return INT32_MIN;
    return int32_t(v);
}
template <class F> inline int64_t to_long(F v) {
    if (v != v) return 0;
    if (v >= F(9223372036854775807.0)) return INT64_MAX;
    if (v <= F(-9223372036854775808.0)) return INT64_MIN;
    return int64_t(v);
}
inline float bits_to_float(uint32_t b) { float f; std::memcpy(&f, &b, 4); return f; }
inline double bits_to_double(uint64_t b) { double d; std::memcpy(&d, &b, 8); return d; }

// ---- threads and monitors ---------------------------------------------------
void monitor_enter(Object* o);
void monitor_exit(Object* o);
void yield_ms(int ms);  // lets other Java threads run
void attach_thread(void* stack_base);
void detach_thread();
Object* class_lock(const char* name);
struct Synchronized {
    Object* o;
    explicit Synchronized(Object* object) : o(object) { monitor_enter(o); }
    ~Synchronized() { monitor_exit(o); }
};
inline void add_root(void* slot) { gc::add_root(slot); }

Object* literal(const char16_t* data, int length);
Object* make_string(const std::u16string& s);
Object* make_string(const char* ascii);
std::u16string text(Object* string);
std::string utf8(Object* string);

namespace lang {
struct Throwable : Object {
    Object* message = nullptr;
    void init____V() {}
    void init__String__V(Object* m) { message = m; }
};
struct Exception : Throwable {};
struct RuntimeException : Exception {};
struct NullPointerException : RuntimeException {};
struct ArrayIndexOutOfBoundsException : RuntimeException {};
struct ArithmeticException : RuntimeException {};
struct IllegalArgumentException : RuntimeException {};
struct IllegalStateException : RuntimeException {};
struct NumberFormatException : IllegalArgumentException {};
struct ClassCastException : RuntimeException {};
struct InterruptedException : Exception {};

struct Class : Object {
    Object* m_getResourceAsStream__String__InputStream(Object* name);
};

struct String : Object {
    Array<char16_t>* value = nullptr;
    void init__String__V(Object* other);
    int32_t m_length____I();
    int32_t m_charAt__I__C(int32_t i);
    int32_t m_equals__Object__Z(Object* other) override;
    int32_t m_indexOf__String__I(Object* s);
    int32_t m_startsWith__String__Z(Object* s);
    int32_t m_endsWith__String__Z(Object* s);
    Object* m_substring__I__String(int32_t from);
    Object* m_substring__I_I__String(int32_t from, int32_t to);
    Object* m_trim____String();
};

struct StringBuffer : Object {
    Array<char16_t>* chars = nullptr;
    int32_t count = 0;
    void init____V() {}
    void add(const char16_t* s, int n);
    Object* m_append__String__StringBuffer(Object* s);
    Object* m_append__Object__StringBuffer(Object* o);
    Object* m_append__C__StringBuffer(int32_t c);
    Object* m_append__I__StringBuffer(int32_t v);
    Object* m_append__D__StringBuffer(double v);
    Object* m_delete__I_I__StringBuffer(int32_t from, int32_t to);
    int32_t m_length____I() { return count; }
    Object* m_toString____String();
};

struct Integer : Object {
    int32_t value = 0;
    void init__I__V(int32_t v) { value = v; }
    int32_t m_intValue____I() { return value; }
    int32_t m_equals__Object__Z(Object* other) override;
    static Object* m_toString__I__String(int32_t v);
    static Object* m_valueOf__String__Integer(Object* s);
};

struct Math {
    static float m_abs__F__F(float v) { return std::fabs(v); }
    static int32_t m_abs__I__I(int32_t v) { return v < 0 ? int32_t(0u - uint32_t(v)) : v; }
    static double m_cos__D__D(double v) { return std::cos(v); }
    static double m_sin__D__D(double v) { return std::sin(v); }
    static double m_sqrt__D__D(double v) { return std::sqrt(v); }
    static double m_toDegrees__D__D(double v) { return v * 180.0 / 3.14159265358979323846; }
    static int32_t m_max__I_I__I(int32_t a, int32_t b) { return a > b ? a : b; }
    static int32_t m_min__I_I__I(int32_t a, int32_t b) { return a < b ? a : b; }
};

struct Float {
    static int32_t m_floatToIntBits__F__I(float f) {
        if (f != f) return 0x7fc00000;
        int32_t i; std::memcpy(&i, &f, 4); return i;
    }
    static float m_intBitsToFloat__I__F(int32_t i) { return bits_to_float(uint32_t(i)); }
};

struct System {
    static inline Object* f_out__PrintStream = nullptr;
    static void m_arraycopy__Object_I_Object_I_I__V(Object* src, int32_t from, Object* dst, int32_t to, int32_t n);
    static int64_t m_currentTimeMillis____J();
    static void m_exit__I__V(int32_t code);
    static void m_gc____V() { gc::collect(); }
    static Object* m_getProperty__String__String(Object* key);
};

struct Runnable {
    virtual void m_run____V() = 0;
    virtual ~Runnable() {}
};

struct Thread : Object {
    Object* target = nullptr;
    void init__Runnable__V(Object* r) { target = r; }
    void m_start____V();
    static void m_sleep__J__V(int64_t ms);
};
}  // namespace lang

namespace util {
struct Random : lang::Object {
    uint64_t seed = 0;
    void init__J__V(int64_t s) { m_setSeed__J__V(s); }
    void m_setSeed__J__V(int64_t s) { seed = (uint64_t(s) ^ 0x5DEECE66DULL) & ((1ULL << 48) - 1); }
    int32_t m_nextInt____I() {
        seed = (seed * 0x5DEECE66DULL + 0xBULL) & ((1ULL << 48) - 1);
        return int32_t(uint32_t(seed >> 16));
    }
};

struct Vector : lang::Object {
    Array<lang::Object*>* items = nullptr;
    int32_t count = 0;
    void init____V() {}
    void reserve(int32_t n);
    int32_t find(lang::Object* o);
    void m_addElement__Object__V(lang::Object* o);
    void m_insertElementAt__Object_I__V(lang::Object* o, int32_t i);
    lang::Object* m_elementAt__I__Object(int32_t i);
    lang::Object* m_lastElement____Object() { return m_elementAt__I__Object(count - 1); }
    int32_t m_contains__Object__Z(lang::Object* o) { return find(o) >= 0; }
    int32_t m_removeElement__Object__Z(lang::Object* o);
    void m_removeAllElements____V();
    int32_t m_isEmpty____Z() { return count == 0; }
    int32_t m_size____I() { return count; }
};
}  // namespace util

namespace io {
struct IOException : lang::Exception {};

struct InputStream : lang::Object {
    virtual int32_t m_read____I() = 0;
    virtual int32_t m_read__AB_I_I__I(lang::Object* buffer, int32_t off, int32_t len);
    int32_t m_read__AB__I(lang::Object* buffer) { return m_read__AB_I_I__I(buffer, 0, array_length(buffer)); }
    virtual int32_t m_skipBytes__I__I(int32_t n);
    virtual int32_t m_markSupported____Z() { return 0; }
    virtual void m_mark__I__V(int32_t) {}
    virtual void m_reset____V();
    virtual void m_close____V() {}
};

struct ByteArrayInputStream : InputStream {
    Array<int8_t>* data = nullptr;
    int32_t pos = 0, marked = 0;
    void init__AB__V(lang::Object* bytes) { data = static_cast<Array<int8_t>*>(bytes); if (!data) throw_null(); }
    int32_t m_read____I() override { return pos < data->length ? uint8_t(data->data()[pos++]) : -1; }
    int32_t m_read__AB_I_I__I(lang::Object* buffer, int32_t off, int32_t len) override;
    int32_t m_skipBytes__I__I(int32_t n) override;
    int32_t m_markSupported____Z() override { return 1; }
    void m_mark__I__V(int32_t) override { marked = pos; }
    void m_reset____V() override { pos = marked; }
};

struct DataInputStream : InputStream {
    InputStream* in = nullptr;
    void init__InputStream__V(lang::Object* source) { in = static_cast<InputStream*>(source); }
    InputStream* source() { if (!in) throw_null(); return in; }
    int32_t need();
    int32_t m_read____I() override { return source()->m_read____I(); }
    int32_t m_read__AB_I_I__I(lang::Object* b, int32_t off, int32_t len) override { return source()->m_read__AB_I_I__I(b, off, len); }
    int32_t m_skipBytes__I__I(int32_t n) override { return source()->m_skipBytes__I__I(n); }
    int32_t m_markSupported____Z() override { return source()->m_markSupported____Z(); }
    void m_mark__I__V(int32_t n) override { source()->m_mark__I__V(n); }
    void m_reset____V() override { source()->m_reset____V(); }
    void m_close____V() override { source()->m_close____V(); }
    int32_t m_readByte____B() { return int8_t(need()); }
    int32_t m_readUnsignedShort____I() { int32_t a = need(); return (a << 8) | need(); }
    int32_t m_readShort____S() { return int16_t(m_readUnsignedShort____I()); }
    int32_t m_readInt____I() { uint32_t a = m_readUnsignedShort____I(); return int32_t((a << 16) | uint32_t(m_readUnsignedShort____I())); }
    lang::Object* m_readUTF____String();
};

struct OutputStream : lang::Object {
    virtual void put(int32_t byte) = 0;
};

struct ByteArrayOutputStream : OutputStream {
    Array<int8_t>* data = nullptr;
    int32_t count = 0;
    void init____V() {}
    void init__I__V(int32_t) {}
    void put(int32_t byte) override;
    void m_write__AB_I_I__V(lang::Object* b, int32_t off, int32_t len);
    lang::Object* m_toByteArray____AB();
};

struct DataOutputStream : OutputStream {
    OutputStream* out = nullptr;
    void init__OutputStream__V(lang::Object* o) { out = static_cast<OutputStream*>(o); }
    void put(int32_t byte) override { out->put(byte); }
    void m_writeByte__I__V(int32_t v) { put(v); }
    void m_writeShort__I__V(int32_t v) { put(v >> 8); put(v); }
};

struct PrintStream : lang::Object {
    void m_println__String__V(lang::Object* s);
};
}  // namespace io
}  // namespace java
