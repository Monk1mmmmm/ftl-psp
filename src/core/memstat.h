// Heap measurement (RAM profiling for smaller PSP models). Tracks the heap in use per frame,
// the peak per scene and named sizes (caches), and logs new peaks. See docs/memory.md.
#pragma once
#include <stdint.h>

namespace core {
namespace mem {

using SizeFn = uint32_t (*)(const void* ctx);

// A named size reported with every peak (e.g. the texture cache). Up to 8.
void addSource(const char* name, SizeFn fn, const void* ctx);
// Current scene label (a string literal). Peaks are kept per scene.
void setScene(const char* scene);
// Logs the heap in use now and the change since the last checkpoint.
void checkpoint(const char* what);
// Once per frame: samples the heap, logs new peaks in 256 KB steps.
void tick();
// Logs the peak of every scene seen and the overall peak.
void report();
uint32_t peak();

}  // namespace mem
}  // namespace core
