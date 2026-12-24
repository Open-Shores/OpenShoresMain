// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pr;
uniform vec2							viewport;
uniform float							sigma;
uniform float							glareK;
uniform float							glareR;
uniform float							gain;
uniform int								mode;
uniform float							spikeLen;
uniform samplerCube						sky;
uniform vec3							redden;
uniform int								extinct;
uniform int								nearMode;
uniform float							glareFloor;
uniform sampler2D						adapt;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							skyCap;
uniform float							opacity;

in vec2									corner;
in vec4									starDir;
in vec2									starInfo;

out vec2								centre;
out float								flux;
out float								temp;
out float								extent;
out vec3								tint;
out float								sig;
flat out float							outK;
flat out vec3							back;

void main()
{
	float ea = 1.;
	if(autoExp == 1)
		ea = clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
	outK = opacity/min(1., 1./ea);
	vec3 dir = starDir.xyz;
	flux = starDir.w*gain*min(1., skyCap/ea);
	sig = sigma;
	if(nearMode == 1)
	{
		float dd = max(length(dir), .05);
		dir /= dd;
		flux /= dd*dd;
		sig = sigma*clamp(1. + .22*log2(max(flux/40., 1.)), 1., 2.4);
	}
	vec4 clip = pr*vec4(dir, 0.);
	temp = starInfo.x;
	vec4 bg = textureLod(sky, starDir.xyz, 1.);
	back = max(bg.rgb, vec3(0.))*min(1., skyCap/ea)*outK;
	tint = vec3(1.);
	if(extinct == 1)
		tint = exp(-bg.a*starInfo.y*redden);
	extent = 0.;
	centre = vec2(0.);
	if(clip.w <= 0.)
	{
		gl_Position = vec4(2., 2., 2., 1.);
		return;
	}
	vec2 ndc = clip.xy/clip.w;
	centre = (ndc*.5 + .5)*viewport;
	float R;
	if(mode == 0)
	{
		float glare = glareK*flux*max(tint.r, tint.b)/(6.2831853*glareR*glareR*.0015);
		R = min(3.*sig + 1. + glareR*pow(max(glare, glareFloor), 1./3.), 96.);
	}
	else
		R = min(spikeLen*sqrt(flux*max(tint.r, tint.b)), 300.);
	extent = R;
	gl_Position = vec4((centre + corner*R)/viewport*2. - 1., 0., 1.);
}
