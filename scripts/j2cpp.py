#!/usr/bin/env python3
"""Converts a J2ME game's .class files into C++ (static recompilation).

Usage: python -I j2cpp.py game.jar outdir

Every reference is a java::Object*; classes are cast where they are used. Each
operand stack slot and local variable becomes a C++ variable per value kind.
The output compiles against the runtime in ../runtime.
"""
import pathlib
import struct
import sys
import zipfile

# Instruction lengths for opcodes with fixed operands (default 1).
LENGTHS = {0x10: 2, 0x11: 3, 0x12: 2, 0x13: 3, 0x14: 3, 0x84: 3, 0xbc: 2, 0xc5: 4, 0xc8: 5, 0xc9: 5, 0xb9: 5, 0xba: 5}
for op in list(range(0x15, 0x1a)) + list(range(0x36, 0x3b)) + [0xa9]:
    LENGTHS[op] = 2
for op in list(range(0x99, 0xa9)) + list(range(0xb2, 0xb9)) + [0xbb, 0xbd, 0xc0, 0xc1, 0xc6, 0xc7]:
    LENGTHS[op] = 3

ACC_PRIVATE, ACC_STATIC, ACC_SYNCHRONIZED, ACC_INTERFACE, ACC_NATIVE, ACC_ABSTRACT = 2, 8, 0x20, 0x200, 0x100, 0x400

CTYPE = {'I': 'int32_t', 'J': 'int64_t', 'F': 'float', 'D': 'double', 'A': 'java::Object*'}
FIELD_CTYPE = {'Z': 'int8_t', 'B': 'int8_t', 'C': 'char16_t', 'S': 'int16_t', 'I': 'int32_t',
               'J': 'int64_t', 'F': 'float', 'D': 'double'}


def kind(desc):
    """Stack kind of a descriptor: I, J, F, D or A."""
    return 'I' if desc in 'ZBCSI' else desc if desc in 'JFD' else 'A'


def split_args(desc):
    args, i = [], 1
    while desc[i] != ')':
        start = i
        while desc[i] == '[':
            i += 1
        i = desc.index(';', i) + 1 if desc[i] == 'L' else i + 1
        args.append(desc[start:i])
    return args, desc[i + 1:]


def type_code(desc):
    if desc[0] == '[':
        return 'A' + type_code(desc[1:])
    if desc[0] == 'L':
        return desc[1:-1].split('/')[-1]
    return desc


def method_name(name, desc):
    args, ret = split_args(desc)
    base = {'<init>': 'init', '<clinit>': 'clinit'}.get(name, 'm_' + name)
    return '%s__%s__%s' % (base, '_'.join(type_code(a) for a in args), type_code(ret))


def field_name(name, desc):
    return 'f_%s__%s' % (name, type_code(desc))


class ClassFile:
    def __init__(self, data):
        self.data = data
        self.pos = 8
        count = self.u2()
        self.cp = [None] * count
        i = 1
        while i < count:
            tag = self.u1()
            if tag == 1:
                n = self.u2()
                self.cp[i] = ('utf', self.data[self.pos:self.pos + n])
                self.pos += n
            elif tag == 3:
                self.cp[i] = ('int', struct.unpack('>i', self.take(4))[0])
            elif tag == 4:
                self.cp[i] = ('float', struct.unpack('>I', self.take(4))[0])
            elif tag == 5:
                self.cp[i] = ('long', struct.unpack('>q', self.take(8))[0])
            elif tag == 6:
                self.cp[i] = ('double', struct.unpack('>Q', self.take(8))[0])
            elif tag in (7, 8):
                self.cp[i] = ('class' if tag == 7 else 'string', self.u2())
            elif tag in (9, 10, 11):
                self.cp[i] = ('ref', self.u2(), self.u2())
            elif tag == 12:
                self.cp[i] = ('nat', self.u2(), self.u2())
            else:
                raise ValueError('constant pool tag %d' % tag)
            i += 2 if tag in (5, 6) else 1
        self.access = self.u2()
        self.name = self.class_name(self.u2())
        sup = self.u2()
        self.super = self.class_name(sup) if sup else None
        self.interfaces = [self.class_name(self.u2()) for _ in range(self.u2())]
        self.fields = [self.member() for _ in range(self.u2())]
        self.methods = [self.member() for _ in range(self.u2())]

    def take(self, n):
        self.pos += n
        return self.data[self.pos - n:self.pos]

    def u1(self):
        return self.take(1)[0]

    def u2(self):
        return struct.unpack('>H', self.take(2))[0]

    def u4(self):
        return struct.unpack('>I', self.take(4))[0]

    def utf(self, i):
        # Modified UTF-8: NUL is C0 80 and surrogates are encoded one by one.
        return self.cp[i][1].replace(b'\xc0\x80', b'\0').decode('utf-8', 'surrogatepass')

    def class_name(self, i):
        return self.utf(self.cp[i][1])

    def ref(self, i):
        _, c, nat = self.cp[i]
        return self.class_name(c), self.utf(self.cp[nat][1]), self.utf(self.cp[nat][2])

    def member(self):
        access, name, desc = self.u2(), self.utf(self.u2()), self.utf(self.u2())
        attrs = {}
        for _ in range(self.u2()):
            key = self.utf(self.u2())
            attrs[key] = self.take(self.u4())
        return {'access': access, 'name': name, 'desc': desc, 'attrs': attrs}


class Program:
    def __init__(self, jar):
        self.classes = {}
        with zipfile.ZipFile(jar) as z:
            for n in z.namelist():
                if n.endswith('.class'):
                    c = ClassFile(z.read(n))
                    self.classes[c.name] = c
        self.strings = []
        self.string_index = {}
        self.external = set()

    def cname(self, name):
        if name.startswith('['):
            return 'java::Object'
        return 'game::' + name if name in self.classes else name.replace('/', '::')

    def order(self):
        """Game classes with every base class before its subclasses."""
        done, out = set(), []

        def visit(n):
            if n in done or n not in self.classes:
                return
            done.add(n)
            c = self.classes[n]
            visit(c.super)
            for i in c.interfaces:
                visit(i)
            out.append(c)
        for n in sorted(self.classes):
            visit(n)
        return out

    def string(self, s):
        if s not in self.string_index:
            self.string_index[s] = len(self.strings)
            self.strings.append(s)
        return 'str_%d' % self.string_index[s]

    def find_method(self, cls, name, desc):
        while cls in self.classes:
            for m in self.classes[cls].methods:
                if m['name'] == name and m['desc'] == desc:
                    return cls, m
            cls = self.classes[cls].super
        return None, None

    def find_field(self, cls, name, desc):
        while cls in self.classes:
            c = self.classes[cls]
            for f in c.fields:
                if f['name'] == name and f['desc'] == desc:
                    return cls
            for i in c.interfaces:
                found = self.find_field(i, name, desc)
                if found:
                    return found
            cls = c.super
        return cls

    def needs_clinit(self, name):
        while name in self.classes:
            if any(m['name'] == '<clinit>' for m in self.classes[name].methods):
                return True
            name = self.classes[name].super
        return False

    def cpp_method(self, cls, m):
        base = method_name(m['name'], m['desc'])
        # A private method must never be overridden by a same-named subclass method.
        if m['access'] & ACC_PRIVATE and not m['access'] & ACC_STATIC and m['name'] != '<init>':
            base += '__p_' + cls
        return base

    def signature(self, m):
        args, ret = split_args(m['desc'])
        return ('void' if ret == 'V' else CTYPE[kind(ret)]), args


class MethodWriter:
    def __init__(self, program, cls, method):
        self.p, self.c, self.m = program, cls, method
        code = method['attrs']['Code']
        length = struct.unpack('>I', code[4:8])[0]
        self.code = code[8:8 + length]
        pos = 8 + length
        n = struct.unpack('>H', code[pos:pos + 2])[0]
        self.handlers = [struct.unpack('>HHHH', code[pos + 2 + 8 * i:pos + 10 + 8 * i]) for i in range(n)]
        self.used = set()
        self.out = []

    def s2(self, at):
        return struct.unpack('>h', self.code[at:at + 2])[0]

    def u2(self, at):
        return struct.unpack('>H', self.code[at:at + 2])[0]

    def s4(self, at):
        return struct.unpack('>i', self.code[at:at + 4])[0]

    def length(self, at):
        op = self.code[at]
        if op == 0xc4:
            return 6 if self.code[at + 1] == 0x84 else 4
        if op == 0xaa:
            base = (at + 4) & ~3
            low, high = self.s4(base + 4), self.s4(base + 8)
            return base + 12 + 4 * (high - low + 1) - at
        if op == 0xab:
            base = (at + 4) & ~3
            return base + 8 + 8 * self.s4(base + 4) - at
        return LENGTHS.get(op, 1)

    def var(self, prefix, index, k):
        name = '%s%d_%s' % (prefix, index, k)
        self.used.add((name, k))
        return name

    def run(self):
        ret, args = self.p.signature(self.m)
        static = self.m['access'] & ACC_STATIC
        entry = []
        slot = 0
        if not static:
            entry.append('%s = self;' % self.var('l', slot, 'A'))
            slot += 1
        for i, a in enumerate(args):
            entry.append('%s = a%d;' % (self.var('l', slot, kind(a)), i))
            slot += 2 if a in 'JD' else 1

        # Which offsets are jumped to, and what is on the stack at each instruction.
        stacks = {0: ()}
        targets = set()
        pending = [0]
        for start, end, handler, _ in self.handlers:
            stacks[handler] = ('A',)
            targets.add(handler)
            pending.append(handler)
        body = {}
        while pending:
            at = pending.pop()
            while at not in body:
                stack = list(stacks[at])
                lines, jumps, falls = self.translate(at, stack)
                body[at] = lines
                for j in jumps:
                    targets.add(j)
                    if j not in stacks:
                        stacks[j] = tuple(stack)
                        pending.append(j)
                    elif stacks[j] != tuple(stack):
                        raise ValueError('stack mismatch in %s.%s' % (self.c.name, self.m['name']))
                if not falls:
                    break
                at += self.length(at)
                if at not in stacks:
                    stacks[at] = tuple(stack)

        lines = []
        for at in sorted(body):
            if at in targets:
                lines.append('L%d: ;' % at)
            if any(s <= at < e for s, e, _, _ in self.handlers):
                lines.append('    pc = %d;' % at)
            lines.extend('    ' + x for x in body[at])

        decls = []
        for name, k in sorted(self.used):
            decls.append('    %s %s = 0;' % (CTYPE[k], name))
        sync = []
        if self.m['access'] & ACC_SYNCHRONIZED:
            lock = 'java::class_lock("%s")' % self.c.name if static else 'self'
            sync.append('    java::Synchronized sync(%s);' % lock)

        text = []
        text.extend(decls)
        text.extend(sync)
        text.extend('    ' + x for x in entry)
        if not self.handlers:
            text.extend(lines)
        else:
            text.append('    int pc = 0, resume = -1;')
            text.append('    java::Object* caught = 0;')
            text.append('    for (;;) {')
            text.append('    try {')
            text.append('    switch (resume) {')
            for h in sorted({h for _, _, h, _ in self.handlers}):
                text.append('    case %d: %s = caught; goto L%d;' % (h, self.var('s', 0, 'A'), h))
            text.append('    default: break;')
            text.append('    }')
            text.extend(lines)
            text.append('    } catch (java::Thrown& t) {')
            for start, end, handler, ctype in self.handlers:
                cond = 'pc >= %d && pc < %d' % (start, end)
                if ctype:
                    cond += ' && dynamic_cast<%s*>(t.object)' % self.p.cname(self.c.class_name(ctype))
                text.append('        if (%s) { caught = t.object; resume = %d; continue; }' % (cond, handler))
            text.append('        throw;')
            text.append('    }')
            text.append('    }')
        if self.handlers:
            # s0_A may have been introduced by the handler switch.
            if not any(d.endswith(' s0_A = 0;') for d in decls):
                text.insert(0, '    java::Object* s0_A = 0;')
        return text

    def translate(self, at, stack):
        """Returns (C++ lines, jump targets, falls through) and updates the stack."""
        code, op, p, c = self.code, self.code[at], self.p, self.c
        out, jumps = [], []

        def push(k, expr):
            out.append('%s = %s;' % (self.var('s', len(stack), k), expr))
            stack.append(k)

        def pop():
            k = stack.pop()
            return self.var('s', len(stack), k)

        def load(index, k):
            push(k, self.var('l', index, k))

        def store(index):
            k = stack[-1]
            v = pop()
            out.append('%s = %s;' % (self.var('l', index, k), v))

        def binary(expr, k=None):
            b = pop()
            a_kind = stack[-1]
            a = pop()
            push(k or a_kind, expr.format(a=a, b=b))

        def unary(expr, k):
            a = pop()
            push(k, expr.format(a=a))

        def branch(cond):
            target = at + self.s2(at + 1)
            jumps.append(target)
            out.append('if (%s) goto L%d;' % (cond, target))

        def shuffle(take, order):
            """Rewrites the top `take` slots; order lists indices into them, bottom first."""
            base = len(stack) - take
            kinds = stack[base:]
            temps = []
            for i, k in enumerate(kinds):
                out.append('%s t%d = %s;' % (CTYPE[k], i, self.var('s', base + i, k)))
                temps.append(k)
            del stack[base:]
            for i in order:
                push(temps[i], 't%d' % i)
            out[:] = ['{ ' + ' '.join(out) + ' }']

        def wide_kind(depth):
            return stack[-depth] in 'JD'

        falls = True
        if op == 0x00:
            pass
        elif op == 0x01:
            push('A', '0')
        elif 0x02 <= op <= 0x08:
            push('I', str(op - 3))
        elif op in (0x09, 0x0a):
            push('J', '%dLL' % (op - 9))
        elif op in (0x0b, 0x0c, 0x0d):
            push('F', '%d.0f' % (op - 0x0b))
        elif op in (0x0e, 0x0f):
            push('D', '%d.0' % (op - 0x0e))
        elif op == 0x10:
            push('I', str(struct.unpack('b', code[at + 1:at + 2])[0]))
        elif op == 0x11:
            push('I', str(self.s2(at + 1)))
        elif op in (0x12, 0x13, 0x14):
            index = code[at + 1] if op == 0x12 else self.u2(at + 1)
            tag, value = c.cp[index][0], c.cp[index][1]
            if tag == 'int':
                push('I', '(int32_t)0x%08xu' % (value & 0xffffffff))
            elif tag == 'long':
                push('J', '(int64_t)0x%016xull' % (value & 0xffffffffffffffff))
            elif tag == 'float':
                push('F', 'java::bits_to_float(0x%08xu)' % value)
            elif tag == 'double':
                push('D', 'java::bits_to_double(0x%016xull)' % value)
            elif tag == 'string':
                push('A', p.string(c.utf(value)))
            else:
                raise ValueError('ldc ' + tag)
        elif 0x15 <= op <= 0x19:
            load(code[at + 1], 'IJFDA'[op - 0x15])
        elif 0x1a <= op <= 0x2d:
            load((op - 0x1a) % 4, 'IJFDA'[(op - 0x1a) // 4])
        elif 0x2e <= op <= 0x35:
            elem, k = [('int32_t', 'I'), ('int64_t', 'J'), ('float', 'F'), ('double', 'D'),
                       ('java::Object*', 'A'), ('int8_t', 'I'), ('char16_t', 'I'), ('int16_t', 'I')][op - 0x2e]
            binary('java::at<%s>({a}, {b})' % elem, k)
        elif 0x36 <= op <= 0x3a:
            store(code[at + 1])
        elif 0x3b <= op <= 0x4e:
            store((op - 0x3b) % 4)
        elif 0x4f <= op <= 0x56:
            elem = ['int32_t', 'int64_t', 'float', 'double', 'java::Object*', 'int8_t', 'char16_t', 'int16_t'][op - 0x4f]
            v = pop()
            i = pop()
            a = pop()
            out.append('java::at<%s>(%s, %s) = (%s)%s;' % (elem, a, i, elem, v))
        elif op == 0x57:
            pop()
        elif op == 0x58:
            if wide_kind(1):
                pop()
            else:
                pop()
                pop()
        elif op == 0x59:
            shuffle(1, [0, 0])
        elif op == 0x5a:
            shuffle(2, [1, 0, 1])
        elif op == 0x5b:
            if wide_kind(2):
                shuffle(2, [1, 0, 1])
            else:
                shuffle(3, [2, 0, 1, 2])
        elif op == 0x5c:
            if wide_kind(1):
                shuffle(1, [0, 0])
            else:
                shuffle(2, [0, 1, 0, 1])
        elif op == 0x5d:
            if wide_kind(1):
                shuffle(2, [1, 0, 1])
            else:
                shuffle(3, [1, 2, 0, 1, 2])
        elif op == 0x5f:
            shuffle(2, [1, 0])
        elif 0x60 <= op <= 0x73:
            operator = '+-*/%'[(op - 0x60) // 4]
            k = 'IJFD'[(op - 0x60) % 4]
            if operator in '/%' and k in 'IJ':
                binary('java::%s({a}, {b})' % ('idiv' if operator == '/' else 'irem'))
            elif operator == '%':
                binary('java::frem({a}, {b})')
            else:
                binary('{a} %s {b}' % operator)
        elif 0x74 <= op <= 0x77:
            unary('-{a}', 'IJFD'[op - 0x74])
        elif 0x78 <= op <= 0x7d:
            k = 'IJ'[(op - 0x78) % 2]
            utype, stype, mask = ('uint32_t', 'int32_t', 31) if k == 'I' else ('uint64_t', 'int64_t', 63)
            shift = (op - 0x78) // 2
            expr = ['(%s)((%s){a} << ({b} & %d))' % (stype, utype, mask),
                    '{a} >> ({b} & %d)' % mask,
                    '(%s)((%s){a} >> ({b} & %d))' % (stype, utype, mask)][shift]
            binary(expr)
        elif 0x7e <= op <= 0x83:
            binary('{a} %s {b}' % '&|^'[(op - 0x7e) // 2])
        elif op == 0x84:
            out.append('%s += %d;' % (self.var('l', code[at + 1], 'I'), struct.unpack('b', code[at + 2:at + 3])[0]))
        elif 0x85 <= op <= 0x93:
            expr, k = {
                0x85: ('(int64_t){a}', 'J'), 0x86: ('(float){a}', 'F'), 0x87: ('(double){a}', 'D'),
                0x88: ('(int32_t){a}', 'I'), 0x89: ('(float){a}', 'F'), 0x8a: ('(double){a}', 'D'),
                0x8b: ('java::to_int({a})', 'I'), 0x8c: ('java::to_long({a})', 'J'), 0x8d: ('(double){a}', 'D'),
                0x8e: ('java::to_int({a})', 'I'), 0x8f: ('java::to_long({a})', 'J'), 0x90: ('(float){a}', 'F'),
                0x91: ('(int32_t)(int8_t){a}', 'I'), 0x92: ('(int32_t)(char16_t){a}', 'I'),
                0x93: ('(int32_t)(int16_t){a}', 'I')}[op]
            unary(expr, k)
        elif op == 0x94:
            binary('({a} > {b}) - ({a} < {b})', 'I')
        elif op in (0x95, 0x97):
            binary('({a} > {b}) ? 1 : ({a} == {b}) ? 0 : -1', 'I')
        elif op in (0x96, 0x98):
            binary('({a} < {b}) ? -1 : ({a} == {b}) ? 0 : 1', 'I')
        elif 0x99 <= op <= 0x9e:
            v = pop()
            branch('%s %s 0' % (v, ['==', '!=', '<', '>=', '>', '<='][op - 0x99]))
        elif 0x9f <= op <= 0xa6:
            b = pop()
            a = pop()
            branch('%s %s %s' % (a, ['==', '!=', '<', '>=', '>', '<=', '==', '!='][op - 0x9f], b))
        elif op in (0xa7, 0xc8):
            target = at + (self.s2(at + 1) if op == 0xa7 else self.s4(at + 1))
            jumps.append(target)
            out.append('goto L%d;' % target)
            falls = False
        elif op in (0xaa, 0xab):
            v = pop()
            base = (at + 4) & ~3
            default = at + self.s4(base)
            if op == 0xaa:
                low, high = self.s4(base + 4), self.s4(base + 8)
                cases = [(low + i, at + self.s4(base + 12 + 4 * i)) for i in range(high - low + 1)]
            else:
                cases = [(self.s4(base + 8 + 8 * i), at + self.s4(base + 12 + 8 * i)) for i in range(self.s4(base + 4))]
            out.append('switch (%s) {' % v)
            for key, target in cases:
                jumps.append(target)
                out.append('case %d: goto L%d;' % (key, target))
            jumps.append(default)
            out.append('default: goto L%d;' % default)
            out.append('}')
            falls = False
        elif 0xac <= op <= 0xb0:
            out.append('return %s;' % pop())
            falls = False
        elif op == 0xb1:
            out.append('return;')
            falls = False
        elif 0xb2 <= op <= 0xb5:
            cls, name, desc = c.ref(self.u2(at + 1))
            owner = p.find_field(cls, name, desc)
            if owner not in p.classes:
                p.external.add(('field', owner, name, desc))
            field = '%s::%s' % (p.cname(owner), field_name(name, desc))
            k = kind(desc)
            if op in (0xb2, 0xb3) and owner != c.name and p.needs_clinit(owner):
                out.append('%s::init_class();' % p.cname(owner))
            cast = '' if k == 'A' else '(%s)' % FIELD_CTYPE[desc]
            if op == 0xb2:
                push(k, field)
            elif op == 0xb3:
                out.append('%s = %s%s;' % (field, cast, pop()))
            elif op == 0xb4:
                obj = pop()
                push(k, 'java::obj<%s>(%s)->%s' % (p.cname(owner), obj, field_name(name, desc)))
            else:
                v = pop()
                obj = pop()
                out.append('java::obj<%s>(%s)->%s = %s%s;' % (p.cname(owner), obj, field_name(name, desc), cast, v))
        elif 0xb6 <= op <= 0xb9:
            cls, name, desc = c.ref(self.u2(at + 1))
            args, ret = split_args(desc)
            values = [pop() for _ in args][::-1]
            obj = None if op == 0xb8 else pop()
            owner, method = p.find_method(cls, name, desc)
            if method is not None:
                target = p.cpp_method(owner, method)
                if op == 0xb8:
                    if owner != c.name and p.needs_clinit(owner):
                        out.append('%s::init_class();' % p.cname(owner))
                    call = '%s::%s' % (p.cname(owner), target)
                elif op == 0xb7 or method['access'] & ACC_PRIVATE:
                    call = 'java::obj<%s>(%s)->%s::%s' % (p.cname(owner), obj, p.cname(owner), target)
                else:
                    call = 'java::obj<%s>(%s)->%s' % (p.cname(cls), obj, target)
            else:
                # A method of the runtime library, possibly inherited by a game class.
                target = method_name(name, desc)
                base = cls
                while base in p.classes and name != '<init>':
                    base = p.classes[base].super
                if base.startswith('['):
                    base = 'java/lang/Object'
                p.external.add(('method', base, name, desc))
                if op == 0xb8:
                    call = '%s::%s' % (p.cname(base), target)
                elif op == 0xb7:
                    call = 'java::obj<%s>(%s)->%s::%s' % (p.cname(base), obj, p.cname(base), target)
                else:
                    call = 'java::obj<%s>(%s)->%s' % (p.cname(base), obj, target)
            expr = '%s(%s)' % (call, ', '.join(values))
            if ret == 'V':
                out.append(expr + ';')
            else:
                push(kind(ret), expr)
        elif op == 0xbb:
            name = c.class_name(self.u2(at + 1))
            if name in p.classes and name != c.name and p.needs_clinit(name):
                out.append('%s::init_class();' % p.cname(name))
            if name not in p.classes:
                p.external.add(('new', name, '', ''))
            push('A', 'java::make<%s>()' % p.cname(name))
        elif op == 0xbc:
            elem = {4: 'int8_t', 5: 'char16_t', 6: 'float', 7: 'double', 8: 'int8_t', 9: 'int16_t',
                    10: 'int32_t', 11: 'int64_t'}[code[at + 1]]
            unary('java::new_array<%s>({a})' % elem, 'A')
        elif op == 0xbd:
            unary('java::new_array<java::Object*>({a})', 'A')
        elif op == 0xbe:
            unary('java::array_length({a})', 'I')
        elif op == 0xbf:
            out.append('java::throw_object(%s);' % pop())
            falls = False
        elif op == 0xc0:
            name = c.class_name(self.u2(at + 1))
            v = self.var('s', len(stack) - 1, 'A')
            if name.startswith('['):
                pass
            else:
                out.append('java::checkcast<%s>(%s);' % (p.cname(name), v))
        elif op == 0xc1:
            name = c.class_name(self.u2(at + 1))
            unary('dynamic_cast<%s*>({a}) != 0' % p.cname(name), 'I')
        elif op in (0xc2, 0xc3):
            out.append('java::monitor_%s(%s);' % ('enter' if op == 0xc2 else 'exit', pop()))
        elif op == 0xc4:
            sub = code[at + 1]
            index = self.u2(at + 2)
            if sub == 0x84:
                out.append('%s += %d;' % (self.var('l', index, 'I'), self.s2(at + 4)))
            elif 0x15 <= sub <= 0x19:
                load(index, 'IJFDA'[sub - 0x15])
            elif 0x36 <= sub <= 0x3a:
                store(index)
            else:
                raise ValueError('wide %02x' % sub)
        elif op in (0xc6, 0xc7):
            v = pop()
            branch('%s %s 0' % (v, '==' if op == 0xc6 else '!='))
        else:
            raise ValueError('opcode %02x in %s.%s' % (op, c.name, self.m['name']))
        return out, jumps, falls


def declare(p, c):
    bases = []
    sup = c.super
    if not c.access & ACC_INTERFACE:
        bases.append('public ' + p.cname(sup))
    bases += ['public ' + p.cname(i) for i in c.interfaces]
    out = ['struct %s%s {' % (c.name, ' : ' + ', '.join(bases) if bases else '')]
    for f in c.fields:
        ctype = 'java::Object*' if kind(f['desc']) == 'A' else FIELD_CTYPE[f['desc']]
        out.append('    %s%s %s{};' % ('inline static ' if f['access'] & ACC_STATIC else '', ctype,
                                        field_name(f['name'], f['desc'])))
    for m in c.methods:
        ret, args = p.signature(m)
        params = ', '.join(CTYPE[kind(a)] for a in args)
        name = p.cpp_method(c.name, m)
        if m['name'] == '<clinit>':
            continue
        if m['access'] & ACC_STATIC:
            out.append('    static %s %s(%s);' % (ret, name, params))
        elif m['name'] == '<init>' or m['access'] & ACC_PRIVATE:
            out.append('    %s %s(%s);' % (ret, name, params))
        else:
            pure = ' = 0' if m['access'] & ACC_ABSTRACT else ''
            out.append('    virtual %s %s(%s)%s;' % (ret, name, params, pure))
    if p.needs_clinit(c.name):
        out.append('    static void init_class();')
    out.append('};')
    return out


def define(p, c):
    out = []
    for m in c.methods:
        if 'Code' not in m['attrs']:
            continue
        ret, args = p.signature(m)
        name = p.cpp_method(c.name, m)
        params = ', '.join('%s a%d' % (CTYPE[kind(a)], i) for i, a in enumerate(args))
        body = MethodWriter(p, c, m).run()
        if m['name'] == '<clinit>':
            continue
        out.append('%s %s::%s(%s) {' % (ret, c.name, name, params))
        if not m['access'] & ACC_STATIC:
            out.append('    java::Object* const self = this;')
        out.extend(body)
        out.append('}')
        out.append('')
    if p.needs_clinit(c.name):
        out.append('void %s::init_class() {' % c.name)
        out.append('    static bool started = false;')
        out.append('    if (started) return;')
        out.append('    started = true;')
        if c.super in p.classes and p.needs_clinit(c.super):
            out.append('    %s::init_class();' % p.cname(c.super))
        for m in c.methods:
            if m['name'] == '<clinit>':
                out.append('    clinit_body();')
        out.append('}')
        for m in c.methods:
            if m['name'] == '<clinit>':
                body = MethodWriter(p, c, m).run()
                out[:0] = ['static void clinit_body_%s();' % c.name]
                out = [x.replace('    clinit_body();', '    clinit_body_%s();' % c.name) for x in out]
                out.append('static void clinit_body_%s() {' % c.name)
                out.extend(body)
                out.append('}')
    return out


def main():
    jar, outdir = sys.argv[1], pathlib.Path(sys.argv[2])
    outdir.mkdir(parents=True, exist_ok=True)
    p = Program(jar)
    classes = p.order()

    bodies = {}
    for c in classes:
        bodies[c.name] = define(p, c)

    header = ['// Generated by j2cpp.py from the game jar. Do not edit or commit.',
              '#pragma once', '#include "midp.h"', '', 'namespace game {']
    header += ['struct %s;' % c.name for c in classes]
    for c in classes:
        header.append('')
        header += declare(p, c)
    header += ['', 'void init_strings();', 'void register_roots();', 'java::Object* new_midlet();', '}']
    (outdir / 'game.h').write_text('\n'.join(header) + '\n', encoding='utf-8')

    strings = ['extern java::Object* str_%d;' % i for i in range(len(p.strings))]
    for c in classes:
        text = ['// Generated by j2cpp.py. Do not edit or commit.', '#include "game.h"', '', 'namespace game {']
        text += strings + [''] + bodies[c.name] + ['}']
        (outdir / ('cls_%s_.cpp' % c.name)).write_text('\n'.join(text) + '\n', encoding='utf-8')

    text = ['// Generated by j2cpp.py. Do not edit or commit.', '#include "game.h"', '', 'namespace game {']
    text += ['java::Object* str_%d;' % i for i in range(len(p.strings))]
    text.append('void init_strings() {')
    for i, s in enumerate(p.strings):
        units = s.encode('utf-16-le', 'surrogatepass')
        values = ','.join(str(units[j] | units[j + 1] << 8) for j in range(0, len(units), 2))
        text.append('    { static const char16_t d[] = {%s}; str_%d = java::literal(d, %d); }'
                    % (values + ',0' if values else '0', i, len(units) // 2))
    text.append('}')
    text.append('void register_roots() {')
    text += ['    java::add_root(&str_%d);' % i for i in range(len(p.strings))]
    for c in classes:
        for f in c.fields:
            if f['access'] & ACC_STATIC and kind(f['desc']) == 'A':
                text.append('    java::add_root(&%s::%s);' % (c.name, field_name(f['name'], f['desc'])))
    text.append('}')
    midlet = next(c.name for c in classes if c.super == 'javax/microedition/midlet/MIDlet')
    text.append('java::Object* new_midlet() {')
    text.append('    java::Object* m = java::make<%s>();' % midlet)
    text.append('    java::obj<%s>(m)->init____V();' % midlet)
    text.append('    return m;')
    text.append('}')
    text.append('}')
    (outdir / 'game.cpp').write_text('\n'.join(text) + '\n', encoding='utf-8')

    refs = sorted(p.external)
    (outdir / 'external.txt').write_text(''.join('%s %s %s %s\n' % r for r in refs))
    print('%d classes, %d strings, %d runtime references' % (len(classes), len(p.strings), len(refs)))


if __name__ == '__main__':
    main()
