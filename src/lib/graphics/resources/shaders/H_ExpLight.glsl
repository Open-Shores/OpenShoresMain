// Copyright (c) 2026 OpenShores

#if defined(EXP_LIGHT) && !defined(EXP_LIGHT_HEADER)
#define EXP_LIGHT_HEADER 1
layout(std140) uniform ExpLightBlock
{
	vec4								expLightA;
	vec4								expLightB;
	vec4								expLightC;
	vec4								expLightD;
	vec4								expSkySH[9];
	vec4								expSkyRot[3];
	vec4								expGroundA;
	vec4								expGroundB;
	vec4								expGroundC;
};
uniform float							expInterior;

vec3 expDecode(vec3 c)
{
	return pow(max(c, vec3(0.)), vec3(2.2));
}

vec3 expEncode(vec3 c)
{
	return pow(max(c, vec3(0.)), vec3(1./2.2));
}

vec3 expSkyIrr(vec3 N)
{
	vec3 n = normalize(vec3(dot(expSkyRot[0].xyz, N), dot(expSkyRot[1].xyz, N), dot(expSkyRot[2].xyz, N)));
	vec3 band0 = expSkySH[0].rgb*.282095;
	vec3 band1 = (expSkySH[1].rgb*n.y + expSkySH[2].rgb*n.z + expSkySH[3].rgb*n.x)*.488603;
	vec3 band2 = (expSkySH[4].rgb*n.x*n.y + expSkySH[5].rgb*n.y*n.z + expSkySH[7].rgb*n.x*n.z)*1.092548;
	vec3 e = band0 + band1 + band2 + expSkySH[6].rgb*.315392*(3.*n.z*n.z - 1.) + expSkySH[8].rgb*.546274*(n.x*n.x - n.y*n.y);
	return max(e, vec3(0.));
}

uniform mat4							expLocalToEye;

vec3 expSkyLocal(vec3 d)
{
	return expSkyIrr(mat3(expLocalToEye)*d);
}

float expLommel(float nl, float nv)
{
	return nl/(nl + max(nv, .05));
}

vec3 expGlowLocked(vec3 glow)
{
	return expLightD.x > 0. ? glow*min(1., pow(expLightD.x, -1./2.2)) : glow;
}

vec3 expCity(vec3 ambient)
{
	vec3 c = expGroundC.rgb;
	float k = max((ambient.r - ambient.b)/max(c.r - c.b, 1e-3), 0.);
	vec3 base = vec3(max(ambient.b - k*c.b, 0.));
	return max(expDecode(base + k*c) - expDecode(base), vec3(0.));
}

vec3 expGroundFill(vec3 N)
{
	vec3 n = normalize(N);
	return expGroundA.rgb*clamp(dot(n, expGroundB.xyz)*.5 + .5, 0., 1.) + expSkyIrr(n) + vec3(expGroundB.w);
}

vec3 expLightLocal(vec3 color, vec3 ambient, vec3 N, vec3 up)
{
	if(expGroundA.w <= 0.)
		return color;
	float hemi = clamp(dot(normalize(N), normalize(up))*.5 + .5, 0., 1.);
	vec3 fill = (expGroundA.rgb + expSkySH[0].rgb*.282095)*hemi + vec3(expGroundB.w);
	return mix(color, expEncode(max(color - ambient, vec3(0.)) + fill), expGroundA.w);
}

vec3 expLight(vec3 color, vec3 ambient, vec3 N)
{
	if(expGroundA.w > 0.)
	{
		vec3 fill = expInterior > .5 ? expDecode(ambient) : expGroundFill(N) + expCity(ambient);
		return mix(color, expEncode(max(color - ambient, vec3(0.)) + fill), expGroundA.w);
	}
	if(expLightA.w <= 0.)
		return color;
	vec3 sky = max(pow(max(ambient, vec3(0.)), vec3(2.2)), expLightA.rgb*(1. - expInterior));
	float wrap = expLightB.w;
	float shine = clamp((dot(normalize(N), expLightC.xyz) + wrap)/(1. + wrap), 0., 1.);
	vec3 lin = max(color - ambient, vec3(0.)) + sky + expLightB.rgb*shine*(1. - expInterior);
	return mix(color, pow(max(lin, vec3(0.)), vec3(1./2.2)), expLightA.w);
}

vec3 expLightGround(vec3 color, vec3 ambient, vec3 N)
{
	return expGroundA.w > 0. ? expLight(color, ambient, N) : color;
}
#endif
