#include "java.h"
#include "platform.h"

#include <algorithm>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>

// ---- garbage collector ------------------------------------------------------
// Mark and sweep. Roots are registered static fields plus a conservative scan of
// every Java thread's stack. Only the holder of the Java lock runs, so the other
// threads are always parked at a known stack depth.
namespace {
struct Block {
    uintptr_t at;
    uint32_t size;
    uint8_t scan, mark;
};
std::vector<Block> blocks;
std::vector<void**> roots;
size_t live_bytes = 0, since_collect = 0;

struct ThreadState {
    uintptr_t id;
    uintptr_t base, top;
    jmp_buf registers;
};
std::vector<ThreadState*> threads;

ThreadState* current_thread() {
    uintptr_t id = plat::thread_id();
    for (ThreadState* t : threads)
        if (t->id == id) return t;
    return nullptr;
}

Block* find(uintptr_t p) {
    size_t lo = 0, hi = blocks.size();
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (blocks[mid].at <= p) lo = mid + 1;
        else hi = mid;
    }
    if (!lo) return nullptr;
    Block* b = &blocks[lo - 1];
    return p < b->at + (b->size ? b->size : 1) ? b : nullptr;
}

std::vector<Block*> pending;
void mark(uintptr_t p) {
    Block* b = find(p);
    if (b && !b->mark) {
        b->mark = 1;
        if (b->scan) pending.push_back(b);
    }
}
void scan_range(uintptr_t from, uintptr_t to) {
    from = (from + sizeof(void*) - 1) & ~uintptr_t(sizeof(void*) - 1);
    for (; from + sizeof(void*) <= to; from += sizeof(void*)) mark(*reinterpret_cast<uintptr_t*>(from));
}

__attribute__((noinline)) void park(ThreadState* t) {
    volatile int marker = 0;
    setjmp(t->registers);
    t->top = reinterpret_cast<uintptr_t>(&marker);
}
}  // namespace

namespace gc {
void collect() {
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.at < b.at; });
    for (Block& b : blocks) b.mark = 0;
    pending.clear();
    ThreadState* self = current_thread();
    if (self) park(self);
    for (void** r : roots) mark(reinterpret_cast<uintptr_t>(*r));
    for (ThreadState* t : threads) {
        // Stacks grow downwards; the register snapshot lives outside them.
        scan_range(t->top - 64, t->base);
        scan_range(reinterpret_cast<uintptr_t>(&t->registers), reinterpret_cast<uintptr_t>(&t->registers) + sizeof(jmp_buf));
    }
    while (!pending.empty()) {
        Block* b = pending.back();
        pending.pop_back();
        scan_range(b->at, b->at + b->size);
    }
    size_t kept = 0;
    live_bytes = 0;
    for (Block& b : blocks) {
        if (b.mark) {
            live_bytes += b.size;
            blocks[kept++] = b;
        } else {
            reinterpret_cast<java::Object*>(b.at)->~Object();
            std::free(reinterpret_cast<void*>(b.at));
        }
    }
    blocks.resize(kept);
    since_collect = 0;
}

void* alloc(size_t bytes, bool scan) {
    if (since_collect > 3 * 1024 * 1024) collect();
    void* mem = std::calloc(1, bytes);
    if (!mem) {
        collect();
        mem = std::calloc(1, bytes);
        if (!mem) plat::fatal("out of memory");
    }
    blocks.push_back({reinterpret_cast<uintptr_t>(mem), uint32_t(bytes), uint8_t(scan), 0});
    since_collect += bytes;
    return mem;
}

void external(size_t bytes) { since_collect += bytes; }
void add_root(void* slot) { roots.push_back(static_cast<void**>(slot)); }
}  // namespace gc

namespace java {
// ---- exceptions -------------------------------------------------------------
void throw_object(Object* o) {
    if (!o) throw_null();
    throw Thrown{o};
}
void throw_null() { throw Thrown{make<lang::NullPointerException>()}; }
void throw_bounds(int32_t) { throw Thrown{make<lang::ArrayIndexOutOfBoundsException>()}; }
void throw_arithmetic() { throw Thrown{make<lang::ArithmeticException>()}; }
void throw_class_cast() { throw Thrown{make<lang::ClassCastException>()}; }

// ---- threads and monitors ---------------------------------------------------
void attach_thread(void* stack_base) {
    plat::lock();
    ThreadState* t = new ThreadState();
    t->id = plat::thread_id();
    t->base = reinterpret_cast<uintptr_t>(stack_base);
    t->top = t->base;
    threads.push_back(t);
}
void detach_thread() {
    ThreadState* t = current_thread();
    threads.erase(std::find(threads.begin(), threads.end(), t));
    delete t;
    plat::unlock();
}
void yield_ms(int ms) {
    ThreadState* t = current_thread();
    if (t) park(t);
    plat::unlock();
    plat::sleep_ms(ms);
    plat::lock();
}
void monitor_enter(Object* o) {
    if (!o) throw_null();
    uintptr_t me = plat::thread_id();
    while (o->depth && o->owner != me) yield_ms(1);
    o->owner = me;
    o->depth++;
}
void monitor_exit(Object* o) {
    if (!o) throw_null();
    if (o->depth && !--o->depth) o->owner = 0;
}
Object* class_lock(const char* name) {
    static std::vector<std::pair<const char*, Object*>> locks;
    for (auto& l : locks)
        if (!std::strcmp(l.first, name)) return l.second;
    Object** slot = new Object*(make<Object>());
    gc::add_root(slot);
    locks.push_back({name, *slot});
    return *slot;
}

namespace lang {
void Object::m_wait__J__V(int64_t ms) {
    uintptr_t me = plat::thread_id();
    int held = depth;
    depth = 0;
    owner = 0;
    waiters++;
    int64_t until = ms > 0 ? plat::millis() + ms : INT64_MAX;
    while (!signals && plat::millis() < until) yield_ms(2);
    if (signals) signals--;
    waiters--;
    while (depth) yield_ms(1);
    owner = me;
    depth = held;
}
void Object::m_wait____V() { m_wait__J__V(0); }
void Object::m_notify____V() { if (signals < waiters) signals++; }
void Object::m_notifyAll____V() { signals = waiters; }
Object* Object::m_getClass____Class() {
    static Object* the_class = nullptr;
    if (!the_class) {
        gc::add_root(&the_class);
        the_class = make<Class>();
    }
    return the_class;
}

Object* Class::m_getResourceAsStream__String__InputStream(Object* name) {
    std::string path = utf8(name);
    if (!path.empty() && path[0] == '/') path.erase(0, 1);
    std::vector<uint8_t> bytes;
    if (!plat::read_resource(path, bytes)) {
        return nullptr;
    }
    Array<int8_t>* data = new_array_typed<int8_t>(int32_t(bytes.size()));
    if (!bytes.empty()) std::memcpy(data->data(), bytes.data(), bytes.size());
    io::ByteArrayInputStream* in = make<io::ByteArrayInputStream>();
    in->data = data;
    return in;
}

// ---- strings ----------------------------------------------------------------
static std::u16string chars_of(Object* s) { return text(s); }

void String::init__String__V(Object* other) { value = obj<String>(other)->value; }
int32_t String::m_length____I() { return value->length; }
int32_t String::m_charAt__I__C(int32_t i) { return at<char16_t>(value, i); }
int32_t String::m_equals__Object__Z(Object* other) {
    String* s = dynamic_cast<String*>(other);
    return s && s->value->length == value->length &&
           !std::memcmp(s->value->data(), value->data(), value->length * 2);
}
int32_t String::m_indexOf__String__I(Object* s) {
    size_t at = chars_of(this).find(chars_of(s));
    return at == std::u16string::npos ? -1 : int32_t(at);
}
int32_t String::m_startsWith__String__Z(Object* s) {
    std::u16string a = chars_of(this), b = chars_of(s);
    return a.size() >= b.size() && !a.compare(0, b.size(), b);
}
int32_t String::m_endsWith__String__Z(Object* s) {
    std::u16string a = chars_of(this), b = chars_of(s);
    return a.size() >= b.size() && !a.compare(a.size() - b.size(), b.size(), b);
}
Object* String::m_substring__I_I__String(int32_t from, int32_t to) {
    if (from < 0 || to > value->length || from > to) throw_bounds(from);
    return make_string(std::u16string(value->data() + from, value->data() + to));
}
Object* String::m_substring__I__String(int32_t from) { return m_substring__I_I__String(from, value->length); }
Object* String::m_trim____String() {
    int from = 0, to = value->length;
    while (from < to && value->data()[from] <= ' ') from++;
    while (to > from && value->data()[to - 1] <= ' ') to--;
    return m_substring__I_I__String(from, to);
}

void StringBuffer::add(const char16_t* s, int n) {
    if (!chars || count + n > chars->length) {
        Array<char16_t>* bigger = new_array_typed<char16_t>((count + n) * 2 + 16);
        if (chars) std::memcpy(bigger->data(), chars->data(), count * 2);
        chars = bigger;
    }
    if (n) std::memcpy(chars->data() + count, s, n * 2);
    count += n;
}
Object* StringBuffer::m_append__String__StringBuffer(Object* s) {
    if (!s) add(u"null", 4);
    else {
        String* str = static_cast<String*>(s);
        add(str->value->data(), str->value->length);
    }
    return this;
}
Object* StringBuffer::m_append__Object__StringBuffer(Object* o) {
    if (String* s = dynamic_cast<String*>(o)) return m_append__String__StringBuffer(s);
    if (StringBuffer* b = dynamic_cast<StringBuffer*>(o)) return m_append__String__StringBuffer(b->m_toString____String());
    if (Integer* i = dynamic_cast<Integer*>(o)) return m_append__I__StringBuffer(i->value);
    add(o ? u"object" : u"null", o ? 6 : 4);
    return this;
}
Object* StringBuffer::m_append__C__StringBuffer(int32_t c) {
    char16_t u = char16_t(c);
    add(&u, 1);
    return this;
}
Object* StringBuffer::m_append__I__StringBuffer(int32_t v) {
    return m_append__String__StringBuffer(Integer::m_toString__I__String(v));
}
Object* StringBuffer::m_append__D__StringBuffer(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.15g", v);
    if (!std::strpbrk(buf, ".eni")) std::strcat(buf, ".0");
    return m_append__String__StringBuffer(make_string(buf));
}
Object* StringBuffer::m_delete__I_I__StringBuffer(int32_t from, int32_t to) {
    if (to > count) to = count;
    if (from < 0 || from > to) throw_bounds(from);
    if (to > from) std::memmove(chars->data() + from, chars->data() + to, (count - to) * 2);
    count -= to - from;
    return this;
}
Object* StringBuffer::m_toString____String() {
    return make_string(count ? std::u16string(chars->data(), chars->data() + count) : std::u16string());
}

int32_t Integer::m_equals__Object__Z(Object* other) {
    Integer* i = dynamic_cast<Integer*>(other);
    return i && i->value == value;
}
Object* Integer::m_toString__I__String(int32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%ld", long(v));
    return make_string(buf);
}
Object* Integer::m_valueOf__String__Integer(Object* s) {
    std::string digits = s ? utf8(s) : "";
    char* end = nullptr;
    long value = std::strtol(digits.c_str(), &end, 10);
    if (digits.empty() || *end || std::isspace(uint8_t(digits[0])) || value < INT32_MIN || value > INT32_MAX)
        throw_object(make<NumberFormatException>());
    Integer* i = make<Integer>();
    i->value = int32_t(value);
    return i;
}

void System::m_arraycopy__Object_I_Object_I_I__V(Object* src, int32_t from, Object* dst, int32_t to, int32_t n) {
    if (!src || !dst) throw_null();
    ArrayBase *a = static_cast<ArrayBase*>(src), *b = static_cast<ArrayBase*>(dst);
    if (from < 0 || to < 0 || n < 0 || from > a->length - n || to > b->length - n) throw_bounds(n);
    size_t size;
    char *s, *d;
#define CASE(T)                                                                                  \
    if (auto* x = dynamic_cast<Array<T>*>(src)) {                                                \
        size = sizeof(T);                                                                        \
        s = reinterpret_cast<char*>(x->data());                                                  \
        d = reinterpret_cast<char*>(static_cast<Array<T>*>(dst)->data());                        \
    } else
    CASE(int8_t) CASE(int16_t) CASE(char16_t) CASE(int32_t) CASE(int64_t) CASE(float) CASE(double) CASE(Object*)
#undef CASE
    throw_class_cast();
    std::memmove(d + to * size, s + from * size, n * size);
}
int64_t System::m_currentTimeMillis____J() { return plat::millis(); }
void System::m_exit__I__V(int32_t) { plat::quit(); }
Object* System::m_getProperty__String__String(Object* key) {
    std::string k = utf8(key);
    if (k == "microedition.locale") return make_string(plat::locale());
    if (k == "microedition.platform") return make_string("Nokia");
    return nullptr;
}

// ---- threads ----------------------------------------------------------------
static void thread_entry(void* arg) {
    int base = 0;
    attach_thread(&base + 1);
    Thread** slot = static_cast<Thread**>(arg);
    try {
        obj<Runnable>((*slot)->target)->m_run____V();
    } catch (Thrown&) {
    }
    *slot = nullptr;
    detach_thread();
}
void Thread::m_start____V() {
    // The slot keeps the thread object alive while it runs.
    Thread** slot = new Thread*(this);
    gc::add_root(slot);
    if (!plat::start_thread(thread_entry, slot)) plat::fatal("cannot start thread");
}
void Thread::m_sleep__J__V(int64_t ms) { yield_ms(int(ms)); }
}  // namespace lang

Object* make_string(const std::u16string& s) {
    Array<char16_t>* a = new_array_typed<char16_t>(int32_t(s.size()));
    if (!s.empty()) std::memcpy(a->data(), s.data(), s.size() * 2);
    lang::String* str = make<lang::String>();
    str->value = a;
    return str;
}
Object* make_string(const char* ascii) {
    std::u16string s;
    while (*ascii) s += char16_t(uint8_t(*ascii++));
    return make_string(s);
}
Object* literal(const char16_t* data, int length) { return make_string(std::u16string(data, data + length)); }
std::u16string text(Object* string) {
    if (!string) throw_null();
    lang::String* s = static_cast<lang::String*>(string);
    return std::u16string(s->value->data(), s->value->data() + s->value->length);
}
std::string utf8(Object* string) {
    std::string out;
    for (char16_t c : text(string)) {
        if (c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xc0 | c >> 6); out += char(0x80 | (c & 63)); }
        else { out += char(0xe0 | c >> 12); out += char(0x80 | ((c >> 6) & 63)); out += char(0x80 | (c & 63)); }
    }
    return out;
}

// ---- collections ------------------------------------------------------------
namespace util {
void Vector::reserve(int32_t n) {
    if (items && n <= items->length) return;
    Array<lang::Object*>* bigger = new_array_typed<lang::Object*>(n * 2 + 8);
    if (items) std::memcpy(bigger->data(), items->data(), count * sizeof(void*));
    items = bigger;
}
int32_t Vector::find(lang::Object* o) {
    for (int32_t i = 0; i < count; i++)
        if (o ? o->m_equals__Object__Z(items->data()[i]) : !items->data()[i]) return i;
    return -1;
}
void Vector::m_addElement__Object__V(lang::Object* o) {
    reserve(count + 1);
    items->data()[count++] = o;
}
void Vector::m_insertElementAt__Object_I__V(lang::Object* o, int32_t i) {
    if (i < 0 || i > count) throw_bounds(i);
    reserve(count + 1);
    std::memmove(items->data() + i + 1, items->data() + i, (count - i) * sizeof(void*));
    items->data()[i] = o;
    count++;
}
lang::Object* Vector::m_elementAt__I__Object(int32_t i) {
    if (i < 0 || i >= count) throw_bounds(i);
    return items->data()[i];
}
int32_t Vector::m_removeElement__Object__Z(lang::Object* o) {
    int32_t i = find(o);
    if (i < 0) return 0;
    std::memmove(items->data() + i, items->data() + i + 1, (count - i - 1) * sizeof(void*));
    items->data()[--count] = nullptr;
    return 1;
}
void Vector::m_removeAllElements____V() {
    while (count) items->data()[--count] = nullptr;
}
}  // namespace util

// ---- streams ----------------------------------------------------------------
namespace io {
static void fail() { throw Thrown{make<IOException>()}; }

int32_t InputStream::m_read__AB_I_I__I(lang::Object* buffer, int32_t off, int32_t len) {
    int32_t n = 0;
    for (; n < len; n++) {
        int32_t c = m_read____I();
        if (c < 0) break;
        at<int8_t>(buffer, off + n) = int8_t(c);
    }
    return n || !len ? n : -1;
}
int32_t InputStream::m_skipBytes__I__I(int32_t n) {
    int32_t done = 0;
    while (done < n && m_read____I() >= 0) done++;
    return done;
}
void InputStream::m_reset____V() { fail(); }

int32_t ByteArrayInputStream::m_read__AB_I_I__I(lang::Object* buffer, int32_t off, int32_t len) {
    int32_t size = array_length(buffer);
    if (off < 0 || len < 0 || len > size - off) throw_bounds(off);
    int32_t n = std::min(len, data->length - pos);
    if (n <= 0) return len ? -1 : 0;
    std::memcpy(static_cast<Array<int8_t>*>(buffer)->data() + off, data->data() + pos, n);
    pos += n;
    return n;
}
int32_t ByteArrayInputStream::m_skipBytes__I__I(int32_t n) {
    n = std::max<int32_t>(0, std::min(n, data->length - pos));
    pos += n;
    return n;
}

int32_t DataInputStream::need() {
    int32_t c = source()->m_read____I();
    if (c < 0) fail();
    return c;
}
lang::Object* DataInputStream::m_readUTF____String() {
    int length = m_readUnsignedShort____I();
    std::u16string s;
    for (int i = 0; i < length;) {
        int a = need();
        i++;
        if (a < 0x80) s += char16_t(a);
        else if ((a & 0xe0) == 0xc0) {
            int b = need();
            i++;
            s += char16_t((a & 31) << 6 | (b & 63));
        } else {
            int b = need(), c = need();
            i += 2;
            s += char16_t((a & 15) << 12 | (b & 63) << 6 | (c & 63));
        }
    }
    return make_string(s);
}

void ByteArrayOutputStream::put(int32_t byte) {
    if (!data || count == data->length) {
        Array<int8_t>* bigger = new_array_typed<int8_t>(count * 2 + 64);
        if (data) std::memcpy(bigger->data(), data->data(), count);
        data = bigger;
    }
    data->data()[count++] = int8_t(byte);
}
void ByteArrayOutputStream::m_write__AB_I_I__V(lang::Object* b, int32_t off, int32_t len) {
    for (int32_t i = 0; i < len; i++) put(at<int8_t>(b, off + i));
}
lang::Object* ByteArrayOutputStream::m_toByteArray____AB() {
    Array<int8_t>* copy = new_array_typed<int8_t>(count);
    if (count) std::memcpy(copy->data(), data->data(), count);
    return copy;
}

void PrintStream::m_println__String__V(lang::Object* s) {
    std::printf("%s\n", s ? utf8(s).c_str() : "null");
}
}  // namespace io
}  // namespace java
