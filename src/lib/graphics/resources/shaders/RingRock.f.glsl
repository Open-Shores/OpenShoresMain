// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

uniform int								ringKind;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform float							ambient;
uniform float							planetShade;
#ifdef EXP_LIGHT
uniform vec3							eyeLocal;
#endif

in vec3									vertView;
in vec3									vertLocal;
in vec3									vertShape;
in vec3									vertNormal;
in float								vertTone;
uniform sampler2D						texRock;
#ifdef EXP_LIGHT
uniform vec3							sunPos;
uniform float							sunAtten;
uniform float							sunSize;
uniform float							planetRadius;
uniform float							lightCap;
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[8];

vec3 expRingSun(vec3 P, out vec3 L)
{
	vec3 toSun = sunPos - P;
	float dist = max(length(toSun), 1e-6);
	L = toSun/dist;
	if(sunAtten <= 0.)
		return vec3(0.);
	float sunAng = sunSize/dist;
	float s = 1.;
	float behind = -dot(P, L);
	if(behind > 0. && planetRadius > 0.)
	{
		float w = sunAng*behind + planetRadius*.004;
		s = smoothstep(planetRadius - w, planetRadius + w, length(cross(P, L)));
	}
	for(int b=0; b<8; b++)
	{
		if(b >= shadowBodyLocalCount)
			break;
		vec3 d = shadowBodyLocal[b].xyz - P;
		float along = dot(d, L);
		float pen = sunAng*max(along, 0.) + shadowBodyLocal[b].w*.01;
		float lat = length(d - L*along);
		float um = min(shadowBodyLocal[b].w/max(sunAng*along, 1e-6), 1.);
		s *= along > 0. ? 1. - um*um*(1. - smoothstep(shadowBodyLocal[b].w - pen, shadowBodyLocal[b].w + pen, lat)) : 1.;
	}
	return sunColor*min(1./max(sunAtten*dist*dist, 1e-30), lightCap)*s;
}
#endif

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
#ifdef EXP_LIGHT
	if(expLightD.x > 0.)
	{
		vec3 L;
		vec3 E = expRingSun(eyeLocal + vertLocal, L);
		vec3 alb = expDecode(base);
		vec3 fill = expSkyLocal(N);
		vec3 HL = normalize(L + V);
		float glossL = ringKind == 1 ? pow(max(dot(N, HL), 0.), 40.)*.6 : pow(max(dot(N, HL), 0.), 12.)*.08;
		float behindL = max(dot(-V, L), 0.);
		float rimL = pow(facing, 3.)*(.25 + 1.5*pow(behindL, 3.));
		vec3 lin = alb*(E*max(dot(N, L), 0.) + fill) + E*(glossL + rimL);
		vec3 dustLin = alb*.55*(fill + E*(.1 + pow(behindL, 5.)*.8));
		fragColor = vec4(expEncode(mix(lin, dustLin, haze)), 1.);
	}
#endif
}
