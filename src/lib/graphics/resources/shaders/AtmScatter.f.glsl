// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform vec3							airColor;
uniform float							seaRadius;
uniform float							atmRadius;
uniform float							density;

in vec2									vertUV;

out vec4								fragColor;

const int								STEPS = 12;
uniform int								atmSteps;
uniform float							skyOnly;

vec2 sphereHit(vec3 o, vec3 d, float r)
{
	float along = -dot(o, d);
	vec3 closest = o + d*along;
	float h = r*r - dot(closest, closest);
	if(h < 0.)
		return vec2(0., -1.);
	h = sqrt(h);
	return vec2(along - h, along + h);
}

void main()
{
	vec3 d = camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y;
	float scale = length(d);
	vec3 ray = d/scale;
	vec2 shell = sphereHit(eyePos, ray, atmRadius);
	if(shell.y <= 0.)
		discard;
	float t0 = max(shell.x, 0.);
	float t1 = shell.y;
	vec2 ground = sphereHit(eyePos, ray, seaRadius);
	if(ground.y > 0. && ground.x > 0.)
		t1 = min(t1, ground.x);
	float z = texture(texDepth, vertUV).r;
	if(z < 1. && skyOnly > .5)
		discard;
	if(z < 1.)
	{
		float sceneT = depthP.y/(z*2. - 1. + depthP.x)*scale;
		if(sceneT + sceneT*sceneT*4e-7/(abs(depthP.y)*scale) < t1)
			t1 = sceneT;
	}
	if(t1 <= t0)
		discard;

	float thick = atmRadius - seaRadius;
	vec3 air = max(airColor, vec3(.04));
	vec3 scatterTint = air/max(max(air.r, air.g), air.b);
	vec3 extinction = scatterTint*scatterTint*1.9 + vec3(.12);
	int steps = atmSteps > 0 ? atmSteps : STEPS;
	float ds = (t1 - t0)/float(steps);
	float optical = 0.;
	vec3 glow = vec3(0.);
	vec3 forward = vec3(0.);
	for(int i=0; i<steps; i++)
	{
		vec3 P = eyePos + ray*(t0 + ds*(float(i) + .5));
		float r = length(P);
		float h = clamp((r - seaRadius)/thick, 0., 1.);
		float rho = exp(-h*5.)*density;
		float step_ = rho*ds/thick;
		optical += step_;
		vec3 up = P/r;
		float cosSun = dot(up, sunDir);
		float lit = smoothstep(-.14, .06, cosSun + h*.12);
		float sunPath = exp(-h*5.)*.42/max(cosSun*.92 + .16, .045) - .22*smoothstep(.2, .7, cosSun);
		vec3 reach = exp(-extinction*sunPath - vec3(optical*.35));
		glow += reach*lit*step_*(scatterTint*(.8 + .2*smoothstep(.0, .3, cosSun)) + vec3(.2)*(1. - smoothstep(.0, .35, cosSun)));
		forward += reach*lit*step_;
		glow += scatterTint*(1. - lit)*step_*.1*exp(-optical*.2);
	}
	float mu = dot(ray, sunDir);
	float rayleigh = .75*(1. + mu*mu);
	float g = .78;
	float mie = (1. - g*g)/pow(max(1. + g*g - 2.*g*mu, 1e-3), 1.5)*.08;
	vec3 color = sunColor*(glow*rayleigh*.8 + forward*mie*.5);
	color = 1. - exp(-color*1.25);
	float alpha = 1. - exp(-optical*.85);
	fragColor = vec4(color, alpha);
}
