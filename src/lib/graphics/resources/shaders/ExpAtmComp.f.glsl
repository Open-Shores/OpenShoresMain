// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texScene;
uniform sampler2D						texL;
uniform sampler2D						texT;
uniform sampler2D						texDepth;
uniform vec2							depthP;
uniform vec2							tanHalf;
uniform vec3							eyeView;
uniform float							atmTop;
uniform float							R;

in vec2									vertUV;
out vec4								fragColor;

float skyDrown(vec3 dst, vec3 L)
{
	float s = dot(dst, vec3(.2126, .7152, .0722));
	float l = dot(L, vec3(.2126, .7152, .0722));
	return smoothstep(.1, 1., s/max(l, 1e-7));
}

void main()
{
	vec3 ray = vec3((vertUV*2. - 1.)*tanHalf, 1.);
	float scale = length(ray);
	float b = dot(eyeView, ray)/scale;
	float r2 = dot(eyeView, eyeView);
	float h = b*b - (r2 - 1.);
	float tGround = -b - sqrt(max(h, 0.));
	bool ground = h > 0. && tGround > 0.;
	float t = ground ? tGround : -b + sqrt(max(b*b - (r2 - atmTop*atmTop), 0.));
	float endZ = t*R/scale;
	float z = texture(texDepth, vertUV).r;
	if(z < 1.)
	{
		float sceneZ = depthP.y/(z*2. - 1. + depthP.x);
		if(sceneZ + sceneZ*sceneZ*4e-7/abs(depthP.y) < endZ)
		{
			ground = true;
			endZ = sceneZ;
		}
	}
	float ref = log2(max(endZ, 1e-6));
	float tag = ground ? 1. : .5;
	vec4 lt = texture(texT, vertUV);
	vec4 ll = texture(texL, vertUV);
	vec3 L = ll.rgb, Tm = lt.rgb;
	if(abs(lt.a - tag) > .001 || (ground && abs(ll.a - ref) > .05))
	{
		ivec2 size = textureSize(texL, 0);
		vec2 p = vertUV*vec2(size) - .5;
		vec2 f = fract(p);
		float sum = 0.;
		L = Tm = vec3(0.);
		for(int j=0; j<4; j++)
		{
			ivec2 offset = ivec2(j & 1, j >> 1);
			ivec2 q = clamp(ivec2(floor(p)) + offset, ivec2(0), size - 1);
			vec4 tc = texelFetch(texT, q, 0);
			if(tc.a != tag)
				continue;
			vec4 lc = texelFetch(texL, q, 0);
			vec2 w = mix(1. - f, f, vec2(offset));
			float weight = w.x*w.y;
			if(ground)
				weight *= 1. - smoothstep(.08, .7, abs(lc.a - ref));
			sum += weight;
			L += weight*lc.rgb;
			Tm += weight*tc.rgb;
		}
		if(sum < 1e-5)
			discard;
		L /= sum;
		Tm /= sum;
	}
	vec4 s = texture(texScene, vertUV);
	vec3 src = pow(max(s.rgb, vec3(0.)), vec3(2.2));
	vec3 Ts = Tm;
	if(!ground)
	{
		float tl = dot(Tm, vec3(.2126, .7152, .0722));
		float wk = 1. - smoothstep(.5, 4., dot(src, vec3(.2126, .7152, .0722)));
		Ts = mix(Tm, mix(vec3(tl), Tm, .5)*sqrt(tl), wk);
	}
	vec3 dst = src*Ts;
	if(!ground)
		dst *= skyDrown(dst, L);
	vec3 outL = dst + L;
	if(any(isnan(outL)) || any(isinf(outL)))
		outL = src;
	fragColor = vec4(pow(max(outL, vec3(0.)), vec3(1./2.2)), s.a);
}
