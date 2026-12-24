// Copyright (c) 2026 OpenShores

#version 150

flat in float							dim;
out vec4								fragColor;

void main()
{
	fragColor = vec4(dim, dim, dim, 1.);
}
