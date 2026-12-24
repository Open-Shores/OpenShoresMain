// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						tex;
uniform float							gain;

in vec3									vertColor;
in vec2									vertTexCoord;
out vec4								fragColor;

void main()
{
	fragColor = texture(tex, vertTexCoord)*vec4(vertColor*gain, 1.);
}
