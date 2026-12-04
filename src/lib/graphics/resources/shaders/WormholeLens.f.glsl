// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texCopy;
uniform vec2							lensCenter;
uniform float							lensRadius;
uniform float							lensAmount;
uniform vec4							viewRect;

in vec2									vertUV;

out vec4								fragColor;

void main()
{
	vec2 px = gl_FragCoord.xy;
	vec2 dv = px - lensCenter;
	float d = length(dv);
	float rs = max(lensRadius, 1.);
	if(d > rs*3.5)
		discard;
	float k = lensAmount*rs*rs*.4/max(d, rs*.35)*exp(-max(d - rs, 0.)/(rs*1.2));
	vec2 sp = px - dv/max(d, 1e-3)*k;
	vec2 uv = clamp((sp - viewRect.xy)/viewRect.zw, vec2(0.), vec2(1.));
	fragColor = vec4(texture(texCopy, uv).rgb, 1. - smoothstep(rs*2.2, rs*3.5, d));
}
