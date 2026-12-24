//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: FarGlobeLitLava.v.glsl,v 1.8 2016/09/09 00:09:46 daveh Exp $
// Copyright (c) 2026 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#version 150

#ifndef PER_PIXEL_LIGHTING
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// Lighting Structures and Functions

struct SunLight
{
	bool								enabled;        		// 1 if enabled
	float								attenuation;    		// light attenuation
	vec3								color;          		// color of light emitted
	vec3								position;       		// position of light source, center of sun in object space
	float								radius;         		// radius of sun
};

struct LightSources
{
	float								ambient;
	SunLight							sun0;
	SunLight							sun1;
	SunLight							sun2;
};

void computeSunLight(SunLight sun,
			vec3 P,
			vec3 N,
		out vec3 oDiffuse)
{
	// Compute the diffuse lighting from center of sun.
	vec3 toSun = sun.position - P;
	float distSun = length(toSun);
	vec3 L = toSun/distSun;
	float NdotL = dot(N, L);

	// Compute attenuation.
	float attenuation = 1 / (sun.attenuation * pow(distSun,2));

	// Account for radius of solar disk.
	float diskInv = inversesqrt(distSun*distSun + sun.radius*sun.radius);
	float diskCos = distSun*diskInv, diskSin = sun.radius*diskInv;
	float sunCos = clamp(NdotL, -1., 1.);
	NdotL = max(NdotL, sunCos*diskCos + sqrt(1. - sunCos*sunCos)*diskSin);

	// Compute final diffuse lighting result.
	float lighting = max(0.0, NdotL);
	oDiffuse = sun.color * lighting * attenuation;
}

#ifdef EXP_LIGHT
#ExpLight
uniform vec4							expEye;

vec3 expSunLunar(SunLight sun, vec3 P, vec3 N, vec3 V)
{
	if(!sun.enabled || sun.attenuation <= 0.)
		return vec3(0.);
	vec3 toSun = sun.position - P;
	float d = max(length(toSun), 1e-6);
	vec3 L = toSun/d;
	float ang = atan(sun.radius, d);
	float mu = dot(N, L);
	float nl = max(max(mu, cos(acos(clamp(mu, -1., 1.)) - ang) - (1. - cos(ang))), 0.);
	float f = mix(nl, nl/(nl + max(dot(N, V), .05)), expEye.w);
	vec3 E = sun.color/(sun.attenuation*d*d);
	return E*f;
}

vec3 expLunar(LightSources light, vec3 P, vec3 N, vec3 color)
{
	if(expLightA.w <= 0.)
		return color;
	vec3 V = normalize(expEye.xyz - P);
	vec3 lin = expSunLunar(light.sun0, P, N, V) + expSunLunar(light.sun1, P, N, V) + expSunLunar(light.sun2, P, N, V)
			+ expLightA.rgb;
	return mix(color, pow(max(lin, vec3(0.)), vec3(1./2.2)), expLightA.w);
}
#endif

vec3 computeSolarLighting(LightSources light,
			vec3 P,
			vec3 N)
{
	// Get a diffuse contribution from each sun that is enabled.
	vec3 diffuseLight = vec3(0,0,0);
	vec3 diffuseSum = vec3(0,0,0);

	// Suns
	{
		if(light.sun0.enabled)
		{
			// This sun light is enabled.
			computeSunLight(light.sun0, P, N, diffuseLight);
			diffuseSum += diffuseLight;
		}
		if(light.sun1.enabled)
		{
			// This sun light is enabled.
			computeSunLight(light.sun1, P, N, diffuseLight);
			diffuseSum += diffuseLight;
		}
		if(light.sun2.enabled)
		{
			// This sun light is enabled.
			computeSunLight(light.sun2, P, N, diffuseLight);
			diffuseSum += diffuseLight;
		}
	}

	// Calculate final color of lit vertex.
	vec3 color = vec3(light.ambient,light.ambient,light.ambient) + diffuseSum;

	// Clamp color values
#ifdef EXP_LIGHT
	color = expLunar(light, P, N, color);
#endif
	return clamp(color, vec3(0,0,0), vec3(1,1,1));
}
#endif

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

uniform float							atmosphereRadius;		// Radius of the atmosphere.
uniform mat4							pmv;					// Projection model view matrix.
#ifndef PER_PIXEL_LIGHTING
uniform LightSources					light;					// Light sources.
#endif

in vec3									position;				// Incoming vertex location.
in vec2									texCoord;				// Incoming texture coordinate.

#ifdef PER_PIXEL_LIGHTING
out vec4								vertLitScale;
out vec3								vertLitP;
out vec3								vertLitN;
#else
out vec4								vertColor;				// Outgoing vertex color.
#endif
out vec2								vertTexCoord;			// Outgoing texture coordinate.

void main()
{
	// Calculate lighting using object space position and normal.
	// The object used with this shader is a globe of unit radius centered at 0,0. That means the incoming vertex locations are
	// also the normals at those vertexes. The atmosphereRadius enables us to calculate the actual size of this globe.
	vec3 posRad = position * atmosphereRadius;
#ifdef PER_PIXEL_LIGHTING
	vertLitScale = vec4(1, 1, 1, 1);
	vertLitP = posRad;
	vertLitN = position;
#else
	vertColor = vec4(computeSolarLighting(light, posRad, position), 1);
#endif

	vertTexCoord = texCoord;			// Pass unmodified texture coordinate to the fragment shader.

	// Calculate homogeneous vertex position using projection and model view matrices.
	// Position is a unit vector from the center of the globe; it must be multiplied by the radius for true positioning.
	gl_Position = pmv * vec4(posRad, 1);
}
