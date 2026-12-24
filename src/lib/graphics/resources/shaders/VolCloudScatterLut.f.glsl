// Copyright (c) 2026 OpenShores

#version 150

#VolCloudAir
#VolCloudGlobeSide

uniform sampler2D						texDepth;
uniform sampler2D						texScene;
uniform sampler2D						texBlue;
uniform sampler3D						texAirLut;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							airTopR;
uniform float							airFromOn;
uniform vec3							airFromRel;
uniform float							airOff;
uniform vec3							lutUp;
uniform vec3							lutE;
uniform vec3							lutN;
uniform float							lutHorizon;
uniform vec3							lutSize;

in vec2									vertUV;

out vec4								fragColor;

vec3 airSkyDir(vec3 o, vec3 d)
{
	float r = length(o);
	vec3 up = o/r;
	float k = clamp(airGround/r, 0., 1.);
	float sMin = .002 - sqrt(max(1. - k*k, 0.));
	float sE = dot(d, up);
	if(sE >= sMin)
		return d;
	vec3 h = d - up*sE;
	float hl = length(h);
	h = hl > 1e-5 ? h/hl : normalize(cross(up, vec3(.31, .52, .8)));
	return h*sqrt(1. - sMin*sMin) + up*sMin;
}

void main()
{
	if(airOff > .5)
	{
		vec3 src0 = texture(texScene, vertUV).rgb;
		float blue0 = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
		fragColor = vec4(mix(src0, airOccluded(src0, vertUV), airStrength) + (blue0 - .5)/255., 1.);
		return;
	}
	const float HALF_PI = 1.5707963;
	vec3 d = normalize(camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y);
	float z = texture(texDepth, vertUV).r;
	float b = dot(eyePos, d), cc = dot(eyePos, eyePos);
	float disc = b*b - (cc - airTopR*airTopR);
	float t1 = -b + sqrt(max(disc, 0.));
	float g = b*b - (cc - airGround*airGround);
	bool hit = g > 0. && -b - sqrt(g) > 0.;
	if(hit)
		t1 = -b - sqrt(g);
	float tmax = t1;
	if(z < 1.)
		t1 = min(t1, depthP.y/(z*2. - 1. + depthP.x)/dot(d, camF));
	vec3 o = eyePos;
	if(airFromOn > .5)
	{
		o = eyePos + airFromRel;
		float ta = 1e30;
		if(z < 1. || hit)
		{
			vec3 pa = d*t1 - airFromRel;
			ta = max(length(pa), 1e-3);
			d = pa/ta;
		}
		else
			d = airSkyDir(o, d);
		b = dot(o, d);
		cc = dot(o, o);
		disc = b*b - (cc - airTopR*airTopR);
		tmax = -b + sqrt(max(disc, 0.));
		g = b*b - (cc - airGround*airGround);
		hit = g > 0. && -b - sqrt(g) > 0.;
		if(hit)
			tmax = -b - sqrt(g);
		t1 = min(ta, tmax);
	}
	float e = asin(clamp(dot(d, lutUp), -1., 1.));
	float v;
	if(hit)
		v = clamp(.5 - .5*sqrt(max((lutHorizon - e)/(lutHorizon + HALF_PI), 0.)), .5/lutSize.y, .5 - .5/lutSize.y);
	else
		v = clamp(.5 + .5*sqrt(max((e - lutHorizon)/(HALF_PI - lutHorizon), 0.)), .5 + .5/lutSize.y, 1. - .5/lutSize.y);
	float u = sqrt(clamp(t1/max(tmax, 1e-3), 0., 1.));
	vec4 a = texture(texAirLut, vec3(atan(dot(d, lutN), dot(d, lutE))*.15915494, v, (u*(lutSize.z - 1.) + .5)/lutSize.z));
	float od = a.a*airH;
	vec3 s = a.rgb + airRest(o, d, od);
	vec3 T = airViewT(od);
	float blue = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
	vec3 src = texture(texScene, vertUV).rgb;
	if(z < 1.)
		src = src*(1. + airLift*40.) + airLift*vec3(.024, .027, .034);
	vec3 col = airOccluded(src, vertUV)*T + airTone(s);
	col = mix(src, col, airStrength);
	fragColor = vec4(col + (blue - .5)/255., 1.);
}
