// Copyright (c) 2026 OpenShores

#version 150

uniform int								face;
uniform float							size;
uniform float							texel;
uniform vec3							bakeSunL;

out vec4								fragColor;

#ValueNoise

uniform sampler2D						tex;
uniform vec2							tileRange;
uniform int								tileFlip;
uniform int								family;
uniform float							seed;
uniform float							spinTime;
const int								giantFx = 1;
const int								bandFx = 1;
const int								gameBand = 1;
const int								eddyTrails = 1;
const float								PI = 3.1415926;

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
	if(giantFx != 0)
	{
		vec3 fq = flow*vec3(9., 9., 26.) + warp*4. + seed*17.;
		vec3 w3 = vec3(layeredNoise(fq + vec3(0., 0., t*2.)), layeredNoise(fq + vec3(3.3, 7.1, -t*2.)), 0.) - .5;
		float eddy = layeredNoise(fq*2.3 + w3*5.);
		frac += (eddy - .5)*.012*calm*(.6 + .8*abs(shear));
	}

	vec3 swirl = vec3(0.);
	float swirlAmount = 0.;
	vec3 trailCol = vec3(0.);
	float trailAmount = 0.;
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
		float wx = -d.x;
		if(eddyTrails != 0 && wx > .7 && wx < 9.5 && abs(d.y) < 1.8)
		{
			float ci = floor((wx - .7)/1.3);
			float side = mod(ci, 2.) < 1. ? 1. : -1.;
			vec2 e = vec2(wx, d.y) - vec2(.7 + (ci + .5)*1.3, side*(.32 + .05*ci));
			float grow = 1. + .1*ci;
			float er = length(e/(vec2(.62, .4)*grow));
			float life = smoothstep(.7, 1.5, wx)*(1. - smoothstep(4., 9.5, wx));
			float inE = (1. - smoothstep(.45, 1.05, er))*life;
			if(inE > 0.)
			{
				float sa = atan(e.y, e.x) + (1.1 - er)*4.*side - spinTime*.003*side;
				float arm = sin(sa*2. + er*7. + fine*4.)*.5 + .5;
				frac += (arm - .5)*.03*inE;
				trailCol = mix(vec3(.97, .9, .78), vec3(.9, .5, .32), h2)*(.75 + .35*arm);
				trailAmount = max(trailAmount, inE*(.3 + .25*arm)*(i < 2 ? 1. : .6));
			}
		}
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
	vec3 raw = textureLod(tex, vec2(u, row), giantFx != 0 ? 1.5 : 3.).rgb;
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
	base = mix(base, familyColor(trailCol*.75), trailAmount*(1. - swirlAmount));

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

float fbmA(vec3 q, int oct)
{
	float s = 0., a = .5, t = 0.;
	for(int i=0; i<6; i++)
	{
		if(i >= oct)
			break;
		s += valueNoise(q)*a;
		t += a;
		q = q*2.07 + vec3(4.1, 1.3, 7.7);
		a *= .5;
	}
	return s/t;
}

vec3 bandsAt(vec3 n, float pixel, out float storm)
{
	float lat = asin(clamp(n.z, -1., 1.));
	float lon = atan(n.y, n.x);
	float K = 11. + floor(fract(seed*13.)*5.);
	float ph = seed*6.2831853;
	float phi = lat + .035*sin(lat*3. + ph);
	float z0 = sin(phi*K + ph);
	float bnd = exp(-z0*z0/.2);
	float jet = cos(phi*K + ph);
	float drift = lon + spinTime*.00005*jet;
	vec3 flow = vec3(cos(drift)*cos(lat), sin(drift)*cos(lat), sin(lat));
	float detail = 1. - smoothstep(.004, .03, pixel);
	vec3 q = flow*vec3(4.5, 4.5, 40.) + seed*29.;
	vec3 w1 = vec3(fbmA(q*.5 + vec3(0., 0., spinTime*.0004), 3), fbmA(q*.5 + vec3(5.2, 1.3, 2.), 3), 0.) - .5;
	float turb = fbmA(q + w1*4., 4) - .5;
	float wave = sin(drift*(22. + 12.*fract(seed*7.)) + turb*9.)*.5;
	float shearAmp = .002 + .055*bnd;
	float lat2 = phi + (turb + wave*bnd*.7)*shearAmp + w1.x*.006;
	float t = (lat2*K + ph)/PI;
	float tq = floor(t) + smoothstep(.42, .58, fract(t));
	float latQ = (tq*PI - ph)/K;
	float z = sin(lat2*K + ph);
	float zone = smoothstep(-.28, .22, z + .1*sin(lat2*K*.37 + ph*2.));
	float edge = exp(-z*z/.08);
	float frac = clamp(acos(clamp(sin(mix(latQ, lat2, .25)), -1., 1.))/PI, 0., 1.);
	float x = 1. - abs(1. - frac*2.);
	if(tileFlip != 0)
		x = 1. - x;
	float u = fract(drift/(2.*PI) + .5);
	float row = tileRange.x + x*(tileRange.y - tileRange.x);
	vec3 raw = (textureLod(tex, vec2(u, row), 4.).rgb + textureLod(tex, vec2(u + .25, row), 4.).rgb
			+ textureLod(tex, vec2(u + .5, row), 4.).rgb + textureLod(tex, vec2(u + .75, row), 4.).rgb)*.25;
	vec3 mean = textureLod(tex, vec2(.5, (tileRange.x + tileRange.y)*.5), 6.).rgb;
	float lr = dot(raw, vec3(.3, .59, .11)), lm = dot(mean, vec3(.3, .59, .11));
	vec3 hue = raw/max(lr, .02);
	float rowK = clamp(lr/max(lm, .02), .6, 1.4);
	vec3 zoneC = mix(mean, vec3(1.), .5)*mix(vec3(1.), hue, .4)*mix(1., rowK, .4);
	vec3 beltC = mean*.42*mix(vec3(1.), hue*vec3(1.08, .95, .84), .6)*mix(1., rowK, .5);
	if(family == 0)
		beltC = mix(raw*.7, mean*.5, .35)*mix(vec3(1.), hue*vec3(1.08, .95, .84), .6);
	float var = fbmA(flow*vec3(1.5, 1.5, 30.) + seed*11., 3);
	vec3 base = mix(beltC*(.7 + .6*var), zoneC*(.88 + .24*var), zone);
	float streak = fbmA(flow*vec3(3., 3., 150.) + w1*1.5 + seed*3., 4) - .5;
	base *= 1. + streak*.22*(detail*.7 + .3);
	base *= 1. + turb*(.08 + .9*edge)*(detail*.6 + .4);
	float fine = detail > .01 ? (fbmA(q*4. + w1*8., 3) - .5)*detail : 0.;
	base *= 1. + fine*(.15 + .6*edge);
	float eqz = exp(-pow(lat/.13, 2.));
	float fest = smoothstep(.62, .82, fbmA(vec3(drift*7., lat*30., seed*5.) + w1*2., 4))*exp(-pow((abs(lat) - .1)/.05, 2.));
	base = mix(base, base*vec3(.55, .62, .78), fest*.75*(1. - eqz*.3));
	storm = 0.;
	for(int i=0; i<6; i++)
	{
		float h = hash3(vec3(seed*97., float(i), 2.));
		float h2 = hash3(vec3(seed*53., float(i), 7.));
		float h3 = hash3(vec3(seed*31., float(i), 5.));
		float k = floor(h*K*.9) - K*.45;
		float sLat = (k + .5 + (h3 - .5)*.2)/K*1.0 - ph/K;
		if(abs(sLat) > 1.3)
			continue;
		float sLon = wrapAngle(h2*6.2831853 + spinTime*.00003*cos(sLat*K + ph));
		float size = i == 0 ? 1. : .35 + .35*h3;
		vec2 d = vec2(wrapAngle(lon - sLon)*cos(sLat), lat - sLat)/(vec2(.22, .085)*size);
		float r = length(d);
		if(r > 2.2)
			continue;
		float ang = atan(d.y, d.x) + (1.8 - r)*3.2 - spinTime*.004;
		float spiral = .5 + .5*sin(ang*2. + r*9. + turb*4.);
		float core = 1. - smoothstep(.55, 1.05, r);
		float ring = exp(-pow((r - 1.)/.16, 2.));
		vec3 oval = i == 0 ? mix(vec3(.95, .55, .38), vec3(.78, .32, .2), spiral) : mix(vec3(.96, .93, .88), vec3(.82, .8,
				.78), spiral);
		base = mix(base, base*.62, ring*.7);
		base = mix(base, familyColor(oval*mix(1., lm*1.6, .3)), core*.88);
		storm = max(storm, core);
	}
	float polar = PI*.5 - abs(lat);
	float hood = 1. - smoothstep(.18, .42, polar);
	base = mix(base, mean*.6*(.8 + .4*fbmA(n*14. + seed, 3)), hood*.85);
	return familyColor(clamp(base, 0., 1.5));
}

float bandDetail(vec3 n, float pixel)
{
	float lat = asin(clamp(n.z, -1., 1.));
	float lon = atan(n.y, n.x);
	float shear = sin(lat*7. + seed*11.)*.5 + sin(lat*13. + seed*5.)*.3;
	float drift = lon + spinTime*.00004*shear;
	vec3 flow = vec3(cos(drift)*cos(lat), sin(drift)*cos(lat), sin(lat));
	float detail = 1. - smoothstep(.004, .03, pixel);
	vec3 w1 = vec3(fbmA(flow*vec3(2.2, 2.2, 20.) + seed*7., 3), fbmA(flow*vec3(2.2, 2.2, 20.) + seed*7. + 5.3, 3), 0.) - .5;
	float streak = fbmA(flow*vec3(3., 3., 150.) + w1*1.5 + seed*3., 4) - .5;
	float fine = detail > .01 ? fbmA(flow*vec3(18., 18., 160.) + w1*8. + seed*5., 3) - .5 : 0.;
	return 1. + streak*.16*(detail*.7 + .3) + fine*.18*detail;
}

vec3 giantBase(vec3 n, vec3 V, vec3 tang, float pixel, out float storm)
{
	bool gameLook = bandFx == 0 || gameBand != 0;
	vec3 base = gameLook ? cloudsAt(n, pixel, storm) : bandsAt(n, pixel, storm);
	if(bandFx != 0 && gameBand != 0)
		base *= bandDetail(n, pixel);
	if(gameLook)
	{
		vec3 highN = normalize(n + V*.016);
		float highT = spinTime*.0009;
		vec3 highQ = highN*vec3(4.6, 4.6, 12.) + vec3(seed*13., 0., highT);
		vec3 highWarp = vec3(valueNoise(highQ*.7 + 1.), valueNoise(highQ*.7 + 5.), valueNoise(highQ*.7 + 9.)) - .5;
		float high = layeredNoise(highQ + highWarp*2.2)*.72 + layeredNoise(highQ*3.3 + highWarp*4.)*.28;
		float highCover = smoothstep(.5, .72, high)*(family == 1 ? .7 : .42);
		vec3 castN = normalize(highN - tang*.018);
		float highShadow = smoothstep(.5, .72, layeredNoise(castN*vec3(4.6, 4.6, 12.) + vec3(seed*13., 0., highT)
				+ highWarp*2.2));
		base *= 1. - highShadow*.3;
		base = mix(base, familyColor(vec3(.95, .92, .88)), highCover);
	}
	if(giantFx != 0 && bandFx == 0)
		base = clamp((base - .5)*1.45 + .52, 0., 1.);
	else if(giantFx != 0 && gameLook)
		base = clamp((base - .5)*1.12 + .51, 0., 1.);
	return base;
}

void main()
{
	vec2 st = gl_FragCoord.xy/size*2. - 1.;
	float sc = st.x, tc = st.y;
	vec3 d;
	if(face == 0)
		d = vec3(1., -tc, -sc);
	else if(face == 1)
		d = vec3(-1., -tc, sc);
	else if(face == 2)
		d = vec3(sc, 1., tc);
	else if(face == 3)
		d = vec3(sc, -1., -tc);
	else if(face == 4)
		d = vec3(sc, -tc, 1.);
	else
		d = vec3(-sc, -tc, -1.);
	vec3 n = normalize(d);
	float storm;
	vec3 base = giantBase(n, vec3(0.), bakeSunL - n*dot(bakeSunL, n), texel, storm);
	fragColor = vec4(clamp(base, 0., 1.), storm);
}
