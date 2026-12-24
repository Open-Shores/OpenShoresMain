// Copyright (c) 2026 OpenShores

#version 150

in vec3									vertColor;
in vec2									vertCoord;
out vec4								fragColor;

void main()
{
	float a = exp(-dot(vertCoord, vertCoord)*4.5);
	fragColor = vec4(vertColor*a, a);
}
