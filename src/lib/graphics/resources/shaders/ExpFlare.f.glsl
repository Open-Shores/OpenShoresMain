// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform float							threshold;
uniform float							aspect;
uniform vec4							srcRegion;
uniform float							burstAngle;

in vec2									vertUV;
out vec4								fragColor;

vec3 feat(vec2 t)
{
	vec2 e = smoothstep(vec2(0.), vec2(.06), t)*smoothstep(vec2(0.), vec2(.06), 1. - t);
	vec3 f = max(texture(src, srcRegion.xy + clamp(t, 0., 1.)*srcRegion.zw).rgb - threshold, 0.);
	return f/(1. + dot(f, vec3(.2126, .7152, .0722))/40.)*e.x*e.y;
}

vec3 chroma(vec2 t, vec2 dir, float k)
{
	return vec3(feat(t + dir*k).r, feat(t).g, feat(t - dir*k).b);
}

void main()
{
	vec2 tc = 1. - vertUV;
	vec2 gv = (vec2(.5) - tc)*.42;
	vec2 gd = normalize(gv + 1e-6);
	vec3 res = vec3(0.);
	vec3 tints[6] = vec3[6](vec3(1., .9, .78), vec3(.82, .9, 1.), vec3(.95, 1., .92), vec3(1., .88, .8), vec3(.86, .9, 1.),
		vec3(1., .95, .88));
	float scales[6] = float[6](1., -.6, 1.7, .35, -1.3, 2.4);
	float weights[6] = float[6](.13, .035, .035, .03, .05, .025);
	for(int i=0; i<6; i++)
	{
		vec2 o = vec2(.5) + (tc - vec2(.5))*scales[i];
		float w = pow(max(1. - length(vec2(.5) - o)/.70711, 0.), 6.);
		res += chroma(o, gd, .0008)*w*tints[i]*weights[i];
	}
	vec2 hv = normalize(gv*vec2(aspect, 1.) + 1e-6)/vec2(aspect, 1.)*.3;
	vec2 hp = tc + hv;
	float hw = length(vec2(.5) - hp)/.70711;
	hw = pow(max(1. - hw, 0.), 5.);
	res += (chroma(hp, gd, .0015) + chroma(hp + gd*.012, gd, .0015) + chroma(hp - gd*.012, gd, .0015))*hw*.01;
	vec2 d = (vertUV - .5)*vec2(aspect, 1.);
	float a = atan(d.y, d.x) + burstAngle;
	float s = .5 + .5*sin(a*9.)*sin(a*23. + 1.3);
	res *= .6 + .4*pow(s, 3.);
	fragColor = vec4(res, 1.);
}
