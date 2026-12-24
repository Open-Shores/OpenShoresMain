// Copyright (c) 2026 OpenShores

#ExpLight
#if __VERSION__ >= 140
layout(std140) uniform LandBlock
{
	vec4								landA;
	vec4								landHue;
	vec4								landEye;
};
#else
const vec4								landA = vec4(0.);
const vec4								landHue = vec4(0.);
const vec4								landEye = vec4(0.);
#endif

vec3 landUpAt(vec3 P)
{
	return normalize(P);
}

float landShade(vec3 lit)
{
	float d = 1. - clamp(dot(lit, vec3(.3, .59, .11)), 0., 1.);
	return d*d;
}

vec3 landFill(vec3 lit, float hemi)
{
	float k = landShade(lit);
#ifdef EXP_LIGHT
	vec3 c = lit + vec3(landA.z*hemi*k*(1. - expGroundA.w));
#else
	vec3 c = lit + vec3(landA.z*hemi*k);
#endif
	return c*mix(vec3(1.), landHue.rgb, landHue.a*k);
}

vec3 landLit(vec3 lit, vec3 P, vec3 N)
{
	if(landA.z <= 0.)
		return lit;
	return landFill(lit, .6 + .4*dot(N, landUpAt(P)));
}

vec3 landLitFlat(vec3 lit)
{
	return landA.z > 0. ? landFill(lit, 1.) : lit;
}

float landHash(vec3 q)
{
	q = fract(q*.3183099 + .1);
	q *= 17.;
	return fract(q.x*q.y*q.z*(q.x + q.y + q.z));
}

float landNoise(vec3 q)
{
	vec3 i = floor(q);
	vec3 f = fract(q);
	f = f*f*(3. - 2.*f);
	return mix(mix(mix(landHash(i), landHash(i + vec3(1., 0., 0.)), f.x),
			mix(landHash(i + vec3(0., 1., 0.)), landHash(i + vec3(1., 1., 0.)), f.x), f.y),
		mix(mix(landHash(i + vec3(0., 0., 1.)), landHash(i + vec3(1., 0., 1.)), f.x),
		mix(landHash(i + vec3(0., 1., 1.)), landHash(i + vec3(1., 1., 1.)), f.x), f.y), f.z);
}

float landAlt(vec3 P)
{
	float r = abs(landA.w);
	return landEye.w > 0. ? length(P) - r : r - length(vec2(P.x, r - P.z));
}

vec3 landShore(vec3 c, vec3 P, float rock)
{
	if(landA.w <= 0.)
		return c;
	float alt = landAlt(P);
	if(alt > 42.)
		return c;
	float sandy = clamp((c.r - c.g)*14. + .25, 0., 1.)*(1. - rock);
	float beach = (1. - smoothstep(14., 40., alt))*sandy*(1. - smoothstep(500., 1800., length(landEye.xyz - P)));
	if(beach > 0.)
	{
		float ripple = sin(dot(P, vec3(.71, .42, .56))*1.1 + landNoise(P*.05)*6.)*.5 + .5;
		c *= 1. - .09*ripple*beach;
		c *= 1. + (landNoise(P*.013) - .5)*.3*beach;
		float stones = smoothstep(.72, .8, landNoise(P*1.6))*smoothstep(.45, .7, landNoise(P*.08));
		c = mix(c, c*.5, stones*beach*.8);
	}
	float line = 2. + landNoise(P*.035)*3.5;
	return c*mix(1., .56, (1. - smoothstep(line*.5, line*1.7, alt))*sandy);
}

vec3 landMacro(vec3 c, vec3 P, float rock, float amount)
{
	if(landA.w == 0. || amount <= 0.)
		return c;
	float wide = landNoise(P/5200.);
	float mid = landNoise(P/1500. + 9.);
	float small = landNoise(P/420. + 4.);
	float green = clamp((c.g - c.r)*9. + .15, 0., 1.)*(1. - rock);
	vec3 result = c*(.86 + .28*(wide*.5 + mid*.35 + small*.15));
	float dry = smoothstep(.42, .68, wide + (mid - .5)*.45);
	result = mix(result, result*mix(vec3(.82, 1.02, .92), vec3(1.26, 1.02, .62), dry), green*.8);
	float alt = landAlt(P);
	if(rock > 0.)
		result *= 1. - .17*rock*(sin(alt*.22 + landNoise(P*.01)*5.)*.5 + .5);
	if(landEye.w > 1.)
	{
		float frost = smoothstep(.62, .9, alt/landEye.w + (landNoise(P/140.) - .5)*.14)*(1. - rock*.55);
		result = mix(result, vec3(.86, .88, .92), frost*.85);
	}
	return mix(c, result, amount);
}

vec3 landWetSurface(vec3 c, float rock)
{
	if(landA.y <= 0.)
		return c;
	return c*mix(1., mix(.66, .55, rock), landA.y);
}

vec3 landSheen(vec3 c, vec3 lit, vec3 P, vec3 N)
{
	if(landA.y <= 0. || landEye.w <= 0.)
		return c;
	vec3 V = normalize(landEye.xyz - P);
	float F = .03 + .97*pow(1. - clamp(dot(V, N), 0., 1.), 5.);
	return c + landHue.rgb*clamp(dot(lit, vec3(.3, .59, .11)), 0., 1.)*F*.14*landA.y;
}
