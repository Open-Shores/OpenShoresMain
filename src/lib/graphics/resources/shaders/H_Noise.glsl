// Copyright (c) 2026 OpenShores

float hash3(vec3 q)
{
	q = fract(q*.3183099 + .1);
	q *= 17.;
	return fract(q.x*q.y*q.z*(q.x + q.y + q.z));
}

float valueNoise(vec3 q)
{
	vec3 i = floor(q);
	vec3 f = fract(q);
	f = f*f*(3. - 2.*f);
	return mix(mix(mix(hash3(i), hash3(i + vec3(1., 0., 0.)), f.x),
			mix(hash3(i + vec3(0., 1., 0.)), hash3(i + vec3(1., 1., 0.)), f.x), f.y),
		mix(mix(hash3(i + vec3(0., 0., 1.)), hash3(i + vec3(1., 0., 1.)), f.x),
		mix(hash3(i + vec3(0., 1., 1.)), hash3(i + vec3(1., 1., 1.)), f.x), f.y), f.z);
}
