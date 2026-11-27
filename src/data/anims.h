// Animation sheets and animations from data/animations.xml + data/dlcAnimations.xml.
#pragma once
#include <string>
#include <unordered_map>

namespace core { class Pak; }

namespace data {

struct AnimSheet {
    std::string path;  // "img/<file>"
    int w = 0, h = 0, fw = 0, fh = 0;  // original pixels
};

struct Anim {
    std::string sheet;
    int length = 1, x = 0, y = 0;  // frames, start column, row
    float time = 1.0f;             // seconds per loop
};

class AnimDb {
public:
    bool load(const core::Pak& pak);
    const AnimSheet* sheet(const char* name) const;
    const Anim* anim(const char* name) const;

private:
    std::unordered_map<std::string, AnimSheet> sheets_;
    std::unordered_map<std::string, Anim> anims_;
};

}  // namespace data
