// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						scene;
uniform sampler2D						bloom;
uniform sampler2D						local;
uniform sampler2D						flare;
uniform float							flareGain;
uniform sampler2D						shafts;
uniform float							shaftGain;
uniform float							exposure;
uniform float							inMax;
uniform float							bloomStrength;
uniform float							bloomNorm;
uniform int								useBloom;
uniform int								useAgx;
uniform float							lookSat;
uniform float							lookPow;
uniform float							hueKeep;
uniform int								hotTone;
uniform float							localK;
uniform float							grainK;
uniform float							vignette;
uniform float							time;

in vec2									vertUV;
flat in float							autoGain;
out vec4								fragColor;

vec3 aces(vec3 x)
{
	return clamp((x*(2.51*x + .03))/(x*(2.43*x + .59) + .14), 0., 1.);
}

vec3 allenwpCurve(vec3 x)
{
	const float crossover = .18;
	const float outputMax = 1.;
	const float shoulderMax = outputMax - crossover;
	const float contrast = 1.25;
	const float white = 16.29;
	float toeA = (1./crossover - 1.)*pow(crossover, contrast);
	float denom = pow(crossover, contrast) + toeA;
	float slope = contrast*pow(crossover, contrast - 1.)*toeA/(denom*denom);
	float wv = (white - crossover)*(white - crossover)/shoulderMax*slope;
	vec3 s = x - crossover;
	vec3 slopeS = slope*s;
	s = slopeS*(1. + s/wv)/(1. + slopeS/shoulderMax);
	s += crossover;
	vec3 t = pow(x, vec3(contrast));
	t = t/(t + toeA);
	return mix(s, t, vec3(lessThan(x, vec3(crossover))));
}

vec3 agx(vec3 c)
{
	const mat3 inset = mat3(
			0.544814746488245, 0.140416948464053, 0.0888104196149096,
			0.373787398372697, 0.754137554567394, 0.178871756420858,
			0.0813978551390581, 0.105445496968552, 0.732317823964232);
	const mat3 outset = mat3(
			1.96488741169489, -0.299313364904742, -0.164352742528393,
			-0.855988495690215, 1.32639796461980, -0.238183969428088,
			-0.108898916004672, -0.0270845997150571, 1.40253671195648);
	c = inset*max(c, 0.);
	c = allenwpCurve(c);
	c = min(c, vec3(1.));
	float l = dot(c, vec3(.2126, .7152, .0722));
	c = max(vec3(l) + (c - vec3(l))*lookSat, 0.);
	c = pow(c, vec3(lookPow));
	return clamp(outset*c, 0., 1.);
}

void main()
{
	vec2 uv = vertUV;
	vec2 d = uv - .5;
	vec3 c = pow(clamp(texture(scene, uv).rgb, 0., inMax), vec3(2.2));
	if(useBloom == 1)
		c = mix(c, texture(bloom, uv).rgb*bloomNorm, bloomStrength);
	if(flareGain > 0.)
		c += texture(flare, uv).rgb*flareGain;
	if(shaftGain > 0.)
		c += texture(shafts, uv).rgb*shaftGain;
	float e = exposure*autoGain;
	if(localK > 0.)
		e *= texture(local, uv).a;
	c *= e;
	vec3 pre = c;
	c = useAgx == 1 ? agx(c) : aces(c);
	float pm = max(max(pre.r, pre.g), pre.b);
	if(hueKeep > 0. && pm > 1.)
	{
		float tm = max(max(c.r, c.g), c.b);
		float lp = dot(pre, vec3(.2126, .7152, .0722));
		if(hotTone == 1)
			c = mix(c, min(allenwpCurve(pre), vec3(1.)), smoothstep(20., 200., lp)*hueKeep);
		else
			c = mix(c, pre/pm*tm, smoothstep(1.5, 12., lp)*(1. - smoothstep(10., 80., lp)*.9)*hueKeep);
	}
	c *= 1. - dot(d, d)*vignette;
	c = pow(c, vec3(1./2.2));
	float l = dot(c, vec3(.2126, .7152, .0722));
	float frame = floor(time*24.);
	vec2 gp = gl_FragCoord.xy + 5.588238*vec2(mod(frame, 64.), mod(frame*7., 64.));
	float g0 = fract(52.9829189*fract(dot(gp, vec2(.06711056, .00583715))));
	float g1 = fract(52.9829189*fract(dot(gp + vec2(17., 31.), vec2(.06711056, .00583715))));
	float grain = (g0 + g1 - 1.)*grainK*smoothstep(.02, .18, l)*4.*l*(1. - l);
	vec2 dp = gl_FragCoord.xy + vec2(47., 113.)*mod(frame, 32.);
	float d0 = fract(52.9829189*fract(dot(dp, vec2(.06711056, .00583715))));
	float d1 = fract(52.9829189*fract(dot(dp + vec2(5., 11.), vec2(.06711056, .00583715))));
	fragColor = vec4(c + grain + (d0 + d1 - 1.)/255., 1.);
}
