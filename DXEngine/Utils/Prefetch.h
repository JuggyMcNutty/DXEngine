#pragma once

// A hint to bring the cache line holding p in ahead of its read, for a loop
// over objects scattered in memory (the level's actors): GCC and Clang, which
// every port builds with, have it; MSVC's kept code compiles it to nothing.
#if defined(__GNUC__) || defined(__clang__)
#define DXE_PREFETCH(p) __builtin_prefetch(p)
#else
#define DXE_PREFETCH(p) ((void)(p))
#endif
