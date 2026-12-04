// Copyright (c) 2026 OpenShores

#version 150

#VolCloudCommon
#VolCloudRing
#VolCloudAir
#VolCloudRingSide

uniform sampler2D						texDepth;
uniform sampler2D						texScene;
uniform sampler2D						texBlue;
uniform vec3							eyePos;
uniform float							eyeAlt;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							airTopAlt;
uniform float							airFromOn;
uniform vec3							airFromRel;
uniform float							airFromAlt;

in vec2									vertUV;

out vec4								fragColor;

bool hitCylinder(vec3 d, float alt, out float t0, out float t1)
{
	float a = dot(d.xz, d.xz);
	if(a < 1e-8)
		return false;
	float b = eyePos.x*d.x + (eyePos.z - ringR)*d.z;
	float c = (alt - eyeAlt)*(2.*ringR - eyeAlt - alt);
	float disc = b*b - a*c;
	if(disc <= 0.)
		return false;
	float s = sqrt(disc);
	float q = -(b + (b >= 0. ? s : -s));
	float r0 = q/a, r1 = c/q;
	t0 = min(r0, r1);
	t1 = max(r0, r1);
	return true;
}

bool hitCylinderAt(vec3 o, float oAlt, vec3 d, float alt, out float t0, out float t1)
{
	float a = dot(d.xz, d.xz);
	if(a < 1e-8)
		return false;
	float b = o.x*d.x + (o.z - ringR)*d.z;
	float c = (alt - oAlt)*(2.*ringR - oAlt - alt);
	float disc = b*b - a*c;
	if(disc <= 0.)
		return false;
	float s = sqrt(disc);
	float q = -(b + (b >= 0. ? s : -s));
	float r0 = q/a, r1 = c/q;
	t0 = min(r0, r1);
	t1 = max(r0, r1);
	return true;
}

void airFromWalk(vec3 d, float end, float j, inout vec3 s, inout float od)
{
	vec3 rel = d*end - airFromRel;
	float ta = max(length(rel), 1e-3);
	vec3 da = rel/ta;
	vec3 o = eyePos + airFromRel;
	float a0, a1;
	if(hitCylinderAt(o, airFromAlt, da, airTopAlt, a0, a1) && a1 > 0.)
	{
		float first = min(max(a0, 0.), ta);
		s += airSpan(o, da, 0., first, 5, j, od);
		if(a1 < ta)
			s += airSpan(o, da, a1, ta, 4, j, od);
	}
	else
		s += airSpan(o, da, 0., ta, 8, j, od);
	s += airRest(o, da, od);
}

void main()
{
	vec3 d = normalize(camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y);
	float z = texture(texDepth, vertUV).r;
	float end = 1e9;
	if(z < 1.)
		end = depthP.y/(z*2. - 1. + depthP.x)/dot(d, camF);
	if(end > 150000.)
		end = 1e9;
	if(abs(d.y) > 1e-5)
	{
		float wall = ((d.y > 0. ? ringBandY : -ringBandY)*.5 - eyePos.y)/d.y;
		if(wall > 0.)
			end = min(end, wall);
	}
	float f0, f1, a0, a1;
	if(hitCylinder(d, 0., f0, f1))
		end = min(end, f1);
	float blue = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
	float od = 0.;
	vec3 s = vec3(0.);
	float j = fract(blue + .5);
	if(airFromOn > .5)
		airFromWalk(d, end, j, s, od);
	else
	{
		if(hitCylinder(d, airTopAlt, a0, a1) && a1 > 0.)
		{
			float first = min(max(a0, 0.), end);
			s += airSpan(eyePos, d, 0., first, 5, j, od);
			if(a1 < end)
				s += airSpan(eyePos, d, a1, end, 4, j, od);
		}
		else
			s += airSpan(eyePos, d, 0., end, 8, j, od);
		s += airRest(eyePos, d, od);
	}
	vec3 T = airViewT(od);
	vec3 src = texture(texScene, vertUV).rgb;
	if(z < 1.)
		src = src*(1. + airLift*40.) + airLift*vec3(.024, .027, .034);
	vec3 col = mix(src, airOccluded(src, vertUV)*T + airTone(s), airStrength);
	fragColor = vec4(col + (blue - .5)/255., 1.);
}
