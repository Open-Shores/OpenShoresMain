// Copyright (c) 2026 OpenShores

#version 150

uniform vec3							tint;
uniform int								motes;

in float								fade;
in float								bright;
out vec4								fragColor;

void main()
{
	float a = fade*bright;
	if(motes == 1)
	{
		vec2 q = gl_PointCoord*2. - 1.;
		a *= max(1. - dot(q, q), 0.);
	}
	fragColor = vec4(pow(max(tint*a, vec3(0.)), vec3(1./2.2)), 0.);
}
