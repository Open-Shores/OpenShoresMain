// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform sampler2D						texBlue;
uniform sampler3D						texNoise;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform int								volSamples;
uniform vec3							nebColor;
uniform float							nebDensity;
uniform float							reach;
uniform float							cellFeet;
uniform float							nearFeet;
uniform vec3							seedOffset;
uniform vec3							drift;

in vec2									vertUV;

out vec4								fragColor;
out vec4								fragDist;

float gas(vec3 p, out float tint)
{
	vec3 q = p/cellFeet + seedOffset + drift;
	vec4 a = texture(texNoise, q);
	vec4 b = texture(texNoise, q*2.73 + vec3(.37, .11, .73) - drift*.5);
	tint = a.b;
	float shape = a.r*.62 + b.g*.38;
	float lanes = smoothstep(.25, .75, a.a);
	return clamp((shape - .42)*2.6, 0., 1.)*mix(.35, 1., lanes);
}

void main()
{
	vec3 d = normalize(camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y);
	float sceneDist = 1e7;
	float z = texture(texDepth, vertUV).r;
	if(z < 1.)
		sceneDist = depthP.y/(z*2. - 1. + depthP.x)/dot(d, camF);
	fragColor = vec4(0.);
	fragDist = vec4(1e7, sceneDist, 0., 0.);

	float end = z < 1. ? min(reach, sceneDist) : reach;
	if(end <= 0.)
		return;
	int steps = max(volSamples, 4);
	float stepLen = end/float(steps);
	float blue = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
	float absorb = 3.2/reach;
	float T = 1.;
	vec3 sum = vec3(0.);
	float distSum = 0., distW = 0.;
	for(int i=0; i<steps; i++)
	{
		float t = (float(i) + blue)*stepLen;
		float tint;
		float g = gas(eyePos + d*t, tint);
		if(g <= 0.)
			continue;
		float edge = smoothstep(0., nearFeet, t)*(1. - smoothstep(reach*.55, reach, t));
		float sigma = g*nebDensity*absorb*edge;
		float alpha = 1. - exp(-sigma*stepLen);
		vec3 col = nebColor*mix(.55, 1.45, tint)*(.75 + .5*g);
		sum += col*alpha*T;
		distSum += t*alpha*T;
		distW += alpha*T;
		T *= 1. - alpha;
		if(T < .02)
			break;
	}
	if(distW > 0.)
		fragDist.r = distSum/distW;
	fragColor = vec4(sum, 1. - T);
}
