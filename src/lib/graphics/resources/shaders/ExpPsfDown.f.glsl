// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform vec2							texel;
uniform float							inMax;

in vec2									vertUV;
out vec4								fragColor;

vec3 tx(vec2 p)
{
	return pow(clamp(texture(src, p).rgb, 0., inMax), vec3(2.2));
}

void main()
{
	vec2 uv = vertUV;
	vec3 r = tx(uv)*.5 + (tx(uv + texel) + tx(uv - texel) + tx(uv + vec2(texel.x, -texel.y))
		+ tx(uv + vec2(-texel.x, texel.y)))*.125;
	fragColor = vec4(r, 1.);
}
