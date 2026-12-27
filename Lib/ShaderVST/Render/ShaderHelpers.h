#pragma once

// Building blocks for the scenes' shaders, called from ShaderProgram::define() or
// ComputeProgram::define(). Colours are linear light; above 1 they bloom.

#include "Shaders/Bands.h"
#include "Shaders/Colour.h"
#include "Shaders/Noise.h"
#include "Shaders/Screen.h"
#include "Shaders/Shapes.h"
