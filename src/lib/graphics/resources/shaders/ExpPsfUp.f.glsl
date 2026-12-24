// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform sampler2D						atlasA;
uniform sampler2D						atlasB;
uniform vec2							gain;
uniform float							streakGain;
uniform vec4							regionL;
uniform vec4							regionH;
uniform vec4							regionV;
uniform vec4							boundL;
uniform vec4							boundH;
uniform vec4							boundV;
uniform vec2							texelL;
uniform vec2							ridgeD;

in vec2									vertUV;
out vec4								fragColor;

vec3 level(vec2 o)
{
	return texture(atlasA, clamp(regionL.xy + vertUV*regionL.zw + o*texelL, boundL.xy, boundL.zw)).rgb;
}

vec3 ridge(vec4 reg, vec4 bnd, vec2 d)
{
	vec3 c = texture(atlasB, clamp(reg.xy + vertUV*reg.zw, bnd.xy, bnd.zw)).rgb;
	vec3 a = texture(atlasB, clamp(reg.xy + (vertUV + d)*reg.zw, bnd.xy, bnd.zw)).rgb;
	vec3 b = texture(atlasB, clamp(reg.xy + (vertUV - d)*reg.zw, bnd.xy, bnd.zw)).rgb;
	const vec3 lw = vec3(.2126, .7152, .0722);
	float l = dot(c, lw);
	return c*(max(l - max(dot(a, lw), dot(b, lw)), 0.)/max(l, 1e-9));
}

void main()
{
	vec3 r = texture(src, vertUV).rgb*gain.y;
	r += (level(vec2(.5, .5)) + level(vec2(-.5, -.5)) + level(vec2(.5, -.5)) + level(vec2(-.5, .5)))*(.25*gain.x);
	if(streakGain > 0.)
		r += (ridge(regionH, boundH, vec2(0., ridgeD.y)) + ridge(regionV, boundV, vec2(ridgeD.x, 0.)))*streakGain;
	fragColor = vec4(r, 1.);
}
