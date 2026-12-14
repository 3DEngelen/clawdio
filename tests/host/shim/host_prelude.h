#pragma once
// Force-included into every host display translation unit (-include).
// The gauge uses atan2f; libm implementations differ in the last bit, which
// could flip a pixel on a ring edge and make a golden file depend on the C
// library. Route it to a pure-arithmetic version so renders are bit-identical
// on every compiler and platform. <cmath> comes first so the macro does not
// touch the library's own declarations.
#include <cmath>
#include <math.h>
float host_atan2f(float y, float x);
#define atan2f host_atan2f
