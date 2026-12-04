// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;

in vec3									position;
in vec3									texCoord;

out vec3								vertUnit;
out vec3								vertPos;

void main()
{
	vertUnit = position;
	vertPos = texCoord;
	gl_Position = pmv*vec4(texCoord, 1.);
}
