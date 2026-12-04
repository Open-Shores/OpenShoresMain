// Copyright (c) 2026 OpenShores

#version 150

uniform int								ringKind;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform float							ambient;
uniform float							planetShade;

in vec3									vertView;
in vec3									vertLocal;
in vec3									vertShape;
in vec3									vertNormal;
in float								vertTone;
uniform sampler2D						texRock;

out vec4								fragColor;

#ValueNoise

float pits(vec3 q)
{
	vec3 cell = floor(q);
	float result = 1.;
	for(int z=-1; z<=1; z++)
		for(int y=-1; y<=1; y++)
			for(int x=-1; x<=1; x++)
			{
				vec3 c = cell + vec3(float(x), float(y), float(z));
				vec3 at = c + vec3(hash3(c), hash3(c + 3.1), hash3(c + 7.3));
				float size = .25 + .4*hash3(c + 11.7);
				result = min(result, smoothstep(size*.45, size, length(q - at)));
			}
	return result;
}

void main()
{
	vec3 facet = normalize(cross(dFdx(vertLocal), dFdy(vertLocal)));
	vec3 V = -normalize(vertLocal);
	if(dot(facet, V) < 0.)
		facet = -facet;
	float pixel = max(fwidth(vertShape.x) + fwidth(vertShape.y), 1e-4);
	float pitWeight = 1. - smoothstep(.04, .22, pixel);
	float pitValue = 1.;
	vec3 N = normalize(facet + normalize(vertNormal)*.22);
	if(pitWeight > 0.)
	{
		vec3 s = vertShape*7.;
		pitValue = pits(s)*.6 + pits(s*2.7 + 5.)*.4;
		vec3 g = vec3(dFdx(pitValue), dFdy(pitValue), 0.);
		N = normalize(N - (g.x*normalize(dFdx(vertLocal)) + g.y*normalize(dFdy(vertLocal)))*1.6*pitWeight);
	}
	vec3 w = pow(abs(normalize(vertShape - vertTone*9.)), vec3(4.));
	w /= w.x + w.y + w.z;
	vec3 q = vertShape*.6;
	vec3 surface = texture(texRock, q.yz).rgb*w.x + texture(texRock, q.xz).rgb*w.y + texture(texRock, q.xy).rgb*w.z;
	vec3 tint = ringKind == 1 ? vec3(1.05, 1.15, 1.35) : ringKind == 2 ? vec3(1.15, .78, .55) : vec3(1., 1., 1.03);
	float gray = dot(surface, vec3(.3, .59, .11));
	vec3 base = mix(surface, vec3(gray), .75)*tint*(.72 + .56*vertTone)*(.62 + .38*pitValue);
	float diffuse = max(dot(N, sunDir), 0.);
	vec3 H = normalize(sunDir + V);
	float gloss = ringKind == 1 ? pow(max(dot(N, H), 0.), 40.)*.6 : pow(max(dot(N, H), 0.), 12.)*.08;
	float facing = 1. - max(dot(N, V), 0.);
	float behind = max(dot(-V, sunDir), 0.);
	float rim = pow(facing, 3.)*(.25 + 1.5*pow(behind, 3.));
	vec3 color = base*(sunColor*diffuse*1.15*planetShade + vec3(ambient)*.3) + sunColor*(gloss + rim)*planetShade;
	float dist = length(vertView);
	float haze = 1. - exp(-dist/95000.);
	vec3 dust = base*.55*(vec3(ambient)*.5 + sunColor*(.1 + pow(behind, 5.)*.8)*planetShade);
	fragColor = vec4(mix(color, dust, haze), 1.);
}
