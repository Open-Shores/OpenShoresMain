// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform float							surfRadius;
uniform float							proxyScale;

in vec3									position;
in vec2									texCoord;

out vec3								vertPos;

void main()
{
	vertPos = position*surfRadius*proxyScale;
	gl_Position = pmv*vec4(vertPos, 1.);
}
