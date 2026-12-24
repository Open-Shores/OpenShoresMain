// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						tex;
uniform int								absorb;
uniform int								soft;

in vec2									uv;
in vec4									col;
out vec4								fragColor;

void main()
{
	vec4 t = texture(tex, uv);
	if(soft == 1)
	{
		vec2 c = uv*2. - 1.;
		t.a = exp(-dot(c, c)*4.5)*1.07;
	}
	if(absorb == 1)
		fragColor = vec4(t.a*col.a, 0., 0., 1.);
	else
		fragColor = vec4(col.rgb*t.a*col.a, t.a*col.a);
}
