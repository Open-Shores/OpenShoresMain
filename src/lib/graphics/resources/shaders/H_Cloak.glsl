// Copyright (c) 2026 OpenShores

uniform vec4							cloak;

in vec4									vertCloakP;

float cloakHash(vec3 q)
{
	q = fract(q*.3183099 + .1);
	q *= 17.;
	return fract(q.x*q.y*q.z*(q.x + q.y + q.z));
}

float cloakNoise(vec3 q)
{
	vec3 i = floor(q);
	vec3 f = fract(q);
	f = f*f*(3. - 2.*f);
	return mix(mix(mix(cloakHash(i), cloakHash(i + vec3(1., 0., 0.)), f.x),
			mix(cloakHash(i + vec3(0., 1., 0.)), cloakHash(i + vec3(1., 1., 0.)), f.x), f.y),
		mix(mix(cloakHash(i + vec3(0., 0., 1.)), cloakHash(i + vec3(1., 0., 1.)), f.x),
		mix(cloakHash(i + vec3(0., 1., 1.)), cloakHash(i + vec3(1., 1., 1.)), f.x), f.y), f.z);
}

float cloakField()
{
	vec3 q = vertCloakP.xyz*cloak.w;
	float n = .65*cloakNoise(q) + .35*cloakNoise(q*2.7 + 17.);
	return clamp((n - .5)*1.7 + .5, 0., 1.);
}

float cloakThreshold()
{
	return cloak.x*1.04 - .02;
}

float cloakCut()
{
	if(cloak.w <= 0. || cloak.x <= 0.)
		return 0.;
	float n = cloakField();
	float t = cloakThreshold();
	if(cloak.y > 1.5)
		return (1. - smoothstep(0., .05, abs(n - t)))*step(cloak.x, .999)*.6;
	if(n >= t)
		return 1. - smoothstep(0., .05, n - t);
	if(cloak.y > .5)
	{
		float band = 1. - smoothstep(0., .2, abs(fract(n*2.5 - cloak.z*.3) - .5));
		float flick = cloakHash(vec3(floor(gl_FragCoord.xy*.5), floor(cloak.z*20.)));
		float rim = vertCloakP.w*vertCloakP.w;
		if(flick > band*rim*1.2)
			discard;
		return -1.;
	}
	discard;
	return 0.;
}

vec3 cloakColor(vec3 c, float e)
{
	const vec3 G = vec3(.35, .75, 1.);
	if(e < 0.)
		return min(c*.3 + G*.8 + vec3(.25), vec3(1.));
	c = min(c + G*e*.9, vec3(1.));
	return cloak.y > 1.5 ? mix(c, c*vec3(.82, .92, 1.1) + vec3(0., .01, .03), .3*cloak.x) : c;
}

void cloakCutShadow()
{
	if(cloak.w > 0. && cloak.x > 0. && cloak.y < 1.5 && cloakField() < cloakThreshold())
		discard;
}
