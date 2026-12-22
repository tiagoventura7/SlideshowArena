#pragma once
#include <FFGLSDK.h>

namespace ssa
{
/// Compiles and links a vertex + fragment shader. Logs errors. Returns 0 on failure.
GLuint BuildProgram( const char* name, const char* vs, const char* fs );

/// A colour texture with its framebuffer.
struct RenderTarget
{
	GLuint fbo = 0, tex = 0;
	int w = 0, h = 0;
	GLenum format = GL_RGBA8;

	bool Ensure( int width, int height, GLenum internalFormat );
	void Release();
};

}// namespace ssa
