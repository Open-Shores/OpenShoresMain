// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform vec3							sunColor;
uniform vec3							airColor;
uniform float							orbitRadius;
uniform float							thickness;
uniform float							halfWidth;
uniform float							density;
uniform float							panelCount;
uniform float							panelAngle;

in vec2									vertUV;

out vec4								fragColor;

const int								STEPS = 7;

vec2 circleHit(vec2 o, vec2 d, float r)
{
	float a = dot(d, d);
	float b = dot(o, d)/a;
	float h = b*b - (dot(o, o) - r*r)/a;
	if(h < 0.)
		return vec2(1., -1.);
	h = sqrt(h);
	return vec2(-b - h, -b + h);
}

float daylight(vec2 q)
{
	float a = atan(q.x, -q.y);
	return smoothstep(-.25, .25, cos(panelCount*(a - panelAngle)));
}

void march(vec3 o, vec3 ray, float t0, float t1, vec3 extinction, vec3 tint, inout vec3 glow, inout float optical)
{
	if(t1 <= t0)
		return;
	float ds = (t1 - t0)/float(STEPS);
	for(int i=0; i<STEPS; i++)
	{
		vec3 P = o + ray*(t0 + ds*(float(i) + .5));
		float h = clamp((orbitRadius - length(P.xz))/thickness, 0., 1.);
		float rho = exp(-h*4.)*density;
		float step_ = rho*ds/thickness;
		optical += step_;
		float lit = daylight(P.xz);
		vec3 reach = exp(-extinction*.22 - vec3(optical*.03));
		glow += reach*lit*step_*tint*.2 + reach*(1. - lit)*step_*tint*.008;
	}
}

void main()
{
	vec3 d = camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y;
	float scale = length(d);
	vec3 ray = d/scale;
	vec3 o = eyePos - vec3(0., 0., orbitRadius);
	float z = texture(texDepth, vertUV).r;

	float t1 = 1e30;
	vec2 ground = circleHit(o.xz, ray.xz, orbitRadius);
	if(ground.y > 0.)
		t1 = min(t1, ground.y);
	if(abs(ray.y) > 1e-6)
	{
		float wall = ((ray.y > 0. ? halfWidth : -halfWidth) - o.y)/ray.y;
		if(wall > 0.)
			t1 = min(t1, wall);
	}
	if(z < 1.)
	{
		float reach = depthP.y/(z*2. - 1. + depthP.x)*scale;
		if(reach + reach*reach*4e-7/(abs(depthP.y)*scale) < t1)
			t1 = reach;
	}
	vec3 air = max(airColor, vec3(.04));
	vec3 tint = air/max(max(air.r, air.g), air.b);
	vec3 extinction = tint*tint*1.9 + vec3(.12);
	vec3 glow = vec3(0.);
	float optical = 0.;
	vec2 inner = circleHit(o.xz, ray.xz, orbitRadius - thickness);
	if(inner.y < inner.x || inner.y < 0.)
		march(o, ray, 0., t1, extinction, tint, glow, optical);
	else
	{
		march(o, ray, 0., min(max(inner.x, 0.), t1), extinction, tint, glow, optical);
		march(o, ray, inner.y, t1, extinction, tint, glow, optical);
	}
	if(optical <= 0.)
		discard;
	vec3 color = 1. - exp(-sunColor*glow*2.2);
	float alpha = 1. - exp(-optical*.1);
	fragColor = vec4(color, alpha);
}
