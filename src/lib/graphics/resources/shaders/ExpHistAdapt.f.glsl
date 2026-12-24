// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						cand;
uniform sampler2D						prev;
uniform float							dt;
uniform float							rateUp;
uniform float							rateDown;
uniform int								reset;
uniform float							target;
uniform float							darkPow;
uniform vec2							evRange;
uniform float							meanFloor;
uniform float							veilMax;

out vec4								fragColor;

void main()
{
	vec4 c0 = texelFetch(cand, ivec2(0), 0);
	float veil = c0.g;
	float below = 0.;
	for(int i=0; i<64; i++)
		below += step(texelFetch(cand, ivec2(i, 0), 0).r, 1.);
	float m = max(c0.b, meanFloor);
	float e = m > target ? target/m : pow(target/m, darkPow);
	e = min(e, veilMax/max(veil, 1e-9));
	float ev = clamp(log2(e), evRange.x, evRange.y);
	float lim = evRange.y;
	if(below < 63.5)
	{
		int j = int(below + .5);
		float a = j > 0 ? log(max(texelFetch(cand, ivec2(j - 1, 0), 0).r, 1e-20)) : 0.;
		float b = log(max(texelFetch(cand, ivec2(j, 0), 0).r, 1.));
		lim = mix(evRange.x, evRange.y, max(float(j) - 1. + clamp(-a/max(b - a, 1e-6), 0., 1.), 0.)/63.);
	}
	e = exp2(min(min(ev, lim), c0.a));
	float avg = .025*pow(e, -1./.6);
	float p = texelFetch(prev, ivec2(0), 0).r;
	float rate = avg > p ? rateUp : rateDown;
	float k = reset == 1 ? 1. : 1. - exp(-dt*rate);
	fragColor = vec4(mix(p, avg, k), 0., 0., 1.);
}
