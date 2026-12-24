// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pmv;
uniform float							R;
uniform float							proxyScale;

in vec3									position;

out vec3								vLocal;

void main()
{
	vLocal = normalize(position)*R*proxyScale;
	gl_Position = pmv*vec4(vLocal, 1.);
}
