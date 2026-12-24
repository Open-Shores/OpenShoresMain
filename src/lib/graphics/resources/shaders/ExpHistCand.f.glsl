// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						hist;
uniform vec2							evRange;
uniform vec2							hiFrac;
uniform float							hiLevel;
uniform float							veilK;
uniform vec2							band;
uniform float							floorLum;

out vec4								fragColor;

void main()
{
	float total = 0., mean = 0., sunN = 0., sunL = 0.;
	for(int i=0; i<64; i++)
	{
		float b = float(i)*.5 - 17.;
		float h = texelFetch(hist, ivec2(i, 0), 0).r;
		float s = smoothstep(.5, 2.5, b);
		total += h;
		mean += h*exp2(b);
		sunN += h*s;
		sunL += h*s*b;
	}
	total = max(total, 1e-6);
	float veil = veilK*mean/total;
	float x = exp2(mix(evRange.x, evRange.y, floor(gl_FragCoord.x)/63.))/hiLevel;
	float g = 0.;
	float q0 = band.x*total, q1 = band.y*total;
	float cum = 0., sum = 0.;
	for(int i=0; i<64; i++)
	{
		float b = float(i)*.5 - 17.;
		float h = texelFetch(hist, ivec2(i, 0), 0).r;
		float v = x*(exp2(b) + veil);
		v *= v*v;
		v *= v;
		g += h*(1. - smoothstep(0., 2., b))*v/(1. + v);
		float o = max(min(cum + h, q1) - max(cum, q0), 0.);
		sum += o*log2(max(exp2(b), floorLum) + veil);
		cum += h;
	}
	float c = hiFrac.y*total/max(sunN, 1e-9);
	c *= c;
	float sun = log2(hiLevel*(1. + c*c*c)) - sunL/max(sunN, 1e-9);
	fragColor = vec4(g/(hiFrac.x*total), veil, exp2(sum/max(q1 - q0, 1e-6)), sunN > 1e-6*total ? sun : evRange.y);
}
