// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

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
#ifdef EXP_LIGHT
uniform vec3							sunPos;
uniform float							sunAtten;
uniform float							sunSize;
uniform float							planetRadius;
uniform float							lightCap;
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[8];

vec3 expRingSun(vec3 P, out vec3 L)
{
	vec3 toSun = sunPos - P;
	float dist = max(length(toSun), 1e-6);
	L = toSun/dist;
	if(sunAtten <= 0.)
		return vec3(0.);
	float sunAng = sunSize/dist;
	float s = 1.;
	float behind = -dot(P, L);
	if(behind > 0. && planetRadius > 0.)
	{
		float w = sunAng*behind + planetRadius*.004;
		s = smoothstep(planetRadius - w, planetRadius + w, length(cross(P, L)));
	}
	for(int b=0; b<8; b++)
	{
		if(b >= shadowBodyLocalCount)
			break;
		vec3 d = shadowBodyLocal[b].xyz - P;
		float along = dot(d, L);
		float pen = sunAng*max(along, 0.) + shadowBodyLocal[b].w*.01;
		float lat = length(d - L*along);
		float um = min(shadowBodyLocal[b].w/max(sunAng*along, 1e-6), 1.);
		s *= along > 0. ? 1. - um*um*(1. - smoothstep(shadowBodyLocal[b].w - pen, shadowBodyLocal[b].w + pen, lat)) : 1.;
	}
	return sunColor*min(1./max(sunAtten*dist*dist, 1e-30), lightCap)*s;
}
#endif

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
#ifdef EXP_LIGHT
	if(expLightD.x > 0.)
	{
		vec3 L;
		vec3 E = expRingSun(eyePos, L);
		float towardL = max(dot(ray, L), 0.);
		vec3 fill = (expSkyLocal(ray) + expSkyLocal(-ray))*.5;
		color = expEncode(expDecode(dustColor)*(fill + E*(.09 + pow(towardL, 5.)*.75*shafts + pow(towardL, 40.)*.9)));
	}
#endif
	fragColor = vec4(color + ditherNoise(), alpha);
}
