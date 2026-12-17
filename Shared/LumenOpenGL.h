#pragma once
// macOS CGL peer of the window-system bindings in XR_KHR_opengl_enable.
// This is private to Lumen. Enable XR_KHR_opengl_enable, and verify that
// XR_LUMEN_opengl_cgl is advertised before chaining this struct.
#include <openxr/openxr.h>
#include <OpenGL/CGLTypes.h>

#define XR_LUMEN_OPENGL_CGL_EXTENSION_NAME "XR_LUMEN_opengl_cgl"
#define XR_LUMEN_opengl_cgl_SPEC_VERSION 1
#define XR_TYPE_GRAPHICS_BINDING_OPENGL_CGL_LUMEN ((XrStructureType)1992013000)
typedef struct XrGraphicsBindingOpenGLCGLLUMEN {
    XrStructureType type;
    const void* next;
    CGLContextObj context;
} XrGraphicsBindingOpenGLCGLLUMEN;
