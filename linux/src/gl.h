// Dropocalypse for Linux - OpenGL 3.3 core declarations.
// libGL on Linux (Mesa, NVIDIA) exports every core function, so the prototypes from glext.h are
// enough: no loader library is needed.
//
// The web version (web/) compiles the same renderer with Emscripten against WebGL 2.
#pragma once

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
// WebGL has no "clamp to border". Textures clamp to the edge instead, and the shaders fade the
// last half texel to nothing themselves (the GL_ES branches in shaders.h).
#define GL_CLAMP_TO_BORDER GL_CLAMP_TO_EDGE
#define GL_TEXTURE_BORDER_COLOR 0x1004
#define glTexParameterfv(target, name, value) ((void)(value))
#else
#ifndef GL_GLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES 1
#endif
#include <GL/gl.h>
#include <GL/glext.h>
#endif
