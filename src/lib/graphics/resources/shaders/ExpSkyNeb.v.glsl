// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform vec3							right;
uniform vec3							up;
uniform float							quadSize;

in vec2									corner;
in vec3									center;
in vec3									color;

out vec3								vertColor;
out vec2								vertTexCoord;

void main()
{
	vertColor = color;
	vertTexCoord = corner*.5 + .5;
	gl_Position = pmv*vec4(center + (corner.x*right + corner.y*up)*quadSize, 1.);
}
