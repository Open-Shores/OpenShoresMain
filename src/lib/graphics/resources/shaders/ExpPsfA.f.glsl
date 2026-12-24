// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform sampler2D						adapt;
uniform sampler2D						prev;
uniform vec4							from;
uniform int								mode;
uniform float							exposure;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							threshold;
uniform float							cap;

in vec2									vertUV;
out vec4								fragColor;

vec3 tx(vec2 p)
{
	return textureLod(src, p, 0.).rgb;
}

vec3 old(vec2 p, vec2 inv)
{
	return textureLod(prev, clamp(p, from.xy + .5, from.zw - .5)*inv, 0.).rgb;
}

vec3 box(vec2 q, vec2 t, int n)
{
	vec3 r = vec3(0.);
	float o = float(n) - 1.;
	for(int y=0; y<n; y++)
		for(int x=0; x<n; x++)
			r += tx(q + (vec2(float(x), float(y))*2. - o)*t);
	return r/float(n*n);
}

void main()
{
	vec2 uv = vertUV;
	vec2 t = 1./vec2(textureSize(src, 0));
	vec3 r = vec3(0.);
	if(mode == 2)
		r = tx(uv)*.5 + (tx(uv + t) + tx(uv - t) + tx(uv + vec2(t.x, -t.y)) + tx(uv + vec2(-t.x, t.y)))*.125;
	else if(mode == 3)
		r = box(uv, t, 2);
	else if(mode > 3)
	{
		vec2 inv = 1./vec2(textureSize(prev, 0));
		vec2 p = from.xy + uv*(from.zw - from.xy);
		if(mode == 4)
			r = old(p, inv)*.5 + (old(p + vec2(1., 1.), inv) + old(p - vec2(1., 1.), inv) + old(p + vec2(1., -1.), inv)
				+ old(p + vec2(-1., 1.), inv))*.125;
		else
			r = (old(p + vec2(1., 1.), inv) + old(p - vec2(1., 1.), inv) + old(p + vec2(1., -1.), inv)
				+ old(p + vec2(-1., 1.), inv))*.25;
	}
	else
	{
		vec2 tap = 2.*t*(mode == 0 ? vec2(1., 0.) : vec2(0., 1.));
		float e = exposure;
		if(autoExp == 1)
			e *= clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
		for(int i=0; i<8; i++)
		{
			vec3 c = tx(uv + tap*(float(i) - 3.5));
			float l = max(max(c.r, c.g), c.b)*e;
			r += c*max(1. - threshold/max(l, 1e-6), 0.)*inversesqrt(1. + l/cap);
		}
		r *= .125;
	}
	fragColor = vec4(r, 1.);
}
