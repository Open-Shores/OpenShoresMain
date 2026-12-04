// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							p;
uniform mat4							mv;
uniform float							inner;
uniform float							outer;

out vec3								vertPos;

void main()
{
	float angle = float(gl_VertexID/2)/720.*6.2831853;
	float radius = (gl_VertexID & 1) != 0 ? outer*1.0001 : inner*.9999;
	vertPos = vec3(cos(angle)*radius, sin(angle)*radius, 0.);
	gl_Position = p*mv*vec4(vertPos, 1.);
}
