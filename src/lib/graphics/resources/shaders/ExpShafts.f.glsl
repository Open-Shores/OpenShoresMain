// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						src;
uniform vec4							sun[2];
uniform float							aspect;
uniform vec4							srcRegion;
uniform float							clampL;
uniform vec2							visLevel;
uniform vec4							occ[4];
uniform int								occCount;

in vec2									vertUV;
out vec4								fragColor;

void main()
{
	vec3 acc = vec3(0.);
	for(int k=0; k<2; k++)
	{
		if(sun[k].z <= 0.)
			continue;
		vec3 sc = texture(src, srcRegion.xy + clamp(sun[k].xy, 0., 1.)*srcRegion.zw).rgb;
		float vis = smoothstep(visLevel.x, visLevel.y, dot(sc, vec3(.2126, .7152, .0722)));
		if(vis <= 0.)
			continue;
		vec2 d = (sun[k].xy - vertUV)/40.;
		vec2 p = vertUV + d*fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233)))*43758.5453);
		float decay = 1.;
		vec3 s = vec3(0.);
		for(int i=0; i<40; i++)
		{
			vec3 c = texture(src, srcRegion.xy + clamp(p, 0., 1.)*srcRegion.zw).rgb;
			vec2 q = (p - sun[k].xy)*vec2(aspect, 1.);
			float lc = dot(c, vec3(.2126, .7152, .0722));
			float clearS = 1.;
			for(int j=0; j<4; j++)
			{
				if(j >= occCount)
					break;
				vec2 e = (p - occ[j].xy)*vec2(aspect, 1.);
				if(dot(e, e) < occ[j].w)
					clearS = 0.;
			}
			s += clearS*c*smoothstep(1.5, 6., lc)/(1. + lc/clampL)*decay*exp(-dot(q, q)*sun[k].w);
			decay *= .965;
			p += d;
		}
		vec2 o = (vertUV - sun[k].xy)*vec2(aspect, 1.);
		acc += s/40.*sun[k].z*vis*exp(-length(o)*1.6);
	}
	for(int j=0; j<4; j++)
	{
		if(j >= occCount)
			break;
		vec2 o = (vertUV - occ[j].xy)*vec2(aspect, 1.);
		acc *= smoothstep(occ[j].z*.97, occ[j].z*1.03, length(o));
	}
	fragColor = vec4(acc, 1.);
}
