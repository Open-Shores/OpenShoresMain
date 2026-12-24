// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform vec3							right;
uniform vec3							up;
uniform sampler2D						adapt;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							skyCap;

in vec2									corner;
in vec4									center;
in vec4									tint;

out vec2								uv;
out vec2								q;
out float								fade;
out vec3								dir;
out float								kind;

void main()
{
	float c = cos(tint.x), s = sin(tint.x);
	vec2 k = corner*vec2(tint.w, 1.);
	vec2 r = vec2(c*k.x - s*k.y, s*k.x + c*k.y);
	uv = corner*.5 + .5;
	q = corner;
	vec3 w = center.xyz + (r.x*right + r.y*up)*center.w;
	float dist = length(center.xyz);
	float ea = 1.;
	if(autoExp == 1)
		ea = clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
	fade = smoothstep(center.w*1.2, center.w*3., dist)*(1. - smoothstep(4e6, 9e6, dist))*tint.z*min(1., skyCap/ea);
	dir = center.xyz/max(dist, 1e-3);
	kind = tint.y;
	gl_Position = pmv*vec4(w, 1.);
}
