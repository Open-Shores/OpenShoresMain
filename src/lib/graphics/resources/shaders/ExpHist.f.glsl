// Copyright (c) 2026 OpenShores

#version 150

flat in float							weight;
out vec4								fragColor;

void main()
{
	fragColor = vec4(weight, 0., 0., 1.);
}
