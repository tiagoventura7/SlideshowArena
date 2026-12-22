#pragma once

// one triangle that covers the target; vPos = pixel position, y down, origin top left
static const char* kFullVS = R"(#version 410 core
uniform vec2 uTarget;
out vec2 vPos;
void main()
{
	vec2 p      = vec2( ( gl_VertexID << 1 ) & 2, gl_VertexID & 2 );
	vPos        = vec2( p.x, 1.0 - p.y ) * uTarget;
	gl_Position = vec4( p * 2.0 - 1.0, 0.0, 1.0 );
}
)";

// one file inside the slideshow's frame: aspect and size (uDraw), mirror, free rotation around the centre
static const char* kSlideFS = R"(#version 410 core
uniform vec2 uTarget;
uniform vec2 uDraw;      // size of the picture in frame pixels
uniform vec2 uRot;       // cos, sin
uniform vec2 uFlip;      // -1 = mirrored
uniform int uQuarter;    // quarter turns stored in the video file
uniform int uMode;       // 0 RGBA premultiplied, 1 NV12
uniform int uBt709;
uniform int uFullRange;
uniform float uBackground;// alpha of the black behind the picture
uniform sampler2D uTex0;
uniform sampler2D uTex1;
in vec2 vPos;
out vec4 fragColor;
float inside( vec2 p, vec2 size )
{
	vec2 d = clamp( size * 0.5 - abs( p ) + 0.5, 0.0, 1.0 );
	return d.x * d.y;
}
void main()
{
	vec2 c = vPos - uTarget * 0.5;
	vec2 p = vec2( uRot.x * c.x + uRot.y * c.y, -uRot.y * c.x + uRot.x * c.y );
	// the frame cuts the picture before it is turned, as in Multi-Monitor Player
	float cover = inside( p, uDraw ) * ( uRot.x > 0.99999 ? 1.0 : inside( p, uTarget ) );
	vec2 uv     = clamp( p / uDraw, -0.5, 0.5 ) * uFlip;
	if( uQuarter == 1 )
		uv = vec2( uv.y, -uv.x );
	else if( uQuarter == 2 )
		uv = -uv;
	else if( uQuarter == 3 )
		uv = vec2( -uv.y, uv.x );
	uv += 0.5;
	vec4 t;
	if( uMode == 0 )
		t = texture( uTex0, uv );
	else
	{
		float y = texture( uTex0, uv ).r;
		vec2 q  = texture( uTex1, uv ).rg - 128.0 / 255.0;
		if( uFullRange == 0 )
		{
			y = ( y - 16.0 / 255.0 ) * 255.0 / 219.0;
			q *= 255.0 / 224.0;
		}
		vec3 rgb = uBt709 == 1 ? vec3( y + 1.5748 * q.y, y - 0.1873 * q.x - 0.4681 * q.y, y + 1.8556 * q.x )
		                       : vec3( y + 1.402 * q.y, y - 0.3441 * q.x - 0.7141 * q.y, y + 1.772 * q.x );
		t = vec4( clamp( rgb, 0.0, 1.0 ), 1.0 );
	}
	t *= cover;
	fragColor = vec4( t.rgb, t.a + ( 1.0 - t.a ) * uBackground );
}
)";

// A -> B, p = 0..1: the same pictures as ffmpeg's xfade
static const char* kMixFS = R"(#version 410 core
uniform vec2 uTarget;
uniform vec2 uFrame;
uniform float uP;
uniform int uType;
uniform float uBackground;
uniform sampler2D uA;
uniform sampler2D uB;
in vec2 vPos;
out vec4 fragColor;
vec4 A( vec2 uv ) { return texture( uA, vec2( uv.x, 1.0 - uv.y ) ); }
vec4 B( vec2 uv ) { return texture( uB, vec2( uv.x, 1.0 - uv.y ) ); }
void main()
{
	// the frame, fitted into the output
	float s = min( uTarget.x / uFrame.x, uTarget.y / uFrame.y );
	vec2 uv = ( vPos - uTarget * 0.5 ) / ( uFrame * s ) + 0.5;
	if( any( lessThan( uv, vec2( 0.0 ) ) ) || any( greaterThan( uv, vec2( 1.0 ) ) ) )
	{
		fragColor = vec4( 0.0, 0.0, 0.0, uBackground );
		return;
	}
	if( uP >= 1.0 )
	{
		fragColor = B( uv );
		return;
	}
	vec2 px = uv * uFrame;
	if( uType == 0 )
		fragColor = mix( A( uv ), B( uv ), uP );
	else if( uType == 1 )
	{
		vec2 i    = floor( px );
		float r   = fract( sin( dot( i, vec2( 12.9898, 78.233 ) ) ) * 43758.545 );
		fragColor = r >= uP ? A( uv ) : B( uv );
	}
	else if( uType == 2 )
		fragColor = mix( A( uv ), B( uv ), clamp( px.x - uFrame.x * ( 1.0 - uP ) + 0.5, 0.0, 1.0 ) );
	else if( uType == 3 )
		fragColor = mix( B( uv ), A( uv ), clamp( px.x - uFrame.x * uP + 0.5, 0.0, 1.0 ) );
	else if( uType == 4 )
		fragColor = uv.x + uP < 1.0 ? A( vec2( uv.x + uP, uv.y ) ) : B( vec2( uv.x + uP - 1.0, uv.y ) );
	else if( uType == 5 )
		fragColor = uv.x - uP >= 0.0 ? A( vec2( uv.x - uP, uv.y ) ) : B( vec2( uv.x - uP + 1.0, uv.y ) );
	else
	{
		float d   = length( px - uFrame * 0.5 ) / length( uFrame * 0.5 ) + ( 0.5 - uP ) * 3.0;
		fragColor = mix( B( uv ), A( uv ), smoothstep( 0.0, 1.0, d ) );
	}
}
)";

static const char* kTextVS = R"(#version 410 core
layout( location = 0 ) in vec4 aPosUV;
uniform vec2 uTarget;
out vec2 vUV;
void main()
{
	vUV         = aPosUV.zw;
	gl_Position = vec4( aPosUV.xy / uTarget * 2.0 - 1.0, 0.0, 1.0 );
}
)";
static const char* kTextFS = R"(#version 410 core
uniform sampler2D uAtlas;
uniform vec4 uColor;
in vec2 vUV;
out vec4 fragColor;
void main()
{
	float d = texture( uAtlas, vUV ).r;
	float w = max( fwidth( d ) * 0.75, 1e-4 );
	float a = smoothstep( 0.5 - w, 0.5 + w, d ) * uColor.a;
	fragColor = vec4( uColor.rgb * a, a );
}
)";
