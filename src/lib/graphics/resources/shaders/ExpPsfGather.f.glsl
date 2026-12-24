// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						atlasA;
uniform sampler2D						atlasB;
uniform sampler2D						adapt;
uniform vec4							rect[6];
uniform float							gain[6];
uniform int								count;
uniform float							localK;
uniform float							localNorm;
uniform vec4							localLaw;
uniform vec2							localEv;
uniform vec2							localGain;
uniform int								autoExp;

in vec2									vertUV;
out vec4								fragColor;

vec3 smooth4(sampler2D t, vec4 rc)
{
	vec2 inv = 1./vec2(textureSize(t, 0));
	vec2 q = vertUV*(rc.zw - rc.xy) - .5;
	vec2 i = floor(q), f = q - i;
	vec2 f2 = f*f, f3 = f2*f;
	vec2 w0 = (1. - 3.*f + 3.*f2 - f3)/6.;
	vec2 w1 = (4. - 6.*f2 + 3.*f3)/6.;
	vec2 w3 = f3/6.;
	vec2 w2 = 1. - w0 - w1 - w3;
	vec2 g0 = w0 + w1, g1 = w2 + w3;
	vec2 lo = rc.xy + .5, hi = rc.zw - .5;
	vec2 h0 = clamp(rc.xy + i - .5 + w1/g0, lo, hi)*inv, h1 = clamp(rc.xy + i + 1.5 + w3/g1, lo, hi)*inv;
	vec3 row0 = g0.x*texture(t, vec2(h0.x, h0.y)).rgb + g1.x*texture(t, vec2(h1.x, h0.y)).rgb;
	vec3 row1 = g0.x*texture(t, vec2(h0.x, h1.y)).rgb + g1.x*texture(t, vec2(h1.x, h1.y)).rgb;
	return g0.y*row0 + g1.y*row1;
}

void main()
{
	vec2 inv = 1./vec2(textureSize(atlasA, 0));
	vec2 q0 = clamp(rect[0].xy + vertUV*(rect[0].zw - rect[0].xy), rect[0].xy + .5, rect[0].zw - .5);
	vec3 r = texture(atlasA, q0*inv).rgb*gain[0];
	if(count > 1)
		r += smooth4(atlasB, rect[1])*gain[1];
	if(count > 2)
		r += smooth4(atlasB, rect[2])*gain[2];
	if(count > 3)
		r += smooth4(atlasB, rect[3])*gain[3];
	if(count > 4)
		r += smooth4(atlasA, rect[4])*gain[4];
	if(count > 5)
		r += smooth4(atlasA, rect[5])*gain[5];
	float g = 1.;
	if(localK > 0.)
	{
		float ea = 1.;
		if(autoExp == 1)
			ea = clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(localEv.x), exp2(localEv.y));
		float m = clamp(dot(r, vec3(.2126, .7152, .0722))*localNorm, localLaw.z, localLaw.w/ea);
		float lw = log2(localLaw.x/m);
		lw = clamp(lw > 0. ? lw*localLaw.y : lw, localEv.x, localEv.y);
		g = clamp(exp2((lw - log2(ea))*localK), localGain.x, localGain.y);
	}
	fragColor = vec4(r, g);
}
