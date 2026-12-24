// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform sampler2D						adapt;
uniform vec4							rect;
uniform vec4							from;
uniform int								mode;
uniform float							exposure;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							weight[15];
uniform float							knee;

in vec2									vertUV;
out vec4								fragColor;

bool inside(vec2 p, vec4 r)
{
	return p.x >= r.x && p.y >= r.y && p.x < r.z && p.y < r.w;
}

vec3 fetch(vec2 p, vec2 inv)
{
	return textureLod(src, clamp(p, from.xy + .5, from.zw - .5)*inv, 0.).rgb;
}

void main()
{
	vec2 inv = 1./vec2(textureSize(src, 0));
	vec3 r = vec3(0.);
	if(mode < 2)
	{
		vec2 fc = gl_FragCoord.xy;
		vec2 tap = mode == 0 ? vec2(1., 0.) : vec2(0., 1.);
		float n = 0.;
		for(int i=-14; i<=14; i++)
		{
			float w = weight[i < 0 ? -i : i];
			vec2 q = fc + tap*float(i);
			if(inside(q, rect))
				r += textureLod(src, q*inv, 0.).rgb*w;
			n += w;
		}
		r /= n;
		float e = exposure;
		if(autoExp == 1)
			e *= clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
		float l = max(max(r.r, r.g), r.b)*e;
		l /= l + knee;
		r *= l*l;
	}
	else
	{
		vec2 p = from.xy + vertUV*(from.zw - from.xy);
		if(mode == 2)
			r = fetch(p, inv)*.5 + (fetch(p + vec2(1., 1.), inv) + fetch(p - vec2(1., 1.), inv) + fetch(p + vec2(1., -1.), inv)
				+ fetch(p + vec2(-1., 1.), inv))*.125;
		else
		{
			int n = 1 << (mode - 2);
			float o = float(n) - 1.;
			for(int y=0; y<n; y++)
				for(int x=0; x<n; x++)
					r += fetch(p + vec2(float(x), float(y))*2. - o, inv);
			r /= float(n*n);
		}
	}
	fragColor = vec4(r, 1.);
}
