// Copyright (c) 2026 OpenShores

#version 150

#VolCloudAir
#VolCloudGlobeSide

uniform vec3							eyePos;
uniform vec3							lutUp;
uniform vec3							lutE;
uniform vec3							lutN;
uniform float							lutHorizon;
uniform int								lutPass;
uniform float							lutZ;
uniform int								lutSteps;
uniform float							airTopR;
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

vec3 gD;
float gMax;
vec3 gS = vec3(0.);
float gOD = 0.;
float gT = 0.;

vec4 lutTo(int k)
{
	float u = float(k)/(lutZ - 1.);
	float t = gMax*u*u;
	if(k > 0)
		gS += airSpan(eyePos, gD, gT, t, lutSteps, .5, gOD);
	gT = t;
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
	float b = dot(eyePos, gD), cc = dot(eyePos, eyePos);
	gMax = -b + sqrt(max(b*b - (cc - airTopR*airTopR), 0.));
	if(v < .5)
		gMax = min(gMax, max(-b - sqrt(max(b*b - (cc - airGround*airGround), 0.)), 0.));
	int first = lutPass*8;
	if(first > 0)
	{
		vec4 c = texelFetch(texCarry, ivec2(gl_FragCoord.xy), 0);
		float u = float(first - 1)/(lutZ - 1.);
		gS = c.rgb;
		gOD = c.a*airH;
		gT = gMax*u*u;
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
