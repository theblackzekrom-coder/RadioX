// The shader compile test uses ReShade's command-line compiler without its
// SPIR-V and DXIL back ends, which need extra dependencies.

#include "effect_codegen.hpp"

reshadefx::codegen *reshadefx::create_codegen_spirv(bool, bool, bool, bool, bool) { return nullptr; }
reshadefx::codegen *reshadefx::create_codegen_dxil(unsigned int, bool, bool, int) { return nullptr; }
