// Copyright (c) 2026 OpenShores

#version 150

uniform sampler1D						blackbody;
uniform float							glareK;
uniform float							glareR;
uniform float							saturation;
uniform float							spikeK;
uniform int								mode;
uniform int								dimDesat;

in vec2									centre;
in float								flux;
in float								temp;
in float								extent;
in vec3									tint;
in float								sig;
flat in float							outK;
flat in vec3							back;
out vec4								fragColor;

void main()
{
	vec2 d = gl_FragCoord.xy - centre;
	float r2 = dot(d, d);
	vec3 col = texture(blackbody, temp).rgb;
	float l = dot(col, vec3(.2126, .7152, .0722));
	float sk = smoothstep(-3.5, 2.5, log2(max(flux, 1e-6)));
	float sat = dimDesat == 2 ? mix(.12, 1.05, sk*sk) : dimDesat == 1 ? saturation*mix(.3, 1., smoothstep(.02, .5, flux))
			: saturation;
	col = max(mix(vec3(l), col, sat), 0.)*tint;
	float I;
	if(mode == 0)
	{
		float g = exp(-r2/(2.*sig*sig))/(6.2831853*sig*sig);
		float gl = glareK/(6.2831853*glareR*glareR)*pow(1. + r2/(glareR*glareR), -1.5);
		I = flux*(g*(1. - glareK) + gl)*(1. - smoothstep(extent*.75, extent, sqrt(r2)));
	}
	else
	{
		vec2 a = abs(d);
		float sx = exp(-a.y/.55)*pow(max(1. - a.x/extent, 0.), 2.5)*smoothstep(.5, 2.5, a.x);
		float sy = exp(-a.x/.55)*pow(max(1. - a.y/extent, 0.), 2.5)*smoothstep(.5, 2.5, a.y);
		I = flux*spikeK*(sx + sy)/extent;
	}
	fragColor = vec4(pow(back + max(col*I*outK, vec3(0.)), vec3(1./2.2)) - pow(back, vec3(1./2.2)), 1.);
}
