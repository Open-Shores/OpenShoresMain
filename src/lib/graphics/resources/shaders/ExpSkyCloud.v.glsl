// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							p;
uniform mat4							mv;
uniform float							quadSize;
uniform float							minAng;

in vec2									corner;
in vec3									center;
in vec4									tint;

out vec2								uv;
out vec4								col;

void main()
{
	vec3 n = normalize(-center);
	vec3 a = abs(n.z) < .9 ? vec3(0., 0., 1.) : vec3(1., 0., 0.);
	vec3 right = normalize(cross(n, a));
	vec3 up = normalize(cross(n, right));
	float k = max(1., minAng*length(center)/quadSize);
	vec3 position = center + (corner.x*right + corner.y*up)*quadSize*k;
	uv = corner*.5 + .5;
	col = tint;
	col.a /= k*k;
	gl_Position = p*mv*vec4(position, 1.);
}
