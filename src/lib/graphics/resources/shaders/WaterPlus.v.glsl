// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							p;
uniform mat4							mv;
uniform vec3							eyeHi;
uniform vec3							eyeLo;
uniform vec3							viewEye;

in vec3									position;
in vec2									texCoord;

out vec3								vertPos;
out vec3								vertView;
out vec2								vertTex;

void main()
{
	vertPos = position;
	vec3 v3 = mat3(mv)*((position - eyeHi) - eyeLo) + viewEye;
	vec4 v = vec4(v3, 1.);
	vertView = v.xyz;
	vertTex = texCoord;
	gl_Position = p*v;
}
