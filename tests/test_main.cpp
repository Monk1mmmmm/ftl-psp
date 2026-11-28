// Minimal dependency-free test runner.
#include <stdio.h>

#include <stdlib.h>
#include <string.h>

#include "core/rng.h"
#include "core/xml.h"

int g_fail = 0, g_pass = 0;
void testSim();
void testCombat();
void testRun();
void testMeta();
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (cond) ++g_pass;                                               \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static void testPcgReference() {
    // Reference values from pcg32-demo with srandom(42, 54).
    core::Rng r(42, 54);
    const uint32_t expect[] = {0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b, 0xcbed606e};
    for (uint32_t e : expect) CHECK(r.next() == e);
}

static void testRange() {
    core::Rng r(1, 1);
    for (int i = 0; i < 10000; ++i) {
        int v = r.range(-3, 5);
        CHECK(v >= -3 && v <= 5);
    }
    CHECK(r.below(1) == 0);
}

static core::XmlDoc* parseStr(core::XmlDoc& d, const char* src) {
    size_t n = strlen(src);
    char* b = static_cast<char*>(malloc(n));
    memcpy(b, src, n);
    d.parse(b, n);
    return &d;
}

static void testXml() {
    core::XmlDoc d;
    parseStr(d,
             "\xEF\xBB\xBF<?xml version=\"1.0\"?>\n<!-- c <x> -->\n<FTL>\n"
             "<a x=\"1\" y= \"-2\" flag=true>  hello &amp; bye  </a>\n"
             "<!-- <a x=\"9\"/> commented out -->\n"
             "<b><c n='q'/><c n=\"r\">t</c></b>\n"
             "<bad><inner>v</bad>\n"  // missing </inner>
             "</stray>\n"
             "<after/>\n"
             "</FTL>\n<second k=\"v\"/>");
    const core::XmlNode* f = d.ftl();
    CHECK(core::strEq(f->name, "FTL"));
    const core::XmlNode* a = f->first("a");
    CHECK(a && a->attrInt("x") == 1 && a->attrInt("y") == -2 && a->attrBool("flag"));
    CHECK(a && core::strEq(a->text, "hello & bye"));
    CHECK(a && !a->nextNamed("a"));  // commented-out duplicate ignored
    const core::XmlNode* b = f->first("b");
    const core::XmlNode* c = b ? b->first("c") : nullptr;
    CHECK(c && core::strEq(c->attr("n"), "q"));
    CHECK(c && c->nextNamed("c") && core::strEq(c->nextNamed("c")->text, "t"));
    const core::XmlNode* bad = f->first("bad");
    CHECK(bad && bad->first("inner") && core::strEq(bad->childText("inner"), "v"));
    CHECK(f->first("after") != nullptr);
    CHECK(d.root()->first("second") && core::strEq(d.root()->first("second")->attr("k"), "v"));
}

int main() {
    testXml();
    testSim();
    testCombat();
    testRun();
    testMeta();
    testPcgReference();
    testRange();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
