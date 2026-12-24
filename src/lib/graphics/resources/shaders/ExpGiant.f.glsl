// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

#define MAX_SHADOW_BODIES 8

uniform mat4							pmv;
uniform float							R;
uniform vec3							eyeL;
uniform float							edgePix;
uniform vec3							sunPos[3];
uniform vec3							sunCol[3];
uniform float							sunAtten[3];
uniform float							sunSize[3];
uniform float							lightCap;
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[MAX_SHADOW_BODIES];
uniform sampler2D						texRingP;
uniform vec2							ringR;
uniform vec4							ringZone;
uniform float							ringTauK;
uniform vec2							shineR;
uniform vec3							ringAlb;
uniform sampler3D						texGNoise;
uniform vec3							airColor;
uniform float							ambient;
uniform int								envOn;
uniform samplerCube						texEnv;
uniform float							envLod;
uniform int								autoExp;
uniform sampler2D						adapt;
uniform vec2							evRange;
uniform float							skyCap;
uniform int								bakeOn;
uniform samplerCube						texGiantBake;
uniform float							bakeTexel;
uniform float							bakeK;
uniform int								hasAtm;
uniform float							atmTop;
uniform sampler2D						texTrans;

in vec3									vLocal;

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

float hdRzHash(float i)
{
	uint n = uint(int(i) + 1048576)*747796405u + 2891336453u;
	n = ((n >> ((n >> 28u) + 4u)) ^ n)*277803737u;
	n = (n >> 22u) ^ n;
	return float(n)*(1./4294967295.);
}

float hdRzNoise(float x)
{
	float i = floor(x), f = fract(x);
	f = f*f*(3. - 2.*f);
	return mix(hdRzHash(i), hdRzHash(i + 1.), f);
}

float hdRingZoneK(float x, out float zC, out float zA, out float band)
{
	float gx = ringZone.x, sd = ringZone.z;
	bool rich = ringZone.w > 0.;
	zC = 1. - smoothstep(gx*(rich ? .36 : .3), gx*(rich ? .44 : .5), x);
	zA = smoothstep(gx + (rich ? .02 : .01), gx + (rich ? .03 : .035), x);
	float zB = (1. - zC)*(1. - zA);
	band = hdRzNoise(x*23. + sd*5.)*.6 + hdRzNoise(x*61. + sd*17.)*.4;
	return rich ? zC*(.1 + .16*band) + zB*(1.2 + .3*band) + zA*(.6 + .25*band) : zC*(.22 + .2*band) + zB*(1.15 + .25*band)
			+ zA*(.62 + .25*band);
}

float hdRingShadowZone(float x, float blur)
{
	if(ringZone.y <= 0. || ringZone.y > 1.5)
		return 1.;
	float zC, zA, band;
	float k = hdRingZoneK(clamp(x, 0., 1.), zC, zA, band);
	float hw = .02;
	float d = abs(x - ringZone.x);
	return k*mix(.06, 1., smoothstep(hw - blur*.5 - .002, hw + blur*.5 + .002, d));
}

float hdRingShadowF(vec3 P, vec3 L, float sunAng, float foot)
{
	if(ringR.y <= 0. || abs(L.z) < 1e-4)
		return 1.;
	float along = -P.z/L.z;
	if(along <= 0.)
		return 1.;
	float x = (length((P + L*along).xy) - ringR.x)/(ringR.y - ringR.x);
	float blur = max(along*sunAng, foot*(1. + length(L.xy)/max(abs(L.z), 1e-4)))/(ringR.y - ringR.x);
	blur = max(blur, 1e-6);
	float cov = clamp((min(x + blur*.5, 1.) - max(x - blur*.5, 0.))/blur, 0., 1.);
	if(cov <= 0.)
		return 1.;
	float a = textureLod(texRingP, vec2(clamp(x, 0., 1.), .5), log2(max(blur*float(textureSize(texRingP, 0).x), 1.))).a
			*hdRingShadowZone(x, blur);
	return mix(1., max(exp(-a*ringTauK/max(abs(L.z), .01)), .015), cov);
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

vec3 envTerm(vec3 d)
{
	return expSkyLocal(d);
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

vec3 sunIrr(int i, vec3 P)
{
	if(sunAtten[i] <= 0.)
		return vec3(0.);
	vec3 toSun = sunPos[i] - P;
	return sunCol[i]*min(1./max(sunAtten[i]*dot(toSun, toSun), 1e-30), lightCap);
}

void main()
{
	vec3 rd = normalize(vLocal - eyeL);
	float eb = dot(eyeL, rd);
	float eh = eb*eb - dot(eyeL, eyeL) + R*R;
	if(eh < 0.)
		discard;
	float edgeCov = clamp((R - sqrt(max(dot(eyeL, eyeL) - eb*eb, 0.)))/max(-eb*edgePix, 1e-9), 0., 1.);
	float et = -eb - sqrt(eh);
	if(et < 0. || edgeCov <= 0.)
		discard;
	vec3 n = normalize(eyeL + rd*et);
	vec4 clip = pmv*vec4(n*R, 1.);
	gl_FragDepth = clamp(clip.z/clip.w*.5 + .5, 0., 1.);
	vec3 P = n*R;
	vec3 V = normalize(eyeL - P);
	float mu = max(dot(n, V), 0.);
	float pixel = fwidth(n.x) + fwidth(n.y) + fwidth(n.z);
	float lat = asin(clamp(n.z, -1., 1.));
	float lon = atan(n.y, n.x);
	vec3 mainL = normalize(sunPos[0] - P);
	vec3 tang = mainL - n*dot(mainL, n);
	float storm;
	vec3 base;
	float deckH;
	float emboss = 0.;
	if(bakeOn != 0)
	{
		vec4 bk = texture(texGiantBake, n);
		base = bk.rgb;
		storm = bk.a;
		deckH = dot(base, vec3(.3, .59, .11))*smoothstep(bakeTexel*.7, bakeTexel*2.5, pixel);
		float fine = 1. - smoothstep(bakeTexel*.6, bakeTexel*1.6, pixel);
		if(fine > 0.)
			base *= 1. + ((valueNoise(n*bakeK) - .5)*.16 + (valueNoise(n*bakeK*2.7 + 3.1) - .5)*.1)*fine;
	}
	else
	{
		base = giantBase(n, V, tang, pixel, storm);
		deckH = dot(base, vec3(.3, .59, .11));
	}
	{
		float z1 = 1. - smoothstep(.004, .012, pixel);
		if(z1 > 0.)
		{
			float lat = asin(clamp(n.z, -1., 1.));
			float shear = sin(lat*7. + seed*11.)*.5 + sin(lat*13. + seed*5.)*.3;
			float a = spinTime*.00004*shear;
			vec4 fp = family == 1 ? vec4(5.5, .6, .45, 0.) : family == 2 ? vec4(2., 1.1, 1.35, 0.) : family == 3 ? vec4(4.,
					.8, .7, 0.)
						: family == 4 ? vec4(2.5, 1.05, 1.15, 0.) : vec4(3., 1., 1.25, 0.);
			vec3 f = vec3(n.x*cos(a) - n.y*sin(a), n.x*sin(a) + n.y*cos(a), n.z);
			vec3 q = vec3(f.xy, f.z*fp.x)*3.1 + seed*7.3;
			vec4 w = texture(texGNoise, q*.37);
			vec3 qw = q + (w.rgb - .5)*.9;
			float z2 = 1. - smoothstep(.0015, .005, pixel);
			float z3 = 1. - smoothstep(.0005, .0017, pixel);
			float edge = .55 + .45*abs(cos(lat*7. + seed*11.));
			float d, dh = 0.;
			vec3 tr = vec3(tang.x*cos(a) - tang.y*sin(a), tang.x*sin(a) + tang.y*cos(a), tang.z);
			vec3 dq = vec3(tr.xy, tr.z*fp.x);
			float tl = length(tang);
			dq *= 1.5/(float(textureSize(texGNoise, 0).x)*max(length(dq), 1e-5));
			{
				float ph = fract(spinTime*.0004 + seed*3.);
				float jet = cos(lat*7. + seed*11.)*.5 + cos(lat*13. + seed*5.)*.3;
				float s1 = (ph - .5)*.9*shear, s2 = (fract(ph + .5) - .5)*.9*shear;
				float k1 = (ph - .5)*jet, k2 = (fract(ph + .5) - .5)*jet;
				vec3 east = vec3(-f.y, f.x, 0.)*3.1;
				vec3 qa = qw + east*s1, qb = qw + east*s2;
				float wa = 1. - abs(2.*ph - 1.);
				float ta = texture(texGNoise, qa).r, tb = texture(texGNoise, qb).r;
				float t1 = mix(tb, ta, wa);
				vec3 curl = vec3(-f.y, f.x, 0.)*(w.a - .5)*1.6;
				float t2a = texture(texGNoise, qa*3.3 + (ta - .5)*1.3 + w.gba*.5 + curl*k1*6.).g;
				float t2b = texture(texGNoise, qb*3.3 + (tb - .5)*1.3 + w.gba*.5 + curl*k2*6.).g;
				float fa = 1. - abs(t2a*2. - 1.), fb = 1. - abs(t2b*2. - 1.);
				float fil = mix(fb*fb*fb, fa*fa*fa, wa);
				float t3 = texture(texGNoise, qw*10.7 + (mix(t2b, t2a, wa) - .5)*1.6).b;
				float keep = 1.25 - .5*abs(wa - .5);
				d = ((t1 - .5)*.7*z1*fp.y + (fil - .3)*.9*z2*fp.z*keep + (t3 - .5)*.6*z3)*edge;
				{
					float t1s = mix(texture(texGNoise, qb + dq).r, texture(texGNoise, qa + dq).r, wa);
					float f2a = 1. - abs(texture(texGNoise, qa*3.3 + (ta - .5)*1.3 + w.gba*.5 + curl*k1*6. + dq).g*2. - 1.);
					float f2b = 1. - abs(texture(texGNoise, qb*3.3 + (tb - .5)*1.3 + w.gba*.5 + curl*k2*6. + dq).g*2. - 1.);
					dh = ((t1s - t1)*1.5*z1 + (mix(f2b*f2b*f2b, f2a*f2a*f2a, wa) - fil)*.5*z2*keep)*edge*tl;
				}
			}
			float l = dot(base, vec3(.3, .59, .11));
			emboss = dh;
			base = clamp(base*(1. + d*.56) + (d - .1)*.09*smoothstep(.1, .6, l), 0., 1.);
		}
	}
	vec3 alb = min(pow(clamp(base, 0., 1.), vec3(2.2))*1.6, vec3(.95));
	vec3 col = vec3(0.);
	float sunUp = -1.;
	vec3 hGrad = vec3(0.);
	{
		float hh = deckH;
		vec3 dpx = dFdx(P), dpy = dFdy(P);
		vec3 r1 = cross(dpy, n), r2 = cross(n, dpx);
		float det = dot(dpx, r1);
		float fadeR = (1. - smoothstep(.012, .04, pixel))*smoothstep(.02, .12, mu);
		hGrad = abs(det) > 1e-12 ? (r1*dFdx(hh) + r2*dFdy(hh))/det*R*fadeR : vec3(0.);
	}
	for(int i=0; i<3; i++)
	{
		if(sunAtten[i] <= 0.)
			continue;
		vec3 toSun = sunPos[i] - P;
		float d = length(toSun);
		vec3 L = toSun/d;
		float ang = max(sunSize[i]/d, 1e-4);
		float over = dot(L, n);
		sunUp = max(sunUp, over);
		float open = hdRingShadowF(P, L, ang, pixel*R)*sunUnshadowed(P, sunPos[i], sunSize[i]);
		vec3 Ts = vec3(smoothstep(-ang, ang, over));
		if(hasAtm != 0)
		{
			float hz = -sqrt(max(1. - 1./(1.0001*1.0001), 0.));
			Ts = airTransmittance(1.0001, max(over, hz + 1e-4))*smoothstep(-ang, ang, over);
		}
		float mu0 = max(over, 0.);
		{
			float sl = clamp(dot(hGrad, L)*.014 + emboss, -.22, .22);
			mu0 = clamp(mu0 - sl, mu0*.45, mu0*1.7 + .03)*smoothstep(-.02, .06, over);
		}
		float limb = pow(mu0, .9)*(.22 + .78*pow(max(mu, 0.), .55));
		col += alb*sunIrr(i, P)*Ts*open*limb;
	}
	col += alb*envTerm(n);
	{
		for(int i=0; i<3; i++)
		{
			if(sunAtten[i] <= 0.)
				continue;
			vec3 L = normalize(sunPos[i] - P);
			float muS = dot(n, L);
			float nu = dot(-V, L);
			float rim = pow(1. - mu, 6.);
			float fwd = .04 + 4.*pow(max(nu, 0.), 6.);
			col += sunIrr(i, P)*mix(vec3(1.), airColor, .5)*rim*fwd*smoothstep(-.2, .1, muS)*.35
					*sunUnshadowed(P, sunPos[i], sunSize[i]);
		}
	}
	if(shineR.y > 0. && sunAtten[0] > 0. && sunUp < .35)
	{
		vec3 Ls = normalize(sunPos[0] - P);
		float mu0 = max(abs(Ls.z), .02);
		float viewSide = sign(P.z + 1e-3);
		vec3 E = vec3(0.);
		float dA = 3.14159*(shineR.y*shineR.y - shineR.x*shineR.x)/16.;
		for(int j=0; j<2; j++)
			for(int k=0; k<8; k++)
			{
				float x = (float(j) + .5)/2.;
				float rr = mix(shineR.x, shineR.y, x);
				float az = (float(k) + .5 + .5*float(j))*.785398;
				vec3 Q = vec3(cos(az), sin(az), 0.)*rr;
				vec3 D = Q - P;
				float dd = length(D);
				D /= dd;
				float cp = dot(n, D);
				if(cp <= 0.)
					continue;
				vec3 Lq = normalize(sunPos[0] - Q);
				float b = dot(Q, Lq);
				if(b < 0. && b*b - dot(Q, Q) + R*R > 0.)
					continue;
				float mu = max(abs(D.z), .02);
				float tau = textureLod(texRingP, vec2(x, .5), 2.).a*ringTauK;
				float refl = mu0/(mu0 + mu)*(1. - exp(-tau*(1./mu0 + 1./mu)));
				float trans = abs(mu0 - mu) > 1e-3 ? mu0/(mu0 - mu)*(exp(-tau/mu0) - exp(-tau/mu)) : tau/mu*exp(-tau/mu);
				float lit = viewSide*sign(Ls.z) > 0. ? refl : max(trans, 0.)*.8;
				E += vec3(lit*cp*mu*dA/(dd*dd));
			}
		col += alb*ringAlb*sunIrr(0, P)*E*.3183*(1. - smoothstep(.1, .35, sunUp));
	}
	float night = 1. - smoothstep(-.14, .14, sunUp);
	if(family == 2)
		col += vec3(.95, .3, .08)*alb*night*(.5 + .9*layeredNoise(n*9. + seed*7.))*.4;
	float oval = abs(abs(lat) - (1.16 + sin(lon*3. + seed*9.)*.03));
	float curtain = .55 + .75*valueNoise(vec3(cos(lon)*14., sin(lon)*14., spinTime*.08));
	vec3 auroraCol = family == 1 ? vec3(.4, .55, 1.) : family == 4 ? vec3(.9, .3, .85) : vec3(.25, 1., .55);
	col += auroraCol*exp(-oval*oval/.0016)*curtain*night*.02;
	if(storm > .05)
	{
		float beat = floor(spinTime*1.6);
		float strike = step(.94, hash3(vec3(floor(lon*9.), floor(lat*9.), beat)));
		vec2 inCell = fract(vec2(lon, lat)*9.) - .5;
		col += vec3(.75, .82, 1.)*strike*storm*night*(1. - fract(spinTime*1.6))*exp(-dot(inCell, inCell)*14.)*.6;
	}
	fragColor = vec4(pow(max(col, vec3(0.)), vec3(1./2.2)), edgeCov);
}
