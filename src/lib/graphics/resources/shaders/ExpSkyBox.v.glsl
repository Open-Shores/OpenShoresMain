// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							mv;
uniform mat4							p;
uniform sampler2D						adapt;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							skyCap;

in vec3									position;

out vec3								vertTexCoord;
flat out float							skyK;

void main()
{
	float ea = 1.;
	if(autoExp == 1)
		ea = clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
	skyK = min(1., skyCap/ea)/min(1., 1./ea);
	vertTexCoord = position;
	gl_Position = p*mv*vec4(position, 1.);
}
