// Copyright (c) 2026 OpenShores

#version 150

uniform int								face;
uniform float							size;

uniform int								craterOn;
uniform float							seedC;
uniform float							reliefK;

out vec4								fragColor;

uniform vec4							tgDomain;
uniform uint							tgSeed;
uniform int								tgStyle;
uniform float							tgGain;
uniform vec3							tgSea;
uniform uint							tgMoistSeed;
uniform vec4							tgMoist;

const vec3 TG_G[12] = vec3[12](vec3(1, 1, 0), vec3(-1, 1, 0), vec3(1, -1, 0), vec3(-1, -1, 0), vec3(1, 0, 1), vec3(-1, 0, 1),
		vec3(1, 0, -1), vec3(-1, 0, -1), vec3(0, 1, 1), vec3(0, -1, 1), vec3(0, 1, -1), vec3(0, -1, -1));

uint tgMix(uint h)
{
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return h;
}

uint tgHash(int x, int y, int z, uint seed)
{
	uint h = seed ^ 0x9e3779b9u;
	h ^= uint(x)*0x85ebca6bu;
	h = (h << 13u) | (h >> 19u);
	h ^= uint(y)*0xc2b2ae35u;
	h = (h << 17u) | (h >> 15u);
	h ^= uint(z)*0x27d4eb2fu;
	return tgMix(h);
}

vec3 tgGrad(uint h)
{
	return TG_G[int(h % 12u)];
}

float tgNoiseD(vec3 p, uint seed, out vec3 deriv)
{
	vec3 f = floor(p);
	ivec3 i = ivec3(f);
	vec3 q = p - f;
	vec3 u = q*q*q*(q*(q*6. - 15.) + 10.);
	vec3 du = 30.*q*q*(q*(q - 2.) + 1.);
	vec3 ga = tgGrad(tgHash(i.x, i.y, i.z, seed)), gb = tgGrad(tgHash(i.x + 1, i.y, i.z, seed));
	vec3 gc = tgGrad(tgHash(i.x, i.y + 1, i.z, seed)), gd = tgGrad(tgHash(i.x + 1, i.y + 1, i.z, seed));
	vec3 ge = tgGrad(tgHash(i.x, i.y, i.z + 1, seed)), gf = tgGrad(tgHash(i.x + 1, i.y, i.z + 1, seed));
	vec3 gg = tgGrad(tgHash(i.x, i.y + 1, i.z + 1, seed)), gh = tgGrad(tgHash(i.x + 1, i.y + 1, i.z + 1, seed));
	float va = dot(ga, q), vb = dot(gb, q - vec3(1, 0, 0)), vc = dot(gc, q - vec3(0, 1, 0));
	float vd = dot(gd, q - vec3(1, 1, 0)), ve = dot(ge, q - vec3(0, 0, 1)), vf = dot(gf, q - vec3(1, 0, 1));
	float vg = dot(gg, q - vec3(0, 1, 1)), vh = dot(gh, q - vec3(1, 1, 1));
	float k1 = vb - va, k2 = vc - va, k3 = ve - va, k4 = va - vb - vc + vd, k5 = va - vc - ve + vg;
	float k6 = va - vb - ve + vf, k7 = -va + vb + vc - vd + ve - vf - vg + vh;
	vec3 gxy = (ga - gb - gc + gd)*(u.x*u.y);
	vec3 gyz = (ga - gc - ge + gg)*(u.y*u.z);
	vec3 gzx = (ga - gb - ge + gf)*(u.z*u.x);
	vec3 gxyz = (gb + gc + ge + gh - ga - gd - gf - gg)*(u.x*u.y*u.z);
	vec3 dg = ga + (gb - ga)*u.x + (gc - ga)*u.y + (ge - ga)*u.z + gxy + gyz + gzx + gxyz;
	float gx = k1 + k4*u.y + k6*u.z + k7*u.y*u.z;
	float gy = k2 + k5*u.z + k4*u.x + k7*u.z*u.x;
	float gz = k3 + k6*u.x + k5*u.y + k7*u.x*u.y;
	deriv = vec3(dg.x + du.x*gx, dg.y + du.y*gy, dg.z + du.z*gz);
	return va + k1*u.x + k2*u.y + k3*u.z + k4*u.x*u.y + k5*u.y*u.z + k6*u.z*u.x + k7*u.x*u.y*u.z;
}

float tgNoise(vec3 p, uint seed)
{
	vec3 d;
	return tgNoiseD(p, seed, d);
}

vec3 tgRotate(vec3 p)
{
	return vec3(.00*p.x + .80*p.y + .60*p.z, -.80*p.x + .36*p.y - .48*p.z, -.60*p.x - .48*p.y + .64*p.z)*2.03;
}

vec3 tgRotateT(vec3 v)
{
	return (vec3(0., .80, .60)*v.x + vec3(-.80, .36, -.48)*v.y + vec3(-.60, -.48, .64)*v.z)*2.03;
}

float tgFbm(vec3 p, uint seed, int octaves, float gain)
{
	float sum = 0., amp = 1., norm = 0.;
	for(int i=0; i<octaves; i++)
	{
		sum += tgNoise(p, seed + uint(i)*101u)*amp;
		norm += amp;
		amp *= gain;
		p = tgRotate(p);
	}
	return sum/norm;
}

vec3 tgFbmGradient(vec3 p0, uint seed, int octaves, float gain, float scale)
{
	vec3 p = p0*scale, sum = vec3(0.);
	float amp = 1., norm = 0.;
	for(int i=0; i<octaves; i++)
	{
		vec3 d;
		tgNoiseD(p, seed + uint(i)*101u, d);
		for(int k=0; k<i; k++)
			d = tgRotateT(d);
		sum += d*amp;
		norm += amp;
		amp *= gain;
		p = tgRotate(p);
	}
	return sum*(scale/norm);
}

float tgGullies(vec3 p, vec3 grad, vec3 unit, uint seed, float freq)
{
	vec3 g = grad - unit*dot(grad, unit);
	float gl = length(g);
	if(gl < 1e-9)
		return 0.;
	vec3 across = vec3(g.y*unit.z - g.z*unit.y, g.z*unit.x - g.x*unit.z, g.x*unit.y - g.y*unit.x)*(1./gl);
	vec3 q = p*freq;
	vec3 fq = floor(q);
	float sum = 0., wsum = 0.;
	for(int dz=-1; dz<=1; dz++)
		for(int dy=-1; dy<=1; dy++)
			for(int dx=-1; dx<=1; dx++)
			{
				ivec3 ic = ivec3(fq) + ivec3(dx, dy, dz);
				uint h = tgHash(ic.x, ic.y, ic.z, seed);
				vec3 c = vec3(ic) + .2 + .6*vec3(float(h & 255u), float((h >> 8u) & 255u), float((h >> 16u) & 255u))/255.;
				vec3 d = q - c;
				float r2 = dot(d, d);
				if(r2 >= 2.25)
					continue;
				float w = 1. - r2/2.25;
				w = w*w*w;
				sum += cos(dot(d, across)*6.28318530717958647692)*w;
				wsum += w;
			}
	return wsum > 0. ? sum/wsum : 0.;
}

float tgErodedFbm(vec3 p, uint seed, int octaves, float gain)
{
	float sum = 0., amp = 1., norm = 0., scale = 1.;
	vec3 slope = vec3(0.);
	for(int i=0; i<octaves; i++)
	{
		vec3 d;
		float n = tgNoiseD(p, seed + uint(i)*101u, d);
		slope += d*(amp*scale);
		sum += amp*n/(1. + .9*dot(slope, slope));
		norm += amp;
		amp *= gain;
		scale *= 2.03;
		p = tgRotate(p);
	}
	return sum/norm;
}

float tgRidged(vec3 p, uint seed, int octaves, float gain)
{
	float sum = 0., amp = 1., norm = 0., weight = 1.;
	for(int i=0; i<octaves; i++)
	{
		float r = tgNoise(p, seed + uint(i)*131u)*1.6;
		float n = 1. - sqrt(r*r + .03);
		n *= n;
		n *= weight;
		weight = clamp(n*1.4, 0., 1.);
		sum += n*amp;
		norm += amp;
		amp *= gain;
		p = tgRotate(p);
	}
	return sum/norm;
}

float tgTerrace(float h, float steps, float sharp)
{
	float s = h*steps;
	float f = floor(s);
	float t = s - f;
	return (f + smoothstep(.5 - .5/sharp, .5 + .5/sharp, t))/steps;
}

vec3 tgDomainP(vec3 unit)
{
	vec3 p = unit*tgDomain.x + tgDomain.yzw;
	vec3 warp = vec3(tgFbm(p*.55 + vec3(3.1, 7.7, 1.3), tgSeed + 11u, 3, .5),
			tgFbm(p*.55 + vec3(9.2, 2.4, 5.8), tgSeed + 23u, 3, .5),
			tgFbm(p*.55 + vec3(4.6, 8.9, 6.1), tgSeed + 37u, 3, .5));
	return p + warp*.55;
}

float tgShape(vec3 p)
{
	float continent = tgFbm(p*.32, tgSeed + 53u, 3, .5);
	if(tgStyle == 3)
		return tgFbm(p*1.3, tgSeed, 5, tgGain*.85)*.7 + continent*.4;
	if(tgStyle == 4)
		return (smoothstep(-.2, .3, continent)*2. - 1.)*.55 + tgErodedFbm(p*1.2, tgSeed, 6, tgGain)*.45;
	return tgErodedFbm(p, tgSeed, 7, tgGain) + continent*.25;
}

vec3 tgShapeGradient(vec3 p)
{
	vec3 continent = tgFbmGradient(p, tgSeed + 53u, 2, .5, .32);
	if(tgStyle == 3)
		return tgFbmGradient(p, tgSeed, 3, tgGain*.85, 1.3)*.7 + continent*.4;
	if(tgStyle == 4)
		return continent*.6 + tgFbmGradient(p, tgSeed, 3, tgGain, 1.2)*.45;
	return tgFbmGradient(p, tgSeed, 3, tgGain, 1.) + continent*.25;
}

float tgRelief(vec3 p, float land)
{
	if(tgStyle == 1)
	{
		float ridges = tgRidged(p*.9, tgSeed + 71u, 6, tgGain);
		return land*land*.45 + smoothstep(.05, .5, land)*ridges*.62;
	}
	if(tgStyle == 2)
	{
		float t = tgTerrace(land*1.15, 4., 1.6);
		return (.015 + (t*.6 + land*.4)*.5)*smoothstep(0., .05, land);
	}
	if(tgStyle == 5)
	{
		float plateau = .04 + .2*smoothstep(0., .5, land) + .12*land;
		float cut = 1. - smoothstep(0., .45, abs(tgFbm(p*1.2 + vec3(5.5, 1.1, 2.2), tgSeed + 97u, 4, .5)));
		float depth = cut*smoothstep(.05, .25, land);
		return (.015 + (plateau - .015)*(1. - .5*depth))*smoothstep(0., .2, land);
	}
	if(tgStyle == 4)
		return land < .7 ? land*land*.6 : .294 + (land - .7)*1.1;
	if(tgStyle == 3)
		return land*land*.35;
	return land*land*.65;
}

float tgAltitude(vec3 unit)
{
	vec3 p = tgDomainP(unit);
	float h = tgShape(p) - tgSea.x;
	if(h > 0.)
	{
		float span = tgSea.y - tgSea.x;
		float land = h/max(span, 1e-6);
		if(land > 1.)
			land = 1. + (land - 1.)/land;
		vec3 grad = tgShapeGradient(p);
		vec3 tangent = grad - unit*dot(grad, unit);
		float slope = length(tangent);
		float steep = smoothstep(.1, .7, slope);
		grad += vec3(tgNoise(p*9., tgSeed + 401u), tgNoise(p*9., tgSeed + 409u), tgNoise(p*9., tgSeed + 419u))*(slope*1.2);
		float gullies = tgGullies(p, grad, unit, tgSeed + 211u, 11.) + .5*tgGullies(p, grad, unit, tgSeed + 223u, 23.3);
		land += .06*gullies*steep*smoothstep(0., .12, land);
		land = max(land, 0.);
		float relief = tgRelief(p, land);
		float micro = tgFbm(p*64. + vec3(1.7, 9.2, 4.4), tgSeed + 307u, 3, .5);
		return relief + micro*(.003 + .005*smoothstep(.05, .6, land))*smoothstep(0., .03, relief);
	}
	float span = tgSea.x - tgSea.z;
	float a = h/max(span, 1e-6);
	if(a < -1.)
		a = -1. + (a + 1.)/-a;
	float e = max(2. + a, 1.);
	return -pow(-a, e);
}

float tgMoisture(vec3 unit, float altitudeFactor)
{
	float lat = asin(clamp(unit.z, -1., 1.));
	float cl = cos(lat);
	vec3 p = unit*tgMoist.x + tgMoist.yzw;
	float weather = tgFbm(p, tgMoistSeed, 5, .55);
	if(altitudeFactor < 0.)
		return smoothstep(-.35, .35, weather);
	float band = cos(lat*6.)*(.4 + .6*cl);
	float coast = 1. - smoothstep(0., .3, altitudeFactor);
	float m = .42 + band*.2 + weather*1.1 + coast*.16 - smoothstep(.6, 1.3, altitudeFactor)*.12;
	return clamp(m, 0., 1.);
}

vec3 bakeDir()
{
	vec2 st = gl_FragCoord.xy/size*2. - 1.;
	float sc = st.x, tc = st.y;
	if(face == 0)
		return normalize(vec3(1., -tc, -sc));
	if(face == 1)
		return normalize(vec3(-1., -tc, sc));
	if(face == 2)
		return normalize(vec3(sc, 1., tc));
	if(face == 3)
		return normalize(vec3(sc, -1., -tc));
	if(face == 4)
		return normalize(vec3(sc, -tc, 1.));
	return normalize(vec3(-sc, -tc, -1.));
}

float srfHash(vec3 q)
{
	q = fract(q*.3183099 + .1);
	q *= 17.;
	return fract(q.x*q.y*q.z*(q.x + q.y + q.z));
}

float srfNoise(vec3 q)
{
	vec3 i = floor(q);
	vec3 f = fract(q);
	f = f*f*(3. - 2.*f);
	return mix(mix(mix(srfHash(i), srfHash(i + vec3(1., 0., 0.)), f.x), mix(srfHash(i + vec3(0., 1., 0.)), srfHash(i
			+ vec3(1., 1., 0.)), f.x), f.y),
		mix(mix(srfHash(i + vec3(0., 0., 1.)), srfHash(i + vec3(1., 0., 1.)), f.x), mix(srfHash(i + vec3(0., 1., 1.)),
				srfHash(i + vec3(1., 1., 1.)), f.x), f.y), f.z);
}

float srfFbm(vec3 q)
{
	float s = 0., a = .5;
	for(int i=0; i<5; i++)
	{
		s += srfNoise(q)*a;
		q = q*2.07 + vec3(3.1, 1.7, 5.3);
		a *= .5;
	}
	return s;
}

const int								craterV2 = 1;

float crHash(vec3 q)
{
	q = fract(q*vec3(.1031, .1030, .0973));
	q += dot(q, q.yxz + 33.33);
	return fract((q.x + q.y)*q.z);
}

float crNoise(vec3 p)
{
	vec3 i = floor(p), f = fract(p);
	f = f*f*(3. - 2.*f);
	return mix(mix(mix(crHash(i), crHash(i + vec3(1., 0., 0.)), f.x), mix(crHash(i + vec3(0., 1., 0.)), crHash(i + vec3(1.,
			1., 0.)), f.x), f.y),
		mix(mix(crHash(i + vec3(0., 0., 1.)), crHash(i + vec3(1., 0., 1.)), f.x), mix(crHash(i + vec3(0., 1., 1.)), crHash(i
				+ vec3(1., 1., 1.)), f.x), f.y), f.z);
}

void crProfileAged(float r, float flr, float deg, out float h, out float dh)
{
	h = 0.;
	dh = 0.;
	float depth = 1. - .65*deg;
	float fl = mix(flr, .1, deg*.6);
	if(r < 1.)
	{
		float q = max(r - fl, 0.)/(1. - fl);
		float qq = mix(q*q, q*(2. - q)*.5 + q*q*.5, deg*.5);
		h = (qq - 1.)*depth;
		dh = mix(2.*q, 1. - q + q, deg*.5)/(1. - fl)*depth;
	}
	float rw = .17*(1. + 1.6*deg);
	float x = (r - 1.)/rw;
	float g = exp(-x*x);
	float rim = .3*(1. - .75*deg);
	h += rim*g;
	dh += rim*g*(-2.*x/rw);
	if(r > 1.)
	{
		float fade = 1. - smoothstep(2., 2.6, r);
		float ek = .12*(1. - .8*deg);
		float e = ek/(r*r*r);
		h += e*fade;
		dh += -3.*ek/(r*r*r*r)*fade;
	}
}

void crProfile(float r, float flr, out float h, out float dh)
{
	h = 0.;
	dh = 0.;
	if(r < 1.)
	{
		float q = max(r - flr, 0.)/(1. - flr);
		h = q*q - 1.;
		dh = 2.*q/(1. - flr);
	}
	float x = (r - 1.)/.17;
	float g = exp(-x*x);
	h += .3*g;
	dh += .3*g*(-2.*x/.17);
	if(r > 1.)
	{
		float fade = 1. - smoothstep(2., 2.6, r);
		float e = .12/(r*r*r);
		h += e*fade;
		dh += -.36/(r*r*r*r)*fade;
	}
}

vec3 craterField(vec3 u, float mare, int o0, int o1, float seedC, float lodPx, out vec3 grad)
{
	grad = vec3(0.);
	float h = 0., alb = 1., bright = 0.;
	float dens = 1.;
	if(craterV2 != 0)
	{
		float n = crNoise(u*2.3 + seedC*.37)*.6 + crNoise(u*5.9 + seedC*.11 + 4.)*.4;
		dens = mix(.22, 1.75, smoothstep(.28, .72, n));
	}
	for(int o=0; o<8; o++)
	{
		if(o < o0)
			continue;
		if(o > o1)
			break;
		float f = 5.*exp2(float(o));
		float vis = smoothstep(.6, 1.6, (.1/f)/max(lodPx, 1e-7));
		if(vis <= 0.)
			continue;
		vec3 p = u*f;
		vec3 base = floor(p - .5);
		for(int k=0; k<8; k++)
		{
			vec3 cell = base + vec3(float(k & 1), float((k >> 1) & 1), float((k >> 2) & 1));
			vec3 key = cell + vec3(float(o)*17.31, seedC, float(o)*3.7);
			float hh = crHash(key);
			float prob = (o >= 5 ? .3 : .62)*(1. - .55*mare*step(.5, float(o)));
			if(craterV2 != 0 && o > 0)
				prob = min(prob*dens, .97);
			if(hh > prob)
				continue;
			vec3 cpos = (cell + vec3(crHash(key + 1.7), crHash(key + 4.3), crHash(key + 9.1)))/f;
			vec3 cn = normalize(cpos);
			if(dot(cn, u) < .9)
				continue;
			float s = crHash(key + 5.5);
			float rad = (.07 + .2*s*s)/f;
			vec3 dv = u - cn;
			float dist = length(dv);
			float r = dist/rad;
			if(r > 2.6)
				continue;
			float age = crHash(key + 7.7);
			float young = step(.9, age);
			float deg = craterV2 != 0 ? (1. - smoothstep(.0, .9, age))*(.55 + .45*s) : 0.;
			float ch, cdh;
			if(craterV2 != 0)
				crProfileAged(r, .25 + .35*s, deg, ch, cdh);
			else
				crProfile(r, .25 + .35*s, ch, cdh);
			vec3 t = dv - u*dot(dv, u);
			float tl = length(t);
			vec3 dir = tl > 1e-9 ? t/tl : vec3(0.);
			grad += dir*cdh*.42*vis;
			h += ch*rad*vis;
			float ej = r > 1. ? exp(-(r - 1.)*2.2) : 0.;
			alb *= mix(1., r < 1. ? .9 + .05*young : 1., vis);
			bright += vis*young*(r < 1. ? .18 : .32*ej)*(o >= 5 ? .3 : 1.);
			bright += vis*(1. - young)*(r < 1.15 ? -.04 : 0.)*(craterV2 != 0 ? 1. - deg : 1.);
			if(craterV2 != 0)
				bright += vis*(1. - young)*(1. - deg)*(r < 1. ? .05 : .08*ej)*(o >= 5 ? .3 : 1.);
		}
	}
	return vec3(h, alb, bright);
}

float crRays(vec3 u, float seedC)
{
	float ray = 0.;
	for(int k=0; k<7; k++)
	{
		vec3 key = vec3(float(k)*13.1, seedC, 77.);
		vec3 c = normalize(vec3(crHash(key), crHash(key + 2.), crHash(key + 5.)) - .5);
		float rad = .012 + .03*crHash(key + 8.);
		vec3 dv = u - c;
		float r = length(dv)/rad;
		if(r > 14. || dot(u, c) < 0.)
			continue;
		vec3 e1 = normalize(cross(abs(c.z) < .9 ? vec3(0., 0., 1.) : vec3(1., 0., 0.), c));
		vec3 e2 = cross(c, e1);
		float a = atan(dot(dv, e2), dot(dv, e1));
		float n = 0.;
		for(int j=0; j<2; j++)
		{
			float fq = j == 0 ? 7. : 23.;
			float xi = floor(a/6.2831853*fq*6.), xf = fract(a/6.2831853*fq*6.);
			float h0 = crHash(vec3(mod(xi, fq*6.), float(k), fq)), h1 = crHash(vec3(mod(xi + 1., fq*6.), float(k), fq));
			n += pow(mix(h0, h1, smoothstep(0., 1., xf)), 6.)*(j == 0 ? 1. : .6);
		}
		float fall = smoothstep(1., 1.5, r)*exp(-(r - 1.)/(3.5 + 3.*crHash(key + 3.)));
		ray += n*fall*.7;
	}
	return ray;
}

float mareAt(vec3 u, float seedC)
{
	return smoothstep(.5, .66, srfFbm(u*1.7 + seedC*1.3));
}

void main()
{
	vec3 u = bakeDir();
	float alt = tgAltitude(u);
	if(craterOn != 0)
	{
		vec3 g;
		vec3 cr = craterField(u, mareAt(u, seedC), 0, 4, seedC, 2./size, g);
		alt += cr.x/max(reliefK, 1e-5);
	}
	fragColor = vec4(alt, 0., 0., 1.);
}
