#pragma once
#include <opxy/types.hpp>

namespace fxiii {
using opxy::u32;
struct State {
    const char* effect; // stable stock catalog name, never the build's row number
    bool enabled;
    u32 values[4]; // exact Q31 encoder values
};
State snapshot();
extern void* pendingProject;
extern State pendingState;
}
