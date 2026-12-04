// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texCloud;

in vec2									vertUV;

out vec4								fragColor;

void main()
{
	fragColor = texture(texCloud, vertUV);
}
