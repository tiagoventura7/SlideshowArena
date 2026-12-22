#include "GLUtil.h"
#include "Platform.h"
#include <vector>

namespace ssa
{
static GLuint Compile( const char* name, GLenum type, const char* src )
{
	GLuint s = glCreateShader( type );
	glShaderSource( s, 1, &src, nullptr );
	glCompileShader( s );
	GLint ok = 0;
	glGetShaderiv( s, GL_COMPILE_STATUS, &ok );
	if( !ok )
	{
		GLint len = 0;
		glGetShaderiv( s, GL_INFO_LOG_LENGTH, &len );
		std::vector< char > log( (size_t)len + 1, 0 );
		glGetShaderInfoLog( s, len, nullptr, log.data() );
		Log( "shader %s (%s) failed:\n%s", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log.data() );
		glDeleteShader( s );
		return 0;
	}
	return s;
}

GLuint BuildProgram( const char* name, const char* vs, const char* fs )
{
	GLuint v = Compile( name, GL_VERTEX_SHADER, vs );
	GLuint f = Compile( name, GL_FRAGMENT_SHADER, fs );
	if( !v || !f )
	{
		if( v )
			glDeleteShader( v );
		if( f )
			glDeleteShader( f );
		return 0;
	}
	GLuint p = glCreateProgram();
	glAttachShader( p, v );
	glAttachShader( p, f );
	glLinkProgram( p );
	glDeleteShader( v );
	glDeleteShader( f );
	GLint ok = 0;
	glGetProgramiv( p, GL_LINK_STATUS, &ok );
	if( !ok )
	{
		GLint len = 0;
		glGetProgramiv( p, GL_INFO_LOG_LENGTH, &len );
		std::vector< char > log( (size_t)len + 1, 0 );
		glGetProgramInfoLog( p, len, nullptr, log.data() );
		Log( "program %s link failed:\n%s", name, log.data() );
		glDeleteProgram( p );
		return 0;
	}
	return p;
}

bool RenderTarget::Ensure( int width, int height, GLenum internalFormat )
{
	if( width < 1 )
		width = 1;
	if( height < 1 )
		height = 1;
	if( fbo && w == width && h == height && format == internalFormat )
		return true;
	Release();
	w      = width;
	h      = height;
	format = internalFormat;
	glGenTextures( 1, &tex );
	glBindTexture( GL_TEXTURE_2D, tex );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	GLenum type = internalFormat == GL_RGBA16F ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
	glTexImage2D( GL_TEXTURE_2D, 0, (GLint)internalFormat, w, h, 0, GL_RGBA, type, nullptr );
	glBindTexture( GL_TEXTURE_2D, 0 );
	glGenFramebuffers( 1, &fbo );
	glBindFramebuffer( GL_FRAMEBUFFER, fbo );
	glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0 );
	GLenum st = glCheckFramebufferStatus( GL_FRAMEBUFFER );
	glBindFramebuffer( GL_FRAMEBUFFER, 0 );
	if( st != GL_FRAMEBUFFER_COMPLETE )
	{
		Log( "framebuffer incomplete 0x%x (%dx%d)", st, w, h );
		Release();
		return false;
	}
	return true;
}

void RenderTarget::Release()
{
	if( fbo )
		glDeleteFramebuffers( 1, &fbo );
	if( tex )
		glDeleteTextures( 1, &tex );
	fbo = tex = 0;
	w = h = 0;
}

}// namespace ssa
