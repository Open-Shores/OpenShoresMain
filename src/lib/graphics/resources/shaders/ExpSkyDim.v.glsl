// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						adapt;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							exposure;
uniform float							skyCap;

flat out float							dim;

void main()
{
	vec2 p = vec2((gl_VertexID & 1)*4. - 1., (gl_VertexID & 2)*2. - 1.);
	float ea = 1.;
	if(autoExp == 1)
		ea = clamp(pow(.025/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), .6), exp2(evRange.x), exp2(evRange.y));
	dim = pow(min(1., skyCap/max(ea*exposure, 1e-6)), 1./2.2);
	gl_Position = vec4(p, 0., 1.);
}
