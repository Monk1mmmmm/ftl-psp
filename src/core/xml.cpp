#include "core/xml.h"

#include <stdlib.h>
#include <string.h>

#include "core/pak.h"
#include "platform/platform.h"

namespace core {

bool strEq(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool isNameChar(char c) {
    return c && !isSpace(c) && c != '>' && c != '/' && c != '=' && c != '<' && c != '"' && c != '\'';
}

// Decode entities in place; returns end pointer.
char* findStr(char* s, const char* pat) {
    size_t n = strlen(pat);
    for (; *s; ++s)
        if (*s == pat[0] && strncmp(s, pat, n) == 0) return s;
    return nullptr;
}

char* decodeEntities(char* s) {
    char* w = s;
    for (char* r = s; *r;) {
        if (*r != '&') {
            *w++ = *r++;
            continue;
        }
        char* semi = strchr(r, ';');
        if (!semi || semi - r > 8) {
            *w++ = *r++;
            continue;
        }
        size_t n = size_t(semi - r - 1);
        const char* e = r + 1;
        unsigned cp = 0;
        if (n == 3 && !strncmp(e, "amp", 3)) cp = '&';
        else if (n == 2 && !strncmp(e, "lt", 2)) cp = '<';
        else if (n == 2 && !strncmp(e, "gt", 2)) cp = '>';
        else if (n == 4 && !strncmp(e, "quot", 4)) cp = '"';
        else if (n == 4 && !strncmp(e, "apos", 4)) cp = '\'';
        else if (e[0] == '#') cp = unsigned(e[1] == 'x' ? strtoul(e + 2, nullptr, 16) : strtoul(e + 1, nullptr, 10));
        if (!cp) {
            *w++ = *r++;
            continue;
        }
        // UTF-8 encode
        if (cp < 0x80) *w++ = char(cp);
        else if (cp < 0x800) { *w++ = char(0xC0 | (cp >> 6)); *w++ = char(0x80 | (cp & 0x3F)); }
        else { *w++ = char(0xE0 | (cp >> 12)); *w++ = char(0x80 | ((cp >> 6) & 0x3F)); *w++ = char(0x80 | (cp & 0x3F)); }
        r = semi + 1;
    }
    *w = 0;
    return w;
}

}  // namespace

const char* XmlNode::attr(const char* n, const char* def) const {
    for (XmlAttr* a = attrs; a; a = a->next)
        if (strcmp(a->name, n) == 0) return a->value;
    return def;
}
int XmlNode::attrInt(const char* n, int def) const {
    const char* v = attr(n);
    return v && *v ? int(strtol(v, nullptr, 10)) : def;
}
float XmlNode::attrFloat(const char* n, float def) const {
    const char* v = attr(n);
    return v && *v ? strtof(v, nullptr) : def;
}
bool XmlNode::attrBool(const char* n, bool def) const {
    const char* v = attr(n);
    if (!v) return def;
    return strcmp(v, "true") == 0 || strcmp(v, "1") == 0;
}
const XmlNode* XmlNode::first(const char* n) const {
    for (const XmlNode* c = child; c; c = c->next)
        if (!n || strcmp(c->name, n) == 0) return c;
    return nullptr;
}
const XmlNode* XmlNode::nextNamed(const char* n) const {
    for (const XmlNode* c = next; c; c = c->next)
        if (!n || strcmp(c->name, n) == 0) return c;
    return nullptr;
}
const char* XmlNode::childText(const char* n, const char* def) const {
    const XmlNode* c = first(n);
    return c ? c->text : def;
}
int XmlNode::childInt(const char* n, int def) const {
    const char* t = childText(n);
    return t && *t ? int(strtol(t, nullptr, 10)) : def;
}

XmlDoc::~XmlDoc() { clear(); }

void XmlDoc::clear() {
    free(buf_);
    buf_ = nullptr;
    while (blocks_) {
        Block* n = blocks_->next;
        free(blocks_);
        blocks_ = n;
    }
    root_ = XmlNode{};
}

void* XmlDoc::alloc(size_t n) {
    n = (n + 7) & ~size_t(7);
    if (!blocks_ || blocks_->used + n > blocks_->cap) {
        size_t cap = n > 32768 ? n : 32768;
        Block* b = static_cast<Block*>(malloc(sizeof(Block) + cap));
        if (!b) return nullptr;
        b->next = blocks_;
        b->used = 0;
        b->cap = cap;
        blocks_ = b;
    }
    void* p = reinterpret_cast<char*>(blocks_ + 1) + blocks_->used;
    blocks_->used += n;
    return p;
}

const XmlNode* XmlDoc::ftl() const {
    const XmlNode* f = root_.first("FTL");
    return f ? f : &root_;
}

bool XmlDoc::load(const Pak& pak, const char* name) {
    const PakEntry* e = pak.find(name);
    if (!e) {
        plat::log("xml: missing %s", name);
        return false;
    }
    char* buf = static_cast<char*>(malloc(e->rawSize + 1));
    if (!buf || !pak.read(*e, buf)) {
        free(buf);
        return false;
    }
    return parse(buf, e->rawSize);
}

bool XmlDoc::parse(char* buf, size_t len) {
    clear();
    char* nb = static_cast<char*>(realloc(buf, len + 1));
    if (!nb) {
        free(buf);
        return false;
    }
    buf_ = nb;
    buf_[len] = 0;
    root_.name = "#root";
    XmlNode* cur = &root_;
    XmlNode* lastChild[64] = {};
    int depth = 0;
    char* p = buf_;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;

    while (*p) {
        if (*p != '<') {
            char* start = p;
            while (*p && *p != '<') ++p;
            if (!*cur->text && cur != &root_) {
                char* a = start;
                char* b = p;
                while (a < b && isSpace(*a)) ++a;
                while (b > a && isSpace(b[-1])) --b;
                if (b > a) {  // copy into arena: the buffer byte after the text is the next '<'
                    char* t = static_cast<char*>(alloc(size_t(b - a) + 1));
                    if (!t) return false;
                    memcpy(t, a, size_t(b - a));
                    t[b - a] = 0;
                    decodeEntities(t);
                    cur->text = t;
                }
            }
            continue;
        }
        // p at '<'
        if (!strncmp(p, "<!--", 4)) {
            char* e = findStr(p + 4, "-->");
            p = e ? e + 3 : p + strlen(p);
            continue;
        }
        if (!strncmp(p, "<![CDATA[", 9)) {
            char* s = p + 9;
            char* e = findStr(s, "]]>");
            if (!e) break;
            *e = 0;
            if (!*cur->text) cur->text = s;
            p = e + 3;
            continue;
        }
        if (p[1] == '?' || p[1] == '!') {
            char* e = strchr(p, '>');
            p = e ? e + 1 : p + strlen(p);
            continue;
        }
        if (p[1] == '/') {
            char* nameStart = p + 2;
            char* e = nameStart;
            while (isNameChar(*e)) ++e;
            char* gt = strchr(e, '>');
            *e = 0;
            // pop to matching open tag; ignore stray end tags
            int d = depth;
            XmlNode* n = cur;
            while (d > 0 && strcmp(n->name, nameStart) != 0) {
                n = n->parent;
                --d;
            }
            if (d > 0) {
                cur = n->parent;
                depth = d - 1;
            }
            p = gt ? gt + 1 : p + strlen(p);
            continue;
        }
        // start tag
        char* nameStart = p + 1;
        char* e = nameStart;
        while (isNameChar(*e)) ++e;
        if (e == nameStart) {  // lone '<'
            ++p;
            continue;
        }
        XmlNode* node = static_cast<XmlNode*>(alloc(sizeof(XmlNode)));
        if (!node) return false;
        *node = XmlNode{};
        node->parent = cur;
        if (depth < 64 && lastChild[depth] && lastChild[depth]->parent == cur) lastChild[depth]->next = node;
        else if (!cur->child) cur->child = node;
        else {  // fallback: append by walking
            XmlNode* c = cur->child;
            while (c->next) c = c->next;
            c->next = node;
        }
        if (depth < 64) lastChild[depth] = node;

        char* q = e;
        XmlAttr* lastAttr = nullptr;
        bool selfClose = false;
        // terminate name later (q may point at space or '>' or '/')
        for (;;) {
            while (isSpace(*q)) ++q;
            if (!*q) break;
            if (*q == '>') { ++q; break; }
            if (*q == '/' && q[1] == '>') { selfClose = true; q += 2; break; }
            if (*q == '/') { ++q; continue; }
            char* an = q;
            while (isNameChar(*q)) ++q;
            char* anEnd = q;
            if (an == anEnd) { ++q; continue; }
            while (isSpace(*q)) ++q;
            char* val = nullptr;
            if (*q == '=') {
                ++q;
                while (isSpace(*q)) ++q;
                if (*q == '"' || *q == '\'') {
                    char quote = *q++;
                    val = q;
                    while (*q && *q != quote) ++q;
                    if (*q) *q++ = 0;
                } else {
                    val = q;
                    while (*q && !isSpace(*q) && *q != '>' && !(q[0] == '/' && q[1] == '>')) ++q;
                    if (*q == '>' ) { *q = 0; ++q; *anEnd = 0; goto addAttrAndClose; }
                    if (*q) *q++ = 0;
                }
            }
            *anEnd = 0;
            {
                XmlAttr* a = static_cast<XmlAttr*>(alloc(sizeof(XmlAttr)));
                if (!a) return false;
                a->name = an;
                a->value = val ? val : "";
                if (val) decodeEntities(val);
                a->next = nullptr;
                if (lastAttr) lastAttr->next = a;
                else node->attrs = a;
                lastAttr = a;
            }
            continue;
        addAttrAndClose: {
                XmlAttr* a = static_cast<XmlAttr*>(alloc(sizeof(XmlAttr)));
                if (!a) return false;
                a->name = an;
                a->value = val;
                decodeEntities(val);
                a->next = nullptr;
                if (lastAttr) lastAttr->next = a;
                else node->attrs = a;
                lastAttr = a;
                break;
            }
        }
        *e = 0;  // terminate element name (safe: char at e was space, '>' or '/')
        node->name = nameStart;
        p = q;
        if (!selfClose) {
            cur = node;
            ++depth;
            if (depth < 64) lastChild[depth] = nullptr;
        }
    }
    return true;
}

}  // namespace core
