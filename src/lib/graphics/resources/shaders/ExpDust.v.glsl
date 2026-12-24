// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform vec3							eyeMod;
uniform vec3							vel;
uniform float							boxSize;
uniform float							streak;
uniform int								motes;
uniform vec3							sunDir;
uniform float							pxScale;
uniform sampler2D						adapt;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							skyCap;
uniform int								farOnly;
uniform vec2							viewPx;
uniform float							maxPix;

in vec4									seedEnd;

out float								fade;
out float								bright;

void main()
{
	vec3 p = mod(seedEnd.xyz*boxSize - eyeMod + boxSize*.5, boxSize) - boxSize*.5;
	float d = length(p)/(boxSize*.5);
	float ea = 1.;
	if(autoExp == 1)
		ea = clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
	fade = clamp(1. - d, 0., 1.)*clamp(length(p)/(boxSize*.03), 0., 1.)*min(1., skyCap/ea);
	vec4 head = pmv*vec4(p, 1.);
	vec4 tail = pmv*vec4(p - vel*streak, 1.);
	if(head.w > 0. && tail.w > 0.)
	{
		vec2 hn = head.xy/head.w, tn = tail.xy/tail.w;
		float len = length((tn - hn)*viewPx*.5);
		if(len > maxPix)
			tail = vec4((hn + (tn - hn)*(maxPix/len))*tail.w, tail.zw);
		fade *= mix(1., .4, clamp(len/maxPix, 0., 1.));
	}
	else
		tail = head;
	gl_Position = seedEnd.w > .5 ? tail : head;
	if(farOnly == 1)
		gl_Position.z = gl_Position.w;
	bright = 1.;
	gl_PointSize = 1.;
	if(motes >= 1)
	{
		float mu = dot(normalize(p), sunDir);
		const float g = .72;
		float hg = (1. - g*g)/(12.566*pow(1. + g*g - 2.*g*mu, 1.5));
		float r = fract(sin(dot(seedEnd.xyz, vec3(12.9898, 78.233, 37.719)))*43758.5453);
		bright = (.12 + 4.*hg)*(.4 + 1.2*r*r);
		gl_PointSize = clamp(pxScale/max(length(p), 1e-3), 1., 4.5);
	}
}
