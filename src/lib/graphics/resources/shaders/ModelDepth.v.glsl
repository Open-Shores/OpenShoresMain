// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							mv;
uniform mat4							p;

in vec3									position;

uniform mat4							cloakEye;
out vec4								vertCloakP;

void main()
{
	vec4 eyeP = mv * vec4(position, 1);
	vertCloakP = vec4((cloakEye * eyeP).xyz, 0.);
	gl_Position = p * eyeP;
}
