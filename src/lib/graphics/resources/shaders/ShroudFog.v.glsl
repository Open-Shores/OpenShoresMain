// Copyright (c) 2026 OpenShores

#version 150

uniform float							fogDepth;

void main()
{
	vec2 p = vec2((gl_VertexID & 1)*4. - 1., (gl_VertexID & 2)*2. - 1.);
	gl_Position = vec4(p, fogDepth, 1.);
}
