// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

#VolCloudCommon

#ValueNoise

uniform vec4							atmosphereColor;
uniform sampler2D						texPlanet;
uniform vec4							cloudColor;
uniform float							ambient;
uniform sampler2D						texRing;
uniform float							ringInner;
uniform float							ringOuter;
uniform vec3							sunsetColor;
uniform vec3							eyePos;
uniform float							surfRadius;
uniform int								labLava;
uniform float							farFade;
uniform int								farOverlay;
uniform sampler2D						texDepth;
uniform vec2							depthP;
uniform float							atmFar;
uniform int								flashCount;
uniform vec4							flashP[8];
uniform float							flashRadius;
uniform mat4							pmv;
uniform float							edgePix;
uniform int								gameAtm;
uniform int								hasAtm;
uniform float							atmTop;
uniform sampler2D						texTrans;
uniform float							lunar;
uniform int								orbitCount;
uniform vec4							orbitSun[3];
uniform vec4							orbitFlux[3];
uniform float							lightCap;
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[8];
uniform samplerCube						texEnv;
uniform float							envLod;
uniform int								envOn;
uniform sampler2D						adapt;
uniform int								autoExp;
uniform vec2							evRange;
uniform float							skyCap;
uniform samplerCube						texShell;
uniform float							shellMix;
uniform float							shellTexel;
uniform float							shellVs;
uniform float							pixAng;
uniform float							cloudR;
uniform float							shellLook;
uniform float							surfMix;
uniform samplerCube						texSurfAlb;
uniform samplerCube						texSurfHeight;
uniform float							surfTexel;
uniform float							reliefK;

in vec3									vertPos;

out vec4								fragColor;

float ringOpen(vec3 P, vec3 L)
{
	if(ringOuter <= 0. || abs(L.z) < 1e-4)
		return 1.;
	float along = -P.z/L.z;
	if(along <= 0.)
		return 1.;
	float x = (length((P + L*along).xy) - ringInner)/(ringOuter - ringInner);
	if(x <= 0. || x >= 1.)
		return 1.;
	return 1. - texture(texRing, vec2(x, .5)).a*.82;
}

float sunUnshadowed(vec3 P, vec3 sunPosition, float sunRadius)
{
	if(shadowBodyLocalCount <= 0)
		return 1.;
	vec3 toSun = sunPosition - P;
	float distSun = max(length(toSun), 1e-6);
	vec3 L = toSun/distSun;
	float angSun = max(sunRadius/distSun, 1e-6);
	float cosSun = cos(angSun), sinSun = sin(angSun);
	float lit = 1.;
	for(int b=0; b<8; b++)
	{
		if(b >= shadowBodyLocalCount)
			break;
		vec3 toBody = shadowBodyLocal[b].xyz - P;
		float distBody = max(length(toBody), 1e-6);
		float along = dot(toBody, L);
		if(along <= 0. || distBody >= distSun)
			continue;
		float sinBody = clamp(shadowBodyLocal[b].w/distBody, 0., 1.);
		if(angSun < 1. && along/distBody < sqrt(1. - sinBody*sinBody)*cosSun - sinBody*sinSun - 1e-4)
			continue;
		float angBody = asin(sinBody);
		float angBetween = atan(length(cross(toBody, L)), along);
		float covers = min(1., (angBody*angBody)/(angSun*angSun));
		lit *= 1. - covers*(1. - smoothstep(abs(angBody - angSun), angBody + angSun + 1e-6, angBetween));
	}
	return lit;
}

vec2 shellRead(vec3 u, float lod)
{
	return textureLod(texShell, u, lod).rg*vec2(2.5, .04);
}

vec3 airTransmittance(float r, float mu)
{
	float H = sqrt(max(atmTop*atmTop - 1., 1e-8));
	float rho = sqrt(max(r*r - 1., 0.));
	float d = max(0., -r*mu + sqrt(max(r*r*(mu*mu - 1.) + atmTop*atmTop, 0.)));
	float dmin = atmTop - r, dmax = rho + H;
	vec2 uv = vec2((d - dmin)/max(dmax - dmin, 1e-6), rho/H);
	return texture(texTrans, vec2(.5/256. + uv.x*(255./256.), .5/64. + uv.y*(63./64.))).rgb;
}

vec3 cloudDirect(int i, vec3 unit, vec3 P, float occ)
{
	vec4 sun = orbitSun[i], flux = orbitFlux[i];
	return labSun(unit, P, sun.xyz, flux.rgb, flux.w, sun.w, sunsetColor, .35)*occ;
}

vec3 gameCloudLit(vec3 direct, float thick)
{
	float rel = .82 + .3*min(thick, 1.);
	return clamp(vec3(ambient) + direct*rel, vec3(0.), vec3(1.15))*cloudColor.rgb;
}

void main()
{
	float R = surfRadius;
	vec3 rd = normalize(vertPos - eyePos);
	float b = dot(eyePos, rd);
	float h = b*b - dot(eyePos, eyePos) + R*R;
	if(h < 0.)
		discard;
	float edgeCov = clamp((R - sqrt(max(dot(eyePos, eyePos) - b*b, 0.)))/max(-b*edgePix, 1e-9), 0., 1.);
	float t = -b - sqrt(h);
	if(t < 0. || edgeCov <= 0.)
		discard;
	vec3 unit = normalize(eyePos + rd*t);
	vec3 P = unit*R;
	vec3 cu = unit;
	{
		float hc = b*b - dot(eyePos, eyePos) + cloudR*cloudR;
		float tc = -b - sqrt(max(hc, 0.));
		if(cloudR > R && hc > 0. && tc > 0.)
			cu = normalize(eyePos + rd*tc);
	}
	vec4 clip = pmv*vec4(P, 1.);
	float ndcZ = clamp(clip.z/clip.w, -1., 1.);
	gl_FragDepth = ndcZ*.5 + .5;

	vec2 uv = vec2(atan(unit.y, unit.x)/6.2831853 + .5, asin(clamp(unit.z, -1., 1.))/3.1415926 + .5);
	vec2 gx = dFdx(uv), gy = dFdy(uv);
	gx.x -= floor(gx.x + .5);
	gy.x -= floor(gy.x + .5);
	vec4 tex = textureGrad(texPlanet, uv, gx, gy);
	vec3 alb = pow(max(tex.rgb, vec3(0.)), vec3(2.2));
	vec3 N = unit;
	float surfWater = 0.;
	if(surfMix > 0.)
	{
		float lodS = max(log2(max(t*pixAng/(surfTexel*R), 1.)), 0.);
		vec4 sa = textureLod(texSurfAlb, unit, lodS);
		alb = mix(alb, pow(max(sa.rgb, vec3(0.)), vec3(2.2)), surfMix);
		vec3 tA = normalize(cross(abs(unit.z) < .9 ? vec3(0., 0., 1.) : vec3(1., 0., 0.), unit));
		vec3 tB = cross(unit, tA);
		float e = surfTexel*exp2(lodS)*1.5;
		float gx = max(textureLod(texSurfHeight, normalize(unit + tA*e), lodS).r, 0.)
				- max(textureLod(texSurfHeight, normalize(unit - tA*e), lodS).r, 0.);
		float gy = max(textureLod(texSurfHeight, normalize(unit + tB*e), lodS).r, 0.)
				- max(textureLod(texSurfHeight, normalize(unit - tB*e), lodS).r, 0.);
		vec2 slope = vec2(gx, gy)*reliefK/(2.*e)*smoothstep(.02, .15, dot(unit, normalize(eyePos - unit*R)));
		N = normalize(unit - (tA*slope.x + tB*slope.y)*surfMix);
		surfWater = sa.a;
		float fp = t*pixAng/R;
		if(fp < .002)
		{
			float amp = surfWater > .9 ? .05 : surfWater > .3 ? .12 : .32;
			vec3 g = vec3(0.);
			float vsum = 0., wsum = 0., fq = 700.;
			for(int k=0; k<3; k++)
			{
				float vis = 1. - smoothstep(.25, .6, fp*fq);
				if(vis <= 0.)
					break;
				vec3 q = unit*fq + vec3(float(k)*7.3, 1.7, 3.1);
				float v0 = valueNoise(q);
				vec3 dn = vec3(valueNoise(q + vec3(.5, 0., 0.)), valueNoise(q + vec3(0., .5, 0.)),
						valueNoise(q + vec3(0., 0., .5)));
				g += (dn - v0)*2.*amp*vis;
				vsum += (v0 - .5)*vis;
				wsum += vis;
				fq *= 2.7;
				amp *= .75;
			}
			N = normalize(N - (g - unit*dot(g, unit))*surfMix);
			alb *= 1. + vsum*.22/max(wsum, 1.)*min(wsum, 1.)*surfMix*step(surfWater, .9);
		}
	}

	vec3 V = normalize(eyePos - P);
	vec3 col = vec3(0.), lit = vec3(ambient);
	vec4 dirAngle[3], energy[3];
	float sunUp = -1.;
	for(int i=0; i<orbitCount; i++)
	{
		vec4 sun = orbitSun[i], flux = orbitFlux[i];
		vec3 toSun = sun.xyz - P;
		float dist = max(length(toSun), 1e-6);
		vec3 L = toSun/dist;
		float ang = atan(sun.w, dist);
		float muS = dot(unit, L);
		float vis = mix(1., ringOpen(P, L), .9)*sunUnshadowed(P, sun.xyz, sun.w);
		vec3 E = flux.rgb*min(1./max(flux.w*dist*dist, 1e-30), lightCap)*vis;
		dirAngle[i] = vec4(L, ang);
		energy[i] = vec4(E, vis);
		sunUp = max(sunUp, muS);
		lit += labSun(unit, P, sun.xyz, flux.rgb, flux.w, sun.w, vec3(0.), 0.)*vis;
		vec3 Ts;
		if(hasAtm != 0)
		{
			float horizon = -sqrt(max(1. - 1./(1.0001*1.0001), 0.));
			Ts = airTransmittance(1.0001, max(muS, horizon + 1e-4))*smoothstep(-ang, ang, muS);
		}
		else
			Ts = vec3(smoothstep(-ang, ang, muS));
		float shadow;
		{
			float up = max(muS, .15);
			vec3 q = normalize(unit + (L - unit*muS)*(.06/up));
			float gShadow = shellMix < 1. ? cloudShadowAt(q) : 0.;
			float sShadow = 0.;
			if(shellMix > 0.)
			{
				vec2 sq = shellRead(q, 0.);
				sShadow = 1. - exp(-max(sq.x - sq.y, 0.)*5.);
			}
			shadow = mix(gShadow, sShadow, shellMix)*.7;
		}
		float muN = dot(N, L)*smoothstep(-ang, ang, muS);
		float nl = max(muN, cos(acos(clamp(muN, -1., 1.)) - ang) - (1. - cos(ang)));
		nl = max(nl, 0.);
		float ls = 2.*nl/(nl + max(dot(N, V), .05));
		col += alb*E*Ts*(1. - shadow)*mix(nl, ls*.5, lunar);
		if(surfWater > .5 && nl > 0.)
		{
			vec3 H = normalize(L + V);
			float nh = max(dot(normalize(mix(unit, N, .6)), H), 0.);
			float rough = (surfWater > .9 ? .03 : .16) + ang*.45;
			float a2 = rough*rough;
			float D = a2/(3.14159*pow(nh*nh*(a2 - 1.) + 1., 2.));
			float F = .02 + .98*pow(1. - max(dot(V, H), 0.), 5.);
			float G = 1./(max(dot(unit, L), .05)*max(dot(unit, V), .05) + 1e-3);
			col += E*Ts*(1. - shadow)*F*D*G*.25*max(dot(unit, L), 0.)*surfMix*surfWater;
		}
		if(surfWater > .3 && surfWater < .9)
		{
			float wrapL = clamp((dot(N, L) + .45)/1.45, 0., 1.);
			col += E*Ts*alb*vec3(.25, .55, .95)*max(wrapL - nl, 0.)*.55*(surfWater > .5 ? 1. : .5)*surfMix;
		}
		if(hasAtm != 0)
			col += alb*E*(1. - shadow)*(vec3(1.) - airTransmittance(1.0001, 1.))*smoothstep(-.18, .35, muS)*.35;
	}
	lit = clamp(lit, vec3(0.), vec3(1.));
	col += alb*expSkyLocal(unit);
	if(labLava != 0)
		col += vec3(1., .28, .05)*(1. - tex.a)*.35*(.3 + .7*dot(alb, vec3(.3, .59, .11)));

	vec3 d = pow(max(col, vec3(0.)), vec3(1./2.2));
	float mu = max(dot(V, unit), .08);
	if(gameAtm != 0)
		d = mix(d, atmosphereColor.rgb*lit, atmosphereColor.a*atmFar);
	if(labLevel2 != 0)
	{
		for(int i=0; i<2; i++)
		{
			vec4 hz = hazeAt(unit, float(i));
			float a = 1. - exp(-hz.a*1.1/mu);
			d = mix(d, lit*hz.rgb, a);
		}
	}
	vec3 dGame = d;
	if(shellMix < 1.)
	{
		vec3 unit = cu;
		float mu = max(dot(V, unit), .08);
		Column c = cloudColumn(unit, .7, -9.);
		float thick = max(c.top - c.base, 0.);
		if(thick > 0.)
		{
			float e = max(c.edge, .14);
			float a = smoothstep(0., e, thick);
			float op = a*(1. - exp(-thick*2.8/mu - .6));
			vec3 direct = vec3(0.);
			for(int i=0; i<orbitCount; i++)
			{
				vec3 L = dirAngle[i].xyz;
				vec3 tang = L - unit*dot(L, unit);
				Column s = cloudColumn(normalize(unit + tang*.022), 0., -9.);
				float occl = 1. - .5*smoothstep(0., .5, s.top - c.top*.8);
				direct += cloudDirect(i, unit, P, occl*energy[i].w);
			}
			vec3 cl = gameCloudLit(direct, thick);
			for(int i=0; i<flashCount; i++)
			{
				float fd = 1. - dot(unit, flashP[i].xyz);
				cl += vec3(.75, .8, 1.)*exp(-fd/flashRadius)*flashP[i].w*.6;
			}
			dGame = mix(d, cl, op);
		}
	}
	if(shellMix > 0.)
	{
		vec3 unit = cu;
		float mu = max(dot(V, unit), .08);
		float fp = t*pixAng;
		float lod = max(log2(max(fp/(shellTexel*R), 1.)), 0.);
		vec2 f0 = shellRead(unit, lod);
		float thick = max(f0.x - f0.y, 0.);
		vec3 dShell = d;
		if(thick > 0.)
		{
			float fw = max(fp/max(mu, .08)/500., .012);
			float e = max(clamp(fw*2.2, .05, .4), .14);
			float dS = (1. - sqrt(1. - clamp(thick, 0., 1.)))/.42;
			float op = .985*smoothstep(0., mix(.55, 1., clamp(lod*.5, 0., 1.)), dS)*(1. - exp(-thick*2.8/mu - .6));
			vec3 cc = vec3(0.);
			float sunHigh = -1.;
			for(int i=0; i<orbitCount; i++)
			{
				vec3 L = dirAngle[i].xyz;
				float ang = dirAngle[i].w;
				float muS = dot(unit, L);
				sunHigh = max(sunHigh, muS);
				vec3 tS = L - unit*muS;
				float st = max(length(tS), 1e-3);
				tS /= st;
				float tanE = muS/st;
				float px = shellTexel*exp2(lod);
				float s1 = max(clamp(shellVs/max(tanE, .06), px*4., .09)*.2, px*2.5);
				vec2 f1 = shellRead(normalize(unit + tS*s1), lod + .8);
				float z0 = f0.x, z1 = f1.x;
				float cov1 = smoothstep(0., e, max(f1.x - f1.y, 0.));
				float gs = clamp((z1 - z0)*shellVs/s1*1.5, -.6, .6)*smoothstep(.1, 1.1, thick);
				float sh = 1. - smoothstep(-.05, .5, z1 - z0 - (s1*tanE + s1*s1*.5)/shellVs)*cov1*.7;
				float baseL = muS > 0. ? mix(muS, sqrt(muS), .7) : muS;
				float nlc = (muS - gs*st)/sqrt(1. + gs*gs);
				float rr = max(nlc + .3, 0.)/(max(muS, 0.) + .3);
				rr *= rr;
				nlc = muS > 0. ? baseL*2.2*rr/(1.2 + rr) : max(nlc, 0.)*.5;
				float thk = smoothstep(0., 1.3, thick);
				float rL = 1.0001 + shellVs*f0.x;
				vec3 Ec = energy[i].rgb;
				if(hasAtm != 0)
				{
					float hz = -sqrt(max(1. - 1./(rL*rL), 0.));
					Ec *= airTransmittance(rL, max(muS, hz + 1e-4))*smoothstep(-ang, ang, (muS - hz)*rL);
				}
				else
					Ec *= smoothstep(-ang, ang, muS);
				float nu = max(dot(-V, L), 0.);
				float n2 = nu*nu;
				float diffuse = mix(clamp(nlc, 0., 1.), clamp((nlc + .6)/1.6, 0., 1.), .55*smoothstep(0., .25, muS));
				cc += Ec*(diffuse*sh*(1. + .8*n2*n2*n2*(1. - .6*thk))*mix(.3, .88, thk));
				if(hasAtm != 0)
					cc += Ec*(vec3(1.) - airTransmittance(1.0001, 1.))*smoothstep(-.12, .22, muS)
							*(1.6 + 1.6*f0.x)*(.55 + .45*sh)*.3;
			}
			vec3 envC = expSkyLocal(unit)*.9;
			float nightC = 1. - smoothstep(-.12, .06, sunHigh);
			cc += mix(envC, vec3(.5, .62, 1.)*dot(envC, vec3(.2126, .7152, .0722))*.035, nightC);
			cc *= pow(max(cloudColor.rgb, vec3(0.)), vec3(2.2));
			if(shellLook < 1.)
			{
				vec3 direct = vec3(0.);
				for(int i=0; i<orbitCount; i++)
				{
					vec3 L = dirAngle[i].xyz;
					vec3 tang = L - unit*dot(unit, L);
					float sTop = shellRead(normalize(unit + tang*.022), lod + 1.).x;
					float occl = 1. - .5*smoothstep(0., .5, sTop - f0.x*.8);
					direct += cloudDirect(i, unit, P, occl*energy[i].w);
				}
				vec3 cg = pow(max(gameCloudLit(direct, thick), vec3(0.)), vec3(2.2));
				cc = mix(cg, cc, shellLook);
			}
			for(int i=0; i<flashCount; i++)
			{
				float fd = 1. - dot(unit, flashP[i].xyz);
				cc += vec3(.75, .8, 1.)*exp(-fd/flashRadius)*flashP[i].w*.6;
			}
			vec3 lin = pow(max(d, vec3(0.)), vec3(2.2));
			dShell = pow(max(mix(lin, cc, op), vec3(0.)), vec3(1./2.2));
		}
		d = mix(dGame, dShell, shellMix);
	}
	else
		d = dGame;
	if(gameAtm != 0)
	{
		float airy = min(atmosphereColor.a*6., 1.);
		float facing = dot(V, unit);
		float rim = pow(1. - max(facing, 0.), 3.5);
		float dusk = exp(-sunUp*sunUp/.017);
		d += atmosphereColor.rgb*rim*smoothstep(-.12, .25, sunUp)*.55*airy;
		d += vec3(1., .42, .16)*dusk*(.16 + rim*.34)*airy;
	}
	if(farOverlay != 0)
	{
		float sceneZ = depthP.y/(texelFetch(texDepth, ivec2(gl_FragCoord.xy), 0).r*2. - 1. + depthP.x);
		float myZ = depthP.y/(ndcZ + depthP.x);
		if(sceneZ < myZ - 2500. - myZ*myZ*2.4e-7/abs(depthP.y))
			discard;
	}
	float cover = farFade;
	if(farOverlay != 0 && texelFetch(texDepth, ivec2(gl_FragCoord.xy), 0).r >= 1.)
		cover = 1.;
	fragColor = vec4(d, cover*edgeCov);
}
