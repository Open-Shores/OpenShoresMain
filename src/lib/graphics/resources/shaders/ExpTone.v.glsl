// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						adapt;
uniform int								autoExp;
uniform float							key;
uniform float							adaptStrength;
uniform vec2							evRange;

out vec2								vertUV;
flat out float							autoGain;

void main()
{
	vec2 p = vec2((gl_VertexID & 1)*4. - 1., (gl_VertexID & 2)*2. - 1.);
	vertUV = p*.5 + .5;
	float ea = 1.;
	if(autoExp == 1)
		ea = clamp(pow(key/max(texelFetch(adapt, ivec2(0), 0).r, 1e-6), adaptStrength), exp2(evRange.x), exp2(evRange.y));
	autoGain = ea;
	gl_Position = vec4(p, 0., 1.);
}
