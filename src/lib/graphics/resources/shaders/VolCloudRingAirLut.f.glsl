// Copyright (c) 2026 OpenShores

#version 150

#VolCloudCommon
#VolCloudRing
#VolCloudAir
#VolCloudRingSide

uniform vec3							eyePos;
uniform float							eyeAlt;
uniform vec3							lutUp;
uniform vec3							lutE;
uniform vec3							lutN;
uniform float							lutHorizon;
uniform int								lutPass;
uniform float							lutZ;
uniform int								lutSteps;
uniform float							airTopAlt;
uniform sampler2D						texCarry;

in vec2									vertUV;

out vec4								lut0;
out vec4								lut1;
out vec4								lut2;
out vec4								lut3;
out vec4								lut4;
out vec4								lut5;
out vec4								lut6;
out vec4								lut7;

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

vec3 gD;
float gFirst;
float gA1;
float gLen;
vec3 gS = vec3(0.);
float gOD = 0.;
float gT = 0.;

void walkTo(float s)
{
	float s0 = gT;
	if(s0 < gFirst)
	{
		float e = min(s, gFirst);
		gS += airSpan(eyePos, gD, s0, e, lutSteps, .5, gOD);
		s0 = e;
	}
	if(s > s0)
		gS += airSpan(eyePos, gD, gA1 + (s0 - gFirst), gA1 + (s - gFirst), lutSteps, .5, gOD);
	gT = s;
}

vec4 lutTo(int k)
{
	float u = float(k)/(lutZ - 1.);
	float s = gLen*u*u;
	if(k > 0)
		walkTo(s);
	gT = s;
	return vec4(gS, gOD/airH);
}

void main()
{
	const float HALF_PI = 1.5707963;
	float v = vertUV.y, e;
	if(v < .5)
	{
		float x = 1. - 2.*v;
		e = lutHorizon - x*x*(lutHorizon + HALF_PI);
	}
	else
	{
		float x = 2.*v - 1.;
		e = lutHorizon + x*x*(HALF_PI - lutHorizon);
	}
	float phi = vertUV.x*6.2831853;
	gD = lutUp*sin(e) + (lutE*cos(phi) + lutN*sin(phi))*cos(e);
	float end = 1e9;
	if(abs(gD.y) > 1e-5)
	{
		float wall = ((gD.y > 0. ? ringBandY : -ringBandY)*.5 - eyePos.y)/gD.y;
		if(wall > 0.)
			end = min(end, wall);
	}
	float f0, f1, a0, a1;
	if(hitCylinder(gD, 0., f0, f1))
		end = min(end, f1);
	gFirst = end;
	gA1 = end;
	gLen = end;
	if(hitCylinder(gD, airTopAlt, a0, a1) && a1 > 0.)
	{
		gFirst = min(max(a0, 0.), end);
		gA1 = a1;
		gLen = gFirst;
	}
	int first = lutPass*8;
	if(first > 0)
	{
		vec4 c = texelFetch(texCarry, ivec2(gl_FragCoord.xy), 0);
		float u = float(first - 1)/(lutZ - 1.);
		gS = c.rgb;
		gOD = c.a*airH;
		gT = gLen*u*u;
	}
	lut0 = lutTo(first);
	lut1 = lutTo(first + 1);
	lut2 = lutTo(first + 2);
	lut3 = lutTo(first + 3);
	lut4 = lutTo(first + 4);
	lut5 = lutTo(first + 5);
	lut6 = lutTo(first + 6);
	lut7 = lutTo(first + 7);
}
