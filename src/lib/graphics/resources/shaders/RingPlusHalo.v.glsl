// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform float							grow;

in vec3									position;
in vec3									texCoord;

out vec3								vertPos;

void main()
{
	vertPos = texCoord*grow;
	gl_Position = pmv*vec4(vertPos, 1.);
}
