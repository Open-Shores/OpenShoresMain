// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform ivec2							grid;
uniform ivec2							origin;

flat out float							weight;

void main()
{
	int id = gl_VertexID >> 1;
	vec2 uv = (vec2(id % grid.x, id/grid.x) + .5)/vec2(grid);
	vec3 c = origin.x >= 0 ? texelFetch(src, origin + ivec2(id % grid.x, id/grid.x), 0).rgb : textureLod(src, uv, 0.).rgb;
	float l = dot(c, vec3(.2126, .7152, .0722));
	float b = clamp((log2(max(l, 1e-9)) + 17.)*2., 0., 63.);
	float f = fract(b);
	int k = gl_VertexID & 1;
	weight = k == 0 ? 1. - f : f;
	gl_PointSize = 1.;
	gl_Position = vec4((min(floor(b) + float(k), 63.) + .5)/32. - 1., 0., 0., 1.);
}
