// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform sampler2D						texBlue;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							aoRadius;
uniform int								aoLow;

in vec2									vertUV;

out vec4								fragColor;

vec3 viewAt(vec2 uv)
{
	float z = texture(texDepth, uv).r;
	float eyeZ = depthP.y/(z*2. - 1. + depthP.x);
	return vec3((uv*2. - 1.)*tanHalf*eyeZ, eyeZ);
}

void main()
{
	float z = texture(texDepth, vertUV).r;
	fragColor = vec4(1.);
	if(z >= 1.)
		return;
	vec3 P = viewAt(vertUV);
	if(P.z > 2500.)
		return;
	vec2 tex = 1./vec2(textureSize(texDepth, 0));
	vec3 Px = viewAt(vertUV + vec2(tex.x, 0.)) - P, Py = viewAt(vertUV + vec2(0., tex.y)) - P;
	vec3 Pxn = P - viewAt(vertUV - vec2(tex.x, 0.)), Pyn = P - viewAt(vertUV - vec2(0., tex.y));
	vec3 dx = dot(Px, Px) < dot(Pxn, Pxn) ? Px : Pxn, dy = dot(Py, Py) < dot(Pyn, Pyn) ? Py : Pyn;
	vec3 N = normalize(cross(dx, dy));
	if(N.z > 0.)
		N = -N;
	float blue = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
	float R = aoRadius;
	vec2 span = R/(P.z*tanHalf)*.5;
	span = min(span, vec2(.12));
	float sum = 0.;
	int DIRS = aoLow != 0 ? 4 : 6, STEPS = aoLow != 0 ? 2 : 3;
	for(int d=0; d<DIRS; d++)
	{
		float a = (float(d) + blue)/float(DIRS)*3.14159265;
		vec2 dir = vec2(cos(a), sin(a));
		float both[2];
		for(int side=0; side<2; side++)
		{
			float best = 0.;
			for(int s=1; s<=STEPS; s++)
			{
				float f = (float(s) - .5 + fract(blue*7.))/float(STEPS);
				vec3 Q = viewAt(vertUV + dir*span*f*(side == 0 ? 1. : -1.));
				vec3 v = Q - P;
				float l = length(v);
				if(l < 1e-3)
					continue;
				best = max(best, (dot(v/l, N) - .08)*(1. - smoothstep(R*.5, R, l)));
			}
			both[side] = clamp(best, 0., 1.);
		}
		sum += mix((both[0] + both[1])*.5, min(both[0], both[1]), .7);
	}
	float occ = sum/float(DIRS);
	occ *= 1. - smoothstep(1500., 2500., P.z);
	fragColor = vec4(vec3(1. - occ*1.5), P.z);
}
