// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform sampler2D						texPlanet;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform vec3							airColor;
uniform float							airAmount;
uniform float							ambient;
uniform float							radius;
uniform float							fade;
uniform int								tintOnly;
uniform float							atmRadius;
#ifdef EXP_LIGHT
uniform vec4							expLit;
uniform vec3							expSky;
#endif

in vec2									vertUV;

out vec4								fragColor;

const float								PI = 3.1415926;

void main()
{
	vec3 d = camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y;
	float scale = length(d);
	vec3 ray = d/scale;
	float along = -dot(eyePos, ray);
	vec3 closest = eyePos + ray*along;
	float h = radius*radius - dot(closest, closest);
	if(h <= 0.)
		discard;
	float hit = along - sqrt(h);
	if(hit <= 0.)
		discard;
	float z = texture(texDepth, vertUV).r;
	if(tintOnly != 0)
	{
		float entry = along - sqrt(max(atmRadius*atmRadius - dot(closest, closest), 0.));
		if(z < 1. && depthP.y/(z*2. - 1. + depthP.x)*scale < entry)
			discard;
		vec3 up = normalize(eyePos + ray*hit);
		float sunLit = max(dot(up, sunDir), 0.);
		fragColor = vec4(airColor*min(sunColor*sunLit + vec3(ambient), vec3(1.)), fade);
		return;
	}
	if(z < 1. && depthP.y/(z*2. - 1. + depthP.x)*scale < hit*.9)
		discard;
	vec3 n = normalize(eyePos + ray*hit);
	vec2 uv = vec2(atan(n.y, n.x)/(2.*PI) + .5, asin(clamp(n.z, -1., 1.))/PI + .5);
	vec3 color = mix(textureLod(texPlanet, uv, 0.).rgb, airColor, airAmount);
	float lit = max(dot(n, sunDir), 0.);
#ifdef EXP_LIGHT
	if(expLit.z > 0.)
	{
		float f = mix(lit, lit/(lit + max(dot(n, -ray), .05)), expLit.y);
		vec3 lin = sunColor*expLit.x*f + expSky;
		vec3 game = min(sunColor*lit + vec3(ambient), vec3(1.));
		fragColor = vec4(color*mix(game, min(pow(lin, vec3(1./2.2)), vec3(1.)), expLit.z), fade);
		return;
	}
#endif
	fragColor = vec4(color*min(sunColor*lit + vec3(ambient), vec3(1.)), fade);
}
