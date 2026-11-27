// Small tolerant in-place XML DOM parser for the game's data files.
// Tolerates: multiple/no root elements, comments anywhere, <?xml?>, stray
// mismatched end tags, spaces around '=', unquoted attribute values.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace core {

class Pak;

struct XmlAttr {
    const char* name;
    const char* value;
    XmlAttr* next;
};

struct XmlNode {
    const char* name = "";
    const char* text = "";  // first text chunk, whitespace-trimmed
    XmlAttr* attrs = nullptr;
    XmlNode* child = nullptr;
    XmlNode* next = nullptr;
    XmlNode* parent = nullptr;

    const char* attr(const char* n, const char* def = nullptr) const;
    int attrInt(const char* n, int def = 0) const;
    float attrFloat(const char* n, float def = 0.0f) const;
    bool attrBool(const char* n, bool def = false) const;  // "true"/"1"

    // First child with name (or any child if name == nullptr).
    const XmlNode* first(const char* name = nullptr) const;
    // Next sibling with name (or any if nullptr).
    const XmlNode* nextNamed(const char* name = nullptr) const;
    // Text of first child `name`, or def.
    const char* childText(const char* name, const char* def = nullptr) const;
    int childInt(const char* name, int def = 0) const;
};

class XmlDoc {
public:
    XmlDoc() = default;
    ~XmlDoc();
    XmlDoc(const XmlDoc&) = delete;
    XmlDoc& operator=(const XmlDoc&) = delete;

    // Takes ownership of malloc'd buffer `buf` (len bytes, need not be NUL-terminated).
    bool parse(char* buf, size_t len);
    // Load and parse a PAK data entry.
    bool load(const Pak& pak, const char* name);

    // Synthetic root; its children are the top-level elements. If the file
    // wraps everything in <FTL>, use root()->first("FTL") or ftl().
    const XmlNode* root() const { return &root_; }
    // <FTL> element if present, else the synthetic root.
    const XmlNode* ftl() const;

private:
    void* alloc(size_t n);
    void clear();

    XmlNode root_;
    char* buf_ = nullptr;
    struct Block { Block* next; size_t used, cap; };
    Block* blocks_ = nullptr;
};

bool strEq(const char* a, const char* b);

}  // namespace core
