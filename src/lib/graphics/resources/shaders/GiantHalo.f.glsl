// Copyright (c) 2026 OpenShores

#version 150

uniform vec3							eyeLocal;
uniform vec3							airColor;
uniform vec3							sunDir;
uniform vec3							sunTint;
uniform float							radius;

in vec3									vertPos;

out vec4								fragColor;

void main()
{
	vec3 ray = normalize(vertPos - eyeLocal);
	float along = -dot(eyeLocal, ray);
	vec3 closest = eyeLocal + ray*max(along, 0.);
	float height = length(closest)/radius - 1.;
	float inward = smoothstep(-.035, 0., height);
	float haze = exp(-max(height, 0.)*34.)*(1. - smoothstep(.05, .1, height))*inward;
	haze *= smoothstep(.12, .2, length(eyeLocal)/radius - 1.);
	if(haze <= .001)
		discard;
	vec3 side = normalize(closest);
	float day = smoothstep(-.3, .35, dot(side, sunDir));
	float back = pow(max(dot(ray, sunDir), 0.), 4.);
	vec3 color = (airColor*.8 + sunTint*.2)*day;
	fragColor = vec4((color*(.08 + day*.16) + sunTint*back*.45)*haze, 1.);
}
