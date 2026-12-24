// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						tex;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform float							gain;

in vec2									uv;
in vec2									q;
in float								fade;
in vec3									dir;
in float								kind;
out vec4								fragColor;

void main()
{
	if(fade <= 0.)
		discard;
	float a = texture(tex, uv).a;
	float b = texture(tex, uv*.6 + .2).a;
	a *= (.3 + .7*b)*pow(max(1. - dot(q, q), 0.), 2.);
	float mu = dot(dir, sunDir);
	const float g = .6;
	float hg = (1. - g*g)/(12.566*pow(1. + g*g - 2.*g*mu, 1.5));
	vec3 base = mix(vec3(.55, .62, .8), vec3(.8, .62, .45), kind);
	vec3 c = base*(sunColor*(.15 + 3.5*hg) + vec3(.05, .06, .09));
	fragColor = vec4(pow(max(c*a*fade*gain, vec3(0.)), vec3(1./2.2)), 0.);
}
