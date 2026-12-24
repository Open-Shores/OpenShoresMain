// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D e0;
uniform sampler2D e1;
uniform sampler2D e2;
uniform sampler2D t0;
uniform sampler2D t1;
uniform sampler2D t2;
uniform sampler2D neb;
uniform sampler2D nebP;
uniform int useP;
uniform mat3 faceToWorld;
uniform int useWarp;
uniform int useNeb;
uniform vec3 seedOff;
uniform float warpFreq;
uniform float dustFreq;
uniform float warpAmp;
uniform vec3 redden;
uniform int aerial;
uniform int volband;
uniform float grain;
uniform float look;
uniform float faceId;
uniform int grainPts;
in vec2 vertUV;
out vec4 fragColor;
out vec4 fragStar;
float hash(vec3 p)
{
	p = fract(p * vec3(.1031, .1030, .0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.x + p.y) * p.z);
}
float noise(vec3 x)
{
	vec3 i = floor(x), f = fract(x);
	f = f * f * f * (f * (f * 6. - 15.) + 10.);
	return mix(mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x), f.y),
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
vec3 shell(vec3 c, vec3 e, float t, float front)
{
	vec3 tf = max(t, 0.) * front * redden;
	vec3 tau = max(t, 0.) * (1. - front) * redden;
	vec3 a = exp(-tau);
	vec3 mixed = mix(vec3(1.), (1. - a) / max(tau, vec3(1e-4)), step(vec3(1e-4), tau));
	return (c * a + e * mixed) * exp(-tf);
}
void main()
{
	vec3 d = normalize(faceToWorld * vec3(vertUV * 2. - 1., -1.));
	ivec2 px = ivec2(gl_FragCoord.xy);
	vec3 E0 = texelFetch(e0, px, 0).rgb, E1 = texelFetch(e1, px, 0).rgb, E2 = texelFetch(e2, px, 0).rgb;
	vec3 E0s = E0;
	if(useP == 1)
		E0 += texelFetch(nebP, px, 0).rgb;
	float T0 = texelFetch(t0, px, 0).r, T1 = texelFetch(t1, px, 0).r, T2 = texelFetch(t2, px, 0).r;
	float F0 = 0., F1 = 0.;
	if(useWarp == 1 && volband == 1)
	{
		vec3 s = d * vec3(1., 1., 2.8);
		vec3 p = s * warpFreq + seedOff;
		vec3 q = vec3(fbm(p, 4), fbm(p + vec3(5.2, 1.3, 2.8), 4), fbm(p + vec3(1.7, 9.2, 3.1), 4)) * 2. - 1.;
		float big = fbm(p + warpAmp * q, 5);
		float clouds = smoothstep(.28, .72, big);
		float mottle = fbm(s * 16. + seedOff.zxy + 1.4 * q, 4);
		vec3 sf = d * vec3(1., 1., 5.);
		float fil = ridged(sf * 7. + seedOff.yzx + 1.8 * q, 5);
		float fine = fbm(s * 48. + seedOff.xzy + 2. * q, 3);
		float disc = smoothstep(.01, .2, T0 + T1 + T2);
		float glowNear = mix(.75 + .5 * mottle, (.08 + 3.2 * pow(clouds, 1.8)) * (.6 + .8 * mottle) * (.8 + .3 * fine)
			+ .9 * pow(fil, 7.) * clouds, disc);
		float glowFar = mix(.85 + .3 * mottle, (.45 + 1.2 * clouds) * (.75 + .5 * mottle), disc);
		if(look > 0.)
		{
			float sc = mix(.75 + .5 * mottle, (.3 + 1.55 * pow(clouds, 1.3)) * (.8 + .4 * mottle) * (.9 + .2 * fine)
				+ .3 * pow(fil, 7.) * clouds, disc);
			glowNear = mix(glowNear, sc, look);
			glowFar = mix(glowFar, mix(.9 + .2 * mottle, (.6 + .8 * clouds) * (.85 + .3 * mottle), disc), look);
		}
		float laneN = fbm(s * dustFreq * .5 + seedOff.yzx + .7 * q, 5);
		float dfil = ridged(sf * dustFreq * 1.4 + seedOff.zxy + 1.1 * q, 5);
		float edge = laneN + .1 * (dfil - .45) + .04 * (fine - .5);
		float laneSharp = smoothstep(.475, .53, edge);
		float laneCore = smoothstep(.5, .64, edge);
		float laneSoft = smoothstep(.42, .6, laneN);
		float dNear = .04 + laneSharp * (1.6 + 7. * laneCore) * (.55 + .9 * dfil)
			+ 1.4 * pow(dfil, 4.) * (1. - laneSharp) * smoothstep(.35, .65, mottle);
		float dFar = .25 + 1.6 * laneSoft + .5 * dfil * dfil;
		if(look > 0.)
			dFar = mix(dFar, .15 + 1.1 * laneSoft + 2.6 * smoothstep(.49, .58, edge) * (.6 + .8 * dfil) + .6 * dfil * dfil,
				look);
		E0 *= glowNear;
		E0s *= glowNear;
		E1 *= glowNear * 1.1;
		E2 *= glowFar * 1.35;
		T0 *= dNear;
		T1 *= dNear;
		T2 *= dFar;
		F0 = .6;
		F1 = .6;
	}
	else if(useWarp == 1)
	{
		vec3 p = d * vec3(1., 1., 1.8) * warpFreq + seedOff;
		vec3 q = vec3(fbm(p, 4), fbm(p + vec3(5.2, 1.3, 2.8), 4), fbm(p + vec3(1.7, 9.2, 3.1), 4)) * 2. - 1.;
		vec3 r = vec3(fbm(p + warpAmp * q + vec3(1.7, 9.2, .3), 4), fbm(p + warpAmp * q + vec3(8.3, 2.8, 5.5), 4),
				fbm(p + warpAmp * q + vec3(2.1, 6.4, 7.7), 4)) * 2. - 1.;
		float f = fbm(p + warpAmp * r, 6);
		float w = clamp(.75 + 1.1 * (f - .5), .35, 1.5);
		float rd = ridged(d * vec3(1., 1., 3.) * dustFreq + seedOff.zxy + .35 * r, 6);
		float lane = smoothstep(.38, .72, fbm(d * vec3(1., 1., 3.5) * dustFreq * .5 + seedOff.yzx + .5 * r, 5));
		float dm = .25 + 1.5 * lane + .5 * rd * rd;
		E0 *= w;
		E0s *= w;
		E1 *= w;
		E2 *= w;
		T0 *= dm;
		T1 *= dm;
		T2 *= dm;
	}
	if(aerial == 1)
	{
		float l2 = dot(E2, vec3(.2126, .7152, .0722)), l1 = dot(E1, vec3(.2126, .7152, .0722));
		float l0 = dot(E0, vec3(.2126, .7152, .0722));
		E2 = mix(vec3(l2), E2, .88) * vec3(.93, .97, 1.05) * .93;
		E1 = mix(vec3(l1), E1, .95) * vec3(.97, .99, 1.02);
		E0 = max(mix(vec3(l0), E0, 1.15), 0.);
		E0s = max(mix(vec3(dot(E0s, vec3(.2126, .7152, .0722))), E0s, 1.15), 0.);
		T0 *= 1.35;
	}
	if(grain > 0. && grainPts == 0)
	{
		float cl = noise(d * 160. + seedOff) * .6 + noise(d * 420. + seedOff.yzx) * .4;
		float gk = grain * exp(-1.2 * (T0 + T1));
		E0 *= 1. + (cl - .5) * .5 * gk;
		E0s *= 1. + (cl - .5) * .5 * gk;
		E1 *= 1. + (cl - .5) * .4 * gk;
		E2 *= 1. + (cl - .5) * .3 * gk;
	}
	else if(grain > 0.)
	{
		vec3 hp = vec3(gl_FragCoord.xy, faceId * 4099. + 17.);
		float u = hash(hp), h2 = hash(hp + vec3(31.7, 7.3, 0.)), h3 = hash(hp + vec3(5.1, 63.9, 0.));
		float cl = noise(d * 900. + seedOff) * .6 + noise(d * 2300. + seedOff.yzx) * .4;
		float q = .05 + .1 * smoothstep(.3, .75, cl);
		float gk = grain * exp(-1.2 * (T0 + T1));
		float b = min(pow(max(h2, 1e-3), -.6) * .4, 12.);
		vec3 tint = h3 < .4 ? vec3(.9, .95, 1.12) : h3 < .8 ? vec3(1.03, 1., .95) : vec3(1.12, .97, .82);
		vec3 pt = u < q ? tint * b / q : vec3(0.);
		vec3 qt = u < q * 1.5 ? tint * b / (q * 1.5) : vec3(0.);
		E0 *= mix(vec3(1.), .5 + .5 * pt, gk);
		E0s *= mix(vec3(1.), .5 + .5 * pt, gk);
		E1 *= mix(vec3(1.), .55 + .45 * qt, gk);
		float q2 = .12 + .22 * smoothstep(.25, .8, cl);
		float u2 = hash(hp + vec3(77.7, 13.1, 0.));
		E2 *= mix(vec3(1.), .62 + .38 * (u2 < q2 ? tint * min(pow(max(h2, 1e-3), -.5) * .5, 8.) / q2 : vec3(0.)), gk);
	}
	vec3 c = vec3(0.);
	c = shell(c, E2, T2, 0.);
	c = shell(c, E1, T1, F1);
	vec3 cs = shell(c, E0s, T0, F0);
	c = shell(c, E0, T0, F0);
	if(useNeb == 1)
	{
		vec4 n = texture(neb, vertUV);
		c = c * n.a + n.rgb;
		cs *= n.a;
	}
	fragColor = vec4(c, T0 + T1 + T2);
	fragStar = vec4(cs, 1.);
}
