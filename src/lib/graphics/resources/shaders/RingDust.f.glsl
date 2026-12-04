// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform sampler2D						texProfile;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform vec3							dustColor;
uniform float							ambient;
uniform float							inner;
uniform float							outer;
uniform float							thickness;
uniform float							seed;
uniform float							ringTime;

in vec2									vertUV;

out vec4								fragColor;

#DitherFrag

float hash1(float q)
{
	return fract(sin(q*127.1 + 311.7)*43758.5453);
}

float softNoise(float q)
{
	float i = floor(q);
	float f = q - i;
	f = f*f*(3. - 2.*f);
	return mix(hash1(i), hash1(i + 1.), f);
}

#ValueNoise

float wisps(vec3 P)
{
	vec3 q = P/9000. + ringTime*vec3(.006, .004, .002);
	return valueNoise(q)*.55 + valueNoise(q*2.3 + 4.)*.3 + valueNoise(q*5.1 + 9.)*.15;
}

float profileAt(float x)
{
	return x > 0. && x < 1. ? texture(texProfile, vec2(x, .5)).a : 0.;
}

void main()
{
	float half_h = max(thickness, 8000.);
	float eyeX = (length(eyePos.xy) - inner)/(outer - inner);
	float presence = (1. - smoothstep(half_h*.8, half_h*1.6, abs(eyePos.z)))*smoothstep(-.01, .01, eyeX)
			*(1. - smoothstep(.99, 1.01, eyeX));
	if(presence <= .002)
		discard;
	float z = texture(texDepth, vertUV).r;
	vec3 d = camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y;
	float scale = length(d);
	vec3 ray = d/scale;
	float reach = z >= 1. ? 900000. : depthP.y/(z*2. - 1. + depthP.x)*scale;
	if(abs(ray.z) > 1e-4)
		reach = min(reach, max(((ray.z > 0. ? half_h : -half_h) - eyePos.z)/ray.z, 0.));
	float around = 0.;
	for(int i=-2; i<=2; i++)
		around += profileAt(eyeX + float(i)*.012)*.2;
	float cloud = 0.;
	for(int i=0; i<5; i++)
	{
		float along = 900.*pow(3.1, float(i));
		if(along < reach)
			cloud += smoothstep(.34, .72, wisps(eyePos + ray*along))*(1. - exp(-along/5200.))*.2;
	}
	float fill = 1. - exp(-reach/65000.);
	float alpha = (fill*.72 + cloud*.75)*clamp(around*2.2 + .18, 0., 1.)*.95*presence;
	if(alpha <= .002)
		discard;
	float toward = max(dot(ray, sunDir), 0.);
	vec3 side = normalize(cross(sunDir, vec3(.31, .52, .8)));
	float spin = atan(dot(ray, cross(sunDir, side)), dot(ray, side));
	float shafts = .7 + .6*softNoise(spin*9. + seed*40.)*softNoise(spin*23. - seed*17.);
	vec3 color = dustColor*(vec3(ambient)*.55 + sunColor*(.09 + pow(toward, 5.)*.75*shafts + pow(toward, 40.)*.9));
	fragColor = vec4(color + ditherNoise(), alpha);
}
