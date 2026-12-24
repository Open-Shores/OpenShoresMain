// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

#define MAX_SHADOW_BODIES 8

uniform sampler2D						tex;
uniform sampler2D						texRing;
uniform vec2							tileRange;
uniform int								tileFlip;
uniform int								family;
uniform float							seed;
uniform float							spinTime;
uniform float							ringInner;
uniform float							ringOuter;
uniform vec3							eyeLocal;
uniform vec3							airColor;
uniform float							ambient;
uniform float							emitK;
uniform vec3							sunPos[3];
uniform vec3							sunCol[3];
uniform float							sunAtten[3];
uniform float							sunSize[3];
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[MAX_SHADOW_BODIES];

in vec3									vertUnit;
in vec3									vertPos;

out vec4								fragColor;

const float								PI = 3.1415926;

#ValueNoise

float layeredNoise(vec3 q)
{
	return valueNoise(q)*.5 + valueNoise(q*2.03 + 3.1)*.27 + valueNoise(q*4.1 + 7.7)*.15 + valueNoise(q*8.3 + 1.3)*.08;
}

float wrapAngle(float a)
{
	return a - 2.*PI*floor(a/(2.*PI) + .5);
}

vec3 familyColor(vec3 c)
{
	float l = dot(c, vec3(.3, .59, .11));
	if(family == 1)
		return mix(vec3(.3, .56, .7), vec3(.76, .94, .96), smoothstep(.15, .7, l));
	if(family == 2)
		return mix(mix(vec3(.2, .08, .09), vec3(.56, .2, .13), smoothstep(.1, .5, l)), vec3(.95, .55, .28),
				smoothstep(.5, .9, l));
	if(family == 3)
		return mix(vec3(.62, .5, .3), vec3(.97, .9, .72), smoothstep(.15, .7, l));
	if(family == 4)
		return mix(mix(vec3(.3, .12, .5), vec3(.05, .4, .42), fract(seed*7.)),
				mix(vec3(.9, .55, .8), vec3(.6, .95, .7), fract(seed*7.)), smoothstep(.15, .75, l));
	return c;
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
	for(int b=0; b<MAX_SHADOW_BODIES; b++)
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
		float angBody = asin(clamp(shadowBodyLocal[b].w/distBody, 0., 1.));
		float angBetween = atan(length(cross(toBody, L)), along);
		float covers = min(1., (angBody*angBody)/(angSun*angSun));
		lit *= 1. - covers*(1. - smoothstep(abs(angBody - angSun), angBody + angSun + 1e-6, angBetween));
	}
	return lit;
}

float ringShade(vec3 P, vec3 L)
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

vec3 cloudsAt(vec3 n, float pixel, out float storm)
{
	float lat = asin(clamp(n.z, -1., 1.));
	float lon = atan(n.y, n.x);
	float calm = family == 1 ? .45 : 1.;
	float shear = sin(lat*7. + seed*11.)*.5 + sin(lat*13. + seed*5.)*.3;
	float t = spinTime*.0006;
	float drift = lon + spinTime*.00004*shear;
	vec3 flow = vec3(cos(drift)*cos(lat), sin(drift)*cos(lat), sin(lat));
	vec3 q = flow*vec3(3.2, 3.2, 8.5) + seed*31.;

	vec3 warp = vec3(layeredNoise(q + vec3(0., 0., t)), layeredNoise(q + vec3(5.2, 1.3, -t)),
			layeredNoise(q + vec3(9.7, 7.1, t*.7))) - .5;
	vec3 warp2 = vec3(layeredNoise(q*1.9 + warp*3. + 2.), layeredNoise(q*1.9 + warp*3. + 8.), 0.) - .5;
	float big = layeredNoise(q + warp*1.5);
	float fine = layeredNoise(q*3.1 + warp*2.4 + vec3(warp2.xy, 0.)*2.4);
	float frac = acos(clamp(n.z, -1., 1.))/PI + (big - .5)*.05*calm + (fine - .5)*.02*calm + warp2.x*.012*calm;

	vec3 swirl = vec3(0.);
	float swirlAmount = 0.;
	storm = 0.;
	for(int i=0; i<5; i++)
	{
		float h = hash3(vec3(seed*97., float(i), 2.));
		float h2 = hash3(vec3(seed*53., float(i), 7.));
		float sLat = (h - .5)*1.7;
		float sLon = wrapAngle(h2*6.2831853 + spinTime*.00003*sin(sLat*7. + seed*11.));
		float grow = i < 2 ? 1. : .42;
		vec2 d = vec2(wrapAngle(lon - sLon)*cos(sLat), lat - sLat)/(vec2(.34 - .1*float(i%2), .15 - .04*float(i%2))*grow);
		float r = length(d);
		float wake = exp(-d.y*d.y*1.2)*smoothstep(0., 1., -d.x*.3)*(1. - smoothstep(1., 7., -d.x));
		frac += (fine - .5)*.05*wake;
		if(r < 1.7)
		{
			float ang = atan(d.y, d.x) + (1.6 - r)*4.5 - spinTime*.004;
			float arms = sin(ang*2. + r*12. + fine*5.)*.5 + .5;
			float core = 1. - smoothstep(.5, 1.2, r);
			float eye = smoothstep(.04, .2, r);
			frac += (arms - .5)*.032*(1. - smoothstep(.8, 1.7, r));
			swirl = mix(vec3(.97, .88, .74), vec3(.88, .42, .27), h2)*(.7 + .4*arms)*mix(.45, 1., eye);
			swirlAmount = max(swirlAmount, core*.8);
			storm = max(storm, core);
		}
	}

	float x = 1. - abs(1. - clamp(frac, 0., 1.)*2.);
	if(tileFlip != 0)
		x = 1. - x;
	float u = fract(drift/(2.*PI) + .5);
	float row = tileRange.x + x*(tileRange.y - tileRange.x);
	vec3 raw = textureLod(tex, vec2(u, row), 3.).rgb;
	vec3 mean = textureLod(tex, vec2(.5, (tileRange.x + tileRange.y)*.5), 6.).rgb;
	vec3 shift = raw - mean;
	shift = mix(vec3(dot(shift, vec3(.3, .59, .11))), shift, .45);
	float swell = (big - .5)*.5 + (fine - .5)*.28 + sin(frac*19. + big*5.)*.08;
	vec3 base = family == 0
			? clamp(mean*.72 + shift*1.7 + swell*.55, vec3(0.), vec3(1.))
			: clamp(vec3(.5) + (raw - mean)*1.9 + swell, vec3(0.), vec3(1.));
	float zoom = 1. - smoothstep(.006, .04, pixel);
	float close = zoom > 0.
			? layeredNoise(q*11. + warp*5.) - .5 + (layeredNoise(q*37. + warp2*6.) - .5)*.7
				+ (layeredNoise(q*110. + warp*9.) - .5)*.45
			: 0.;
	base *= .84 + .32*fine + close*.62*zoom;
	base = familyColor(base);
	base = mix(base, familyColor(swirl*.75), swirlAmount);

	float polar = PI*.5 - abs(lat);
	if(polar < .5)
	{
		float a = wrapAngle(lon + spinTime*.00002);
		float sector = abs(wrapAngle(a*6.)/6.);
		float wall = polar*cos(sector)/.866;
		float limit = .3 + hash3(vec3(seed*11., 3., 1.))*.08;
		float edgeGap = (wall - limit)/.022;
		float edge = exp(-edgeGap*edgeGap);
		float spin = sin(a*2. + log(polar + .02)*5. - spinTime*.003)*.5 + .5;
		float hood = 1. - smoothstep(limit - .02, limit + .05, wall);
		vec3 calmPole = familyColor(mean*.8)*(.72 + .28*big);
		base = mix(base, calmPole, (1. - smoothstep(.06, .24, polar))*.9);
		base = mix(base, base*(.76 + .3*spin), hood*.7*smoothstep(.02, .12, polar));
		base = mix(base, familyColor(vec3(.9, .82, .68)), edge*.42);
	}
	return base;
}

void main()
{
	vec3 n = normalize(vertUnit);
	vec3 V = normalize(eyeLocal - vertPos);
	float mu = max(dot(n, V), 0.);
	float pixel = fwidth(n.x) + fwidth(n.y) + fwidth(n.z);
	float lat = asin(clamp(n.z, -1., 1.));
	float lon = atan(n.y, n.x);

	float storm;
	vec3 base = cloudsAt(n, pixel, storm);

	vec3 mainL = normalize(sunPos[0] - vertPos);
	vec3 tang = mainL - n*dot(mainL, n);
	vec3 highN = normalize(n + V*.016);
	float highT = spinTime*.0009;
	vec3 highQ = highN*vec3(4.6, 4.6, 12.) + vec3(seed*13., 0., highT);
	vec3 highWarp = vec3(valueNoise(highQ*.7 + 1.), valueNoise(highQ*.7 + 5.), valueNoise(highQ*.7 + 9.)) - .5;
	float high = layeredNoise(highQ + highWarp*2.2)*.72 + layeredNoise(highQ*3.3 + highWarp*4.)*.28;
	float highCover = smoothstep(.5, .72, high)*(family == 1 ? .7 : .42);
	vec3 castN = normalize(highN - tang*.018);
	float highShadow = smoothstep(.5, .72, layeredNoise(castN*vec3(4.6, 4.6, 12.) + vec3(seed*13., 0., highT) + highWarp*2.2));
	base *= 1. - highShadow*.3;
	base = mix(base, familyColor(vec3(.95, .92, .88)), highCover);

	vec3 lit = vec3(ambient);
#ifdef EXP_LIGHT
	if(expLightD.x > 0.)
		lit = expEncode(expSkyLocal(n));
#endif
	float sunUp = -1.;
	vec3 glow = vec3(0.);
	for(int i=0; i<3; i++)
	{
		if(sunAtten[i] <= 0.)
			continue;
		vec3 toSun = sunPos[i] - vertPos;
		float d = length(toSun);
		vec3 L = toSun/d;
		float over = dot(L, n);
		sunUp = max(sunUp, over);
		float open = ringShade(vertPos, L)*sunUnshadowed(vertPos, sunPos[i], sunSize[i]);
#ifdef EXP_LIGHT
		if(expLightD.x > 0.)
			lit += sunCol[i]*smoothstep(-.06, .9, over)*1.15*open*min(1./max(sunAtten[i]*d*d, 1e-30), expLightD.z);
		else
#endif
		lit += sunCol[i]*smoothstep(-.06, .9, over)*1.15*open/(sunAtten[i]*d*d);
		float back = pow(max(dot(-V, L), 0.), 2.)*pow(1. - mu, 1.5);
		glow += (mix(airColor, sunCol[i], .55) + vec3(.1))*back*smoothstep(-.45, .1, over)*2.6*open*emitK;
	}
	vec3 color = base*min(lit, vec3(1.15))*(.5 + .5*pow(mu, .42));

	float night = 1. - smoothstep(-.14, .14, sunUp);
	float depthPath = 1. - exp(-(1. - mu)*(1. - mu)*2.8);
	vec3 scatter = (airColor*.75 + base*.35)*depthPath*smoothstep(-.16, .32, sunUp)*.72;
	color = mix(color, scatter + color*.5, depthPath*.75) + scatter*.25 + glow;
	color += vec3(1., .44, .18)*exp(-sunUp*sunUp/.014)*(.1 + depthPath*.34);

	if(ringOuter > 0.)
		color += base*sunCol[0]*.1*night*(1. - abs(n.z))*(1. - abs(n.z))*emitK;
	if(family == 2)
		color += vec3(.95, .3, .08)*base*night*(.5 + .9*layeredNoise(n*9. + seed*7.))*emitK;

	float oval = abs(abs(lat) - (1.16 + sin(lon*3. + seed*9.)*.03));
	float curtain = .55 + .75*valueNoise(vec3(cos(lon)*14., sin(lon)*14., spinTime*.08));
	vec3 auroraCol = family == 1 ? vec3(.4, .55, 1.) : family == 4 ? vec3(.9, .3, .85) : vec3(.25, 1., .55);
	color += auroraCol*exp(-oval*oval/.0016)*curtain*(.16 + night*.75)*emitK;

	if(storm > .05)
	{
		float beat = floor(spinTime*1.6);
		float strike = step(.94, hash3(vec3(floor(lon*9.), floor(lat*9.), beat)));
		vec2 inCell = fract(vec2(lon, lat)*9.) - .5;
		color += vec3(.75, .82, 1.)*strike*storm*night*(1. - fract(spinTime*1.6))*exp(-dot(inCell, inCell)*14.)*.9;
	}
	fragColor = vec4(color, 1.);
}
