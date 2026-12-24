// Copyright (c) 2026 OpenShores

#version 150

uniform mat3 faceToWorld;
uniform vec3 center;
uniform float radius;
uniform int shape;
uniform vec3 colOuter;
uniform vec3 colCore;
uniform vec3 scatterCol;
uniform float kEmit;
uniform float kScat;
uniform float kAbs;
uniform float density;
uniform float threshold;
uniform vec3 seedOff;
uniform vec3 axis;
uniform vec4 starPos[4];
uniform int steps;
uniform vec3 redden;
uniform int detail;
uniform int neb2;
uniform vec3 colThird;
uniform int dark;
in vec2 vertUV;
out vec4 fragColor;
float hash(vec3 p)
{
	p = fract(p * vec3(.1031, .1030, .0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.x + p.y) * p.z);
}
float noise(vec3 x)
{
	vec3 i = floor(x), f = fract(x);
	f = f * f * (3. - 2. * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x),
			f.y),
			mix(mix(hash(i + vec3(0, 0, 1)), hash(i + vec3(1, 0, 1)), f.x),
			mix(hash(i + vec3(0, 1, 1)), hash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p, int o)
{
	float v = 0., a = .5, n = 0.;
	for(int i = 0; i < o; i++)
	{
		v += a * noise(p);
		n += a;
		p = p * 2.03 + vec3(1.7, 9.2, 3.3);
		a *= .5;
	}
	return v / n;
}
float ridged(vec3 p, int o)
{
	float v = 0., a = .5, n = 0.;
	for(int i = 0; i < o; i++)
	{
		float r = 1. - abs(noise(p) * 2. - 1.);
		v += a * r * r;
		n += a;
		p = p * 2.07 + vec3(4.1, 2.3, 7.9);
		a *= .5;
	}
	return v / n;
}
float field(vec3 lp, out float core, out vec3 warp, out float zone, out float dust, out float zone2)
{
	vec3 q = lp / radius;
	vec3 p = q * 3.2 + seedOff;
	warp = vec3(fbm(p, 3), fbm(p + vec3(5.2, 1.3, 2.8), 3), fbm(p + vec3(1.7, 9.2, 3.1), 3)) * 2. - 1.;
	vec3 wp = p + 1.3 * warp;
	float n = shape == 3 ? ridged(wp * 1.3, 6) : mix(fbm(wp, 6), ridged(wp * 1.3, 6), .5);
	float x = length(q + .18 * warp);
	float s;
	if(shape == 1)
		s = exp(-pow((x - .55) / .2, 2.));
	else if(shape == 2)
	{
		float h = dot(q, axis);
		float rr = length(q - axis * h);
		float lobe = abs(h) - .5;
		s = exp(-pow(length(vec2(rr - .25 * (1. - abs(lobe) * 1.6), lobe) / vec2(.22, .5)), 2.));
		s = max(s, exp(-x * x / .03));
	}
	else if(shape == 3)
		s = exp(-pow((x - .62) / .17, 2.));
	else
		s = 1. - smoothstep(.25, 1., x);
	core = 1. - smoothstep(0., .55, x);
	zone = .5;
	zone2 = 0.;
	dust = 0.;
	if(detail == 1)
	{
		zone = fbm(q * 1.7 + seedOff.zxy + .4 * warp, 3);
		dust = smoothstep(.5, .72, fbm(wp * .9 + vec3(11.3, 4.1, 7.7), 4)) * s * density;
	}
	if(neb2 == 1)
	{
		float fine = ridged(wp * 3.3 + 7.7, 3);
		n *= .78 + .44 * fine;
		zone2 = smoothstep(.56, .62, fbm(q * 2.4 + seedOff.yzx + .7 * warp, 3));
		dust *= 1.8;
		if(dark == 1)
		{
			float holes = smoothstep(.36, .62, fbm(q * 2.2 + seedOff.zyx * 1.3 + .6 * warp, 4));
			dust = smoothstep(.54, .64, fbm(wp * .9 + vec3(11.3, 4.1, 7.7), 4)) * s * density * 4.5;
			return pow(max(n * (.55 + .45 * s) - threshold, 0.) * 5., 3.) * s * .3 * density * holes;
		}
		return pow(max(n * (.55 + .45 * s) - threshold, 0.) * 5., 2.1) * s * .32 * density;
	}
	float rho = pow(max(n * (.55 + .45 * s) - threshold, 0.) * 4., 1.6) * s * .25;
	return rho * density;
}
void main()
{
	vec3 d = normalize(faceToWorld * vec3(vertUV * 2. - 1., -1.));
	vec3 oc = -center;
	float b = dot(oc, d), c = dot(oc, oc) - radius * radius, h = b * b - c;
	if(h <= 0.)
	{
		fragColor = vec4(0., 0., 0., 1.);
		return;
	}
	h = sqrt(h);
	float ta = max(-b - h, 0.), tb = -b + h;
	if(tb <= 0.)
	{
		fragColor = vec4(0., 0., 0., 1.);
		return;
	}
	float dt = (tb - ta) / float(steps);
	float t = ta + dt * hash(vec3(gl_FragCoord.xy, 7.1));
	vec3 L = vec3(0.);
	vec3 Tr = vec3(1.);
	for(int i = 0; i < steps; i++)
	{
		vec3 lp = d * t - center;
		float core, zone, dust, zone2;
		vec3 warp;
		float fade = smoothstep(.18, .5, t / radius);
		float rho = field(lp, core, warp, zone, dust, zone2) * fade;
		dust *= fade;
		if(rho > 0. || dust > 0.)
		{
			vec3 light = vec3(0.);
			float ion = 0.;
			for(int j = 0; j < 4; j++)
			{
				vec3 sd = lp - starPos[j].xyz;
				float f = starPos[j].w / (1. + dot(sd, sd) / (radius * radius * .02));
				light += scatterCol * f;
				ion += f;
			}
			float m = clamp(core * .8 + ion * .25 + warp.x * .2, 0., 1.);
			if(detail == 1)
				m = smoothstep(.4, .6, m * .6 + .2 + (zone - .5) * 2.8);
			float lit = dark == 1 ? .05 + 1.6 * ion : .35 + ion;
			vec3 emit = mix(colOuter, colCore, m) * lit;
			if(neb2 == 1)
				emit = mix(emit, colThird * lit, zone2) * (1. - 2.4 * zone2 * (1. - zone2)) * (.7 + .6 * smoothstep(.2, .8, ion));
			vec3 sa = vec3(rho * kAbs + dust * 1.6) * redden;
			vec3 Le = rho * (emit * kEmit + light * kScat);
			vec3 a = exp(-sa * dt);
			L += Tr * Le * mix(vec3(dt), (1. - a) / max(sa, vec3(1e-5)), step(vec3(1e-5), sa));
			Tr *= a;
			if(Tr.g < .003)
				break;
		}
		t += dt;
	}
	fragColor = vec4(L, dot(Tr, vec3(.3, .4, .3)));
}
