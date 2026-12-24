// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform float							sizeScale;

in vec2									corner;
in vec3									position;
in vec4									colorSize;

out vec3								vertColor;
out vec2								vertCoord;

void main()
{
	vertColor = colorSize.rgb;
	vertCoord = corner;
	vec4 clip = pmv*vec4(position, 1.);
	gl_Position = clip.w > 0. ? clip + vec4(corner*colorSize.a*sizeScale*clip.w, 0., 0.) : vec4(2., 2., 2., 1.);
}
