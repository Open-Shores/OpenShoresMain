// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

#define MAX_SHADOW_BODIES 8

uniform sampler2D						texRingA;
uniform sampler2D						texRingB;
uniform sampler2D						texRingN;
uniform float							inner;
uniform float							outer;
uniform float							planetRadius;
uniform float							seed;
uniform float							ringTime;
uniform int								ringKind;
uniform int								ringEvent;
uniform vec3							eyeLocal;
uniform vec3							airColor;
uniform float							ambient;
uniform vec3							planetAlb;
uniform float							pixAng;
uniform float							sparkOn;
uniform float							airK;
uniform int								depthPass;

in vec3									vertPos;

out vec4								fragColor;

uniform int								orbitCount;
uniform vec4							orbitSun[3];
uniform vec4							orbitFlux[3];
uniform float							lightCap;
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[MAX_SHADOW_BODIES];
uniform int								envOn;
uniform samplerCube						texEnv;
uniform float							envLod;
uniform int								autoExp;
uniform sampler2D						adapt;
uniform vec2							evRange;
uniform float							skyCap;

const int								eclipseOn = 1;
const int								ringShadowFx = 1;
const int								ringGrain = 1;

vec3 envTerm(vec3 d)
{
	return expSkyLocal(d);
}

float hgN(float c, float g)
{
	float g2 = g*g;
	float d = max(1. + g2 - 2.*g*c, 1e-4);
	return (1. - g2)/(d*sqrt(d));
}

void main()
{
	vec3 P = vec3(vertPos.xy, 0.);
	vec3 toP = P - eyeLocal;
	float t = length(toP);
	if(t <= 0.)
		discard;
	vec3 ray = toP/t;
	float pb = dot(eyeLocal, ray), ph = pb*pb - dot(eyeLocal, eyeLocal) + planetRadius*planetRadius;
	if(ph > 0. && -pb - sqrt(ph) > 0. && -pb - sqrt(ph) < t)
		discard;
	float radius = length(P.xy);
	vec2 dir = P.xy/radius;
	float angle = atan(P.y, P.x);
	float width = outer - inner;
	float x = (radius - inner)/width;
	x += sin(angle*38. + ringTime*.002 + seed*40.)*.0016 + sin(angle*11. - ringTime*.0013)*.0011;
	if(x <= 0. || x >= 1.)
		discard;
	vec2 xc = vec2(x, .5);
	vec4 A = texture(texRingA, xc);
	vec4 B = texture(texRingB, xc);
	float wide = texture(texRingN, dir*.47 + vec2(x*3.1 + seed*5., seed*3.)).b;
	float dm = .9 + .2*wide;

	float grain = 1. - smoothstep(width*.015, width*.09, t);
	float lod = log2(max(t, 2000.)/2000.);
	float tier = floor(lod);
	float blend = lod - tier;
	float s0 = 900.*exp2(tier);
	vec2 wd = dir*.398609 + vec2(-dir.y, dir.x)*.917121;
	vec2 wp = vec2(dot(P.xy, wd), dot(P.xy, vec2(-wd.y, wd.x)));
	vec2 so = seed*vec2(7.13, 3.31);
	float wake = mix(textureLod(texRingN, vec2(wp.x/(s0*40.), wp.y/(s0*8.)) + so, 0.).r,
			textureLod(texRingN, vec2(wp.x/(s0*80.), wp.y/(s0*16.)) + so, 0.).r, blend);
	float clump = mix(textureLod(texRingN, P.xy/(s0*2.8), 0.).g, textureLod(texRingN, P.xy/(s0*5.6), 0.).g, blend);
	if(ringGrain != 0)
		dm *= mix(1., (.3 + 1.4*smoothstep(.3, .7, wake))*(.7 + .6*clump), grain);
	else
		dm *= mix(1., .55 + .9*clump, grain);
	dm *= mix(.3, 1., smoothstep(14000., 300000., t));

	float rot = angle - ringTime*.00035;
	vec2 rd = vec2(cos(rot), sin(rot));
	float sn = texture(texRingN, rd*2.7 + vec2(x*.47 + seed*3., seed)).a;
	float sn2 = texture(texRingN, rd*.7 + vec2(seed*7., .3)).r;
	float spoke = smoothstep(.6, .85, sn)*smoothstep(.45, .7, sn2)*B.g;

	float dm2 = dm*dm;
	float tau = A.a*dm2*sqrt(sqrt(dm));
	float dust = max(B.r, spoke);
	vec3 omega = A.rgb*(1. - .35*spoke);
	float mv = max(abs(ray.z), 1e-3);
	float ev = exp(-tau/mv);
	float alpha = 1. - ev;
	float airT = 1.;
	if(airK > 0.)
	{
		float tc = clamp(-dot(eyeLocal, ray), 0., t);
		float rmin = length(eyeLocal + ray*tc)/planetRadius;
		airT = exp(-3.*airK*exp(-max(rmin - 1., 0.)/.03));
	}
	float side = sign(eyeLocal.z);
	vec3 color = vec3(0.);
	vec3 sparkLight = vec3(0.), eventLight = vec3(0.);
	for(int i=0; i<orbitCount && depthPass == 0; i++)
	{
		vec3 toSun = orbitSun[i].xyz - P;
		float dist = max(length(toSun), 1e-6);
		vec3 L = toSun/dist;
		float sunAng = orbitSun[i].w/dist;
		vec3 sunE = orbitFlux[i].rgb*min(1./max(orbitFlux[i].w*dist*dist, 1e-30), lightCap);
		float behind = -dot(P, L);
		float s = 1.;
		if(behind > 0.)
		{
			float w = eclipseOn != 0 ? sunAng*behind + planetRadius*(ringShadowFx != 0 ? .0015 : .004) : planetRadius*.035;
			s = smoothstep(planetRadius - w, planetRadius + w, length(cross(P, L)));
		}
		if(eclipseOn != 0)
			for(int b=0; b<MAX_SHADOW_BODIES; b++)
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
		eventLight += sunE*s;
		float mu0 = sqrt(L.z*L.z + .0144);
		float fl = clamp(.5 + .5*L.z*side/.12, 0., 1.);
		sparkLight += sunE*s*fl;
		float e0 = exp(-tau/mu0);
		float slabR = mu0/(mu0 + mv)*(1. - e0*ev);
		float slabT = abs(mu0 - mv) < 1e-3 ? tau/mv*ev : mu0/(mu0 - mv)*(e0 - ev);
		float cT = dot(L, ray);
		float cA = clamp(-cT, -1., 1.);
		float tanHalf = sqrt(max(1. - cA, 0.)/max(1. + cA, 1e-4));
		float surge = 1. + .75/(1. + tanHalf/.035);
		float fd = clamp(dust*.55 + .4*exp(-tau*5.), 0., .85);
		float pBack = hgN(cT, -.32)*surge;
		float pFwd = mix(hgN(cT, .72), hgN(cT, .85), .25);
		float thick = 1. - exp(-tau);
		float single = mix(slabT*(1. + .3*thick), slabR*(1. + .7*thick), fl)*mix(pBack, pFwd, fd);
		float glow = (1. - fl)*.14*mu0*max(exp(-tau*.55) - e0, 0.);
		color += omega*sunE*s*.2875*(single + glow);
		if(ringShadowFx != 0)
		{
			float rr = max(length(P), planetRadius);
			float lit = clamp(.5 + .5*dot(P/rr, L), 0., 1.);
			vec3 Eps = sunE*planetAlb*(planetRadius*planetRadius)/(rr*rr)*lit*.5;
			float muP = max(planetRadius/rr*.5, .02);
			color += omega*Eps*.5*(1. - exp(-tau*(1./muP + 1./mv)))*muP/(muP + mv);
		}
	}
	if(depthPass == 0)
	{
		color += omega*(envTerm(vec3(0., 0., side))*.65 + envTerm(vec3(0., 0., -side))*.25)*alpha;
		if(sparkOn > 0.)
		{
			float cell = max(t*pixAng*3.5, 40.);
			vec2 cp = P.xy/cell;
			vec2 ci = floor(cp);
			vec2 cf = fract(cp) - .5;
			float h = fract(sin(dot(ci, vec2(127.1, 311.7)) + floor(ringTime*.7)*17.3)*43758.5453);
			float dot2 = 1. - smoothstep(.02, .16, dot(cf, cf));
			color += sparkLight*smoothstep(.994, 1., h)*dot2*(1. - smoothstep(25000., 60000., t))*.6*min(alpha*2., 1.);
		}
	}

	if(ringEvent == 1)
	{
		float a = angle - (seed*6.2831853 + ringTime*.0004);
		a -= 6.2831853*floor(a/6.2831853 + .5);
		float cloud = exp(-a*a/.03)*exp(-(x - .5)*(x - .5)/.02);
		float ca = max(cloud*.8*(.6 + .6*wide), alpha);
		color = mix(color, vec3(.8, .62, .4)*eventLight*.7*ca, cloud);
		alpha = ca;
	}
	else if(ringEvent == 2)
	{
		float a = angle - (seed*6.2831853 + ringTime*.0011);
		a -= 6.2831853*floor(a/6.2831853 + .5);
		float along = a > 0. ? exp(-a*2.1) : exp(a*70.);
		float spreadOut = .004 + max(a, 0.)*.03;
		float offset = (x - .62)/spreadOut;
		float tail = along*(exp(-offset*offset)*.75 + exp(-offset*offset*.08)*.25)*(.004/spreadOut + .35);
		alpha = max(alpha, tail*.8);
		color += vec3(.72, .9, 1.)*tail*(1.1 + .5*wide)*alpha;
	}
	else if(ringEvent == 3)
	{
		float glow = wide*wide*wide*(.6 + .4*sin(x*90. + ringTime*.01));
		color += airColor*glow*.5*B.b*alpha;
	}

	if(depthPass != 0 && alpha*airT < .5)
		discard;
	fragColor = vec4(pow(max(color*airT, vec3(0.)), vec3(1./2.2)), clamp(alpha*airT, 0., .995));
}
