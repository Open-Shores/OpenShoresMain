// Copyright (c) 2026 OpenShores

#version 150

uniform int								face;
uniform float							size;
uniform samplerCube						texHeight;
uniform sampler2D						texFar;
uniform float							farStep;
uniform int								hasWater;
uniform int								craterOn;
uniform int								iceWorld;
uniform float							seedC;

out vec4								fragColor;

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

float lumaOf(vec3 c)
{
	return dot(c, vec3(.3, .59, .11));
}

vec3 farAt(vec3 u)
{
	vec2 uv = vec2(atan(u.y, u.x)/6.2831853 + .5, asin(clamp(u.z, -1., 1.))/3.1415926 + .5);
	return textureLod(texFar, uv, 0.).rgb;
}

bool landAt(vec3 u)
{
	return hasWater == 0 || textureLod(texHeight, u, 0.).r >= 0.;
}

void main()
{
	vec3 n = bakeDir();
	vec3 t1 = normalize(cross(abs(n.z) < .9 ? vec3(0., 0., 1.) : vec3(1., 0., 0.), n));
	vec3 t2 = cross(n, t1);
	float h0 = textureLod(texHeight, n, 0.).r;
	bool land0 = hasWater == 0 || h0 >= 0.;
	vec3 c0 = farAt(n);
	vec3 lsum = vec3(0.), ssum = vec3(0.);
	float lw = 0., sw = 0.;
	for(int k=0; k<12; k++)
	{
		float a = float(k)*.5235988;
		float r = farStep*(k < 6 ? 1.1 : 2.2);
		vec3 dir = t1*cos(a) + t2*sin(a);
		vec3 u = normalize(n + dir*r);
		bool l = landAt(u);
		float near1 = landAt(normalize(n + dir*r*.5)) == l ? 1. : .3;
		if(l)
		{
			lsum += farAt(u)*near1;
			lw += near1;
		}
		else
		{
			ssum += farAt(u)*near1;
			sw += near1;
		}
	}
	vec3 landC = lw > 0. ? lsum/lw : c0;
	vec3 seaC = sw > 0. ? ssum/sw : c0;
	vec3 col;
	if(land0)
		col = mix(c0, landC, lw > 0. ? .65 : 0.);
	else
	{
		float depth = -h0*8.;
		float k2 = exp(-depth/.9);
		float k1 = exp(-depth/.18);
		col = mix(c0, seaC, sw > 0. ? .65 : 0.)*mix(.95, 1.1, k2);
		col = mix(col, mix(seaC*1.25, landC, .3), k1*.35);
	}
	float flag = land0 ? 0. : 1.;
	if(iceWorld != 0)
	{
		float ridgeN = 1. - abs(srfFbm(n*38. + seedC*2.)*2. - 1.);
		float crackN = 1. - abs(srfNoise(n*150. + seedC*3.)*2. - 1.);
		float crack = pow(crackN, 22.)*smoothstep(.4, .6, srfFbm(n*12. + seedC));
		float sheetN = srfFbm(n*9. + seedC*5.);
		col *= (.94 + .12*smoothstep(.35, .7, sheetN))*(1. + pow(ridgeN, 7.)*.12)*(1. - crack*.35);
		col = clamp(col, 0., 1.);
		flag = !land0 || lumaOf(col) > .6 ? .7 : 0.;
	}
	if(craterOn != 0)
	{
		float mare = mareAt(n, seedC);
		vec3 g;
		vec3 cr = craterField(n, mare, 0, 4, seedC, 2./size, g);
		col *= mix(1., .58, mare)*cr.y*(1. + cr.z)*(1. + crRays(n, seedC)*.5);
		col = clamp(col*(.92 + .16*srfFbm(n*140. + seedC))*1.05, 0., 1.);
	}
	fragColor = vec4(clamp(col, 0., 1.), flag);
}
