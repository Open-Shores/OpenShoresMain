// Copyright (c) 2026 OpenShores

#version 150

uniform vec3							sparkColor;

in float								vertAlpha;

out vec4								fragColor;

void main()
{
	float r = length(gl_PointCoord - .5)*2.;
	float core = exp(-r*r*9.);
	float halo = exp(-r*r*2.2)*.35;
	fragColor = vec4(mix(sparkColor, vec3(1.), core*.55)*(core*1.6 + halo)*vertAlpha, 1.);
}
