// Copyright (c) 2026 OpenShores

uniform vec4							hullState;

const float							patDeckHeight = 8.;
const vec3							patGrime = vec3(.13, .11, .09);
const vec3							patRustDark = vec3(.22, .09, .04);
const vec3							patRustLight = vec3(.5, .25, .09);
const vec3							patBurntMetal = vec3(.3, .2, .15);
const vec3							patSoot = vec3(.02, .018, .016);

flat in vec4							vertPaintB;
flat in vec4							vertPaintC;
flat in vec4							vertTrim;
flat in vec4							vertPatParm;
flat in vec4							vertPatParm2;
flat in vec3							vertPatParm3;
in vec3									vertPatE;
in vec3									vertPatN;

float patQ(float t)
{
	return abs(fract(t - .25) - .5);
}

float patStripe(float t, float soft)
{
	float w = clamp(max(fwidth(t), soft*.2), .0001, .25);
	return 1. - smoothstep(.25 - w, .25 + w, patQ(t));
}

float patSign(float t, float soft)
{
	return 1. - 2.*patStripe(t, soft);
}

float patEdge(float t)
{
	float w = clamp(fwidth(t), .0001, .1);
	return 1. - smoothstep(.03, .03 + w, abs(patQ(t) - .25));
}

float patSeam(float t)
{
	float f = fwidth(t);
	float w = clamp(f, .0001, .2);
	return step(.00002, f)*smoothstep(.5 - .012 - w, .5 - .012, abs(fract(t) - .5));
}

float patBand(float v, float low, float high, float w)
{
	return smoothstep(low - w, low + w, v)*(1. - smoothstep(high - w, high + w, v));
}

float patHash(vec3 c)
{
	ivec3 i = ivec3(floor(c)) + 1048576;
	uint n = uint(i.x)*1597334673u ^ uint(i.y)*3812015801u ^ uint(i.z)*2798796415u;
	n = (n ^ (n >> 15u))*2246822519u;
	n ^= n >> 13u;
	return float(n & 16777215u)/16777215.;
}

float patNoise(vec3 q)
{
	vec3 i = floor(q);
	vec3 f = fract(q);
	f = f*f*(3. - 2.*f);
	return mix(mix(mix(patHash(i), patHash(i + vec3(1., 0., 0.)), f.x),
			mix(patHash(i + vec3(0., 1., 0.)), patHash(i + vec3(1., 1., 0.)), f.x), f.y),
		mix(mix(patHash(i + vec3(0., 0., 1.)), patHash(i + vec3(1., 0., 1.)), f.x),
		mix(patHash(i + vec3(0., 1., 1.)), patHash(i + vec3(1., 1., 1.)), f.x), f.y), f.z);
}

float patFbm(vec3 p)
{
	float sum = 0.;
	float amp = .5;
	for(int k = 0; k < 4; k++)
	{
		sum += amp*patNoise(p);
		p = p*2.03 + 11.7;
		amp *= .5;
	}
	return sum/.9375;
}

vec4 patternPaint(vec4 first)
{
	float id = vertPaintB.a;
	float flags = vertPaintC.a;
	if(id < .5 && vertTrim.a <= 0. && flags < .5)
		return first;

	bool third = mod(floor(flags*.5), 2.) > .5;
	vec3 q = vertCloakP.xyz;
	float s = max(vertPatParm.x, .25);
	float soft = vertPatParm2.y;
	float ca = cos(vertPatParm2.x);
	float sa = sin(vertPatParm2.x);
	vec2 r = vec2(q.x*ca + q.y*sa, q.y*ca - q.x*sa);
	float zr = clamp(q.z - vertPatParm.y, 0., patDeckHeight);
	float zw = max(fwidth(zr), .0001);
	float zs = min(zr, 7.99) + .02;
	float m = 0.;
	float a = 0.;
	bool blended = false;
	vec3 rgb = first.rgb;
	if(id < .5)
		m = 0.;
	else if(id < 1.5)
	{
		float w = max(zw, soft*2.);
		m = smoothstep(s - w, s + w, zr);
		a = 1. - smoothstep(.12, .12 + zw, abs(zr - s));
	}
	else if(id < 2.5)
	{
		m = patStripe(zs/s, soft);
		a = patEdge(zs/s);
	}
	else if(id < 3.5)
	{
		m = patStripe(r.x/s + .25, soft);
		a = patEdge(r.x/s + .25);
	}
	else if(id < 4.5)
	{
		m = patStripe(r.y/s + .25, soft);
		a = patEdge(r.y/s + .25);
	}
	else if(id < 5.5)
		m = .5 - .5*patSign(r.x/(2.*s) + .25, soft)*patSign(r.y/(2.*s) + .25, soft)*patSign(zs/(2.*s), soft);
	else if(id < 6.5)
		m = .5 - .5*patSign(r.x/s + .25, soft)*patSign(r.y/s + .25, soft);
	else if(id < 7.5)
	{
		m = patStripe((r.x + r.y + q.z)/s, soft);
		a = patEdge((r.x + r.y + q.z)/s);
	}
	else if(id < 8.5)
	{
		vec3 c = vec3(r, q.z)*(1.6/s);
		float n = .7*patNoise(c) + .3*patNoise(c*2.3 + 17.);
		float nw = clamp(max(fwidth(n), soft*.3), .01, .5);
		m = smoothstep(.5 - nw, .5 + nw, n);
		a = smoothstep(.66 - nw, .66 + nw, n);
	}
	else if(id < 9.5)
	{
		float t = (r.y + abs(r.x))/s;
		m = patStripe(t, soft);
		a = patEdge(t);
	}
	else if(id < 10.5)
	{
		float d = abs(r.x);
		float w = max(fwidth(d), soft*s*.25) + .0001;
		m = 1. - smoothstep(s*.5 - w, s*.5 + w, d);
		a = patBand(d, s*.6, s*.72, w);
	}
	else if(id < 11.5)
		m = max(max(patSeam(r.x/s), patSeam(r.y/s)), patSeam(zs/s));
	else if(id < 12.5)
	{
		vec3 c = vec3(r, q.z)*(2./s);
		float n = .6*patHash(floor(c*.5)) + .4*patHash(floor(c) + 7.);
		m = step(.5, n);
		a = step(.74, n);
	}
	else if(id < 13.5)
	{
		float g = clamp((q.z - vertPatParm3.x)/max(vertPatParm3.y - vertPatParm3.x, .01), 0., 1.);
		m = g;
		if(third)
		{
			rgb = g < .5 ? mix(first.rgb, vertPaintC.rgb, g*2.) : mix(vertPaintC.rgb, vertPaintB.rgb, g*2. - 1.);
			blended = true;
		}
	}
	else
	{
		float line = vertPatParm3.x + s;
		float w = max(fwidth(q.z), soft*2.) + .0001;
		m = 1. - smoothstep(line - w, line + w, q.z);
		a = patBand(q.z, line, line + .5, w);
	}
	if(!blended)
	{
		rgb = mix(first.rgb, vertPaintB.rgb, m);
		if(third)
			rgb = mix(rgb, vertPaintC.rgb, a);
	}

	vec4 result = vec4(rgb, first.a);
	if(vertTrim.a > 0.)
	{
		float lo = vertPatParm.z <= .01 ? 1. : smoothstep(vertPatParm.z - zw, vertPatParm.z + zw, zr);
		float hi = vertPatParm.w >= 7.99 ? 1. : 1. - smoothstep(vertPatParm.w - zw, vertPatParm.w + zw, zr);
		float t = lo*hi;
		result = vec4(mix(result.rgb, vertTrim.rgb, result.a > 0. ? t : step(.0001, t)), mix(result.a, vertTrim.a, t));
	}

	float wear = vertPatParm2.z;
	if(wear > 0.)
	{
		float seam = clamp(max(1. - zr/1.2, (zr - 6.8)/1.2), 0., 1.);
		vec3 warped = q + 1.5*vec3(patNoise(q*.31 + 3.), patNoise(q*.31 + 19.), patNoise(q*.31 + 41.));
		float c = .55*patFbm(warped*.22) + .45*patFbm(q*1.7 + 5.) + .28*seam*seam;
		float th = 1.02 - wear*.55;
		float cw = max(fwidth(c), .012);
		float chip = smoothstep(th, th + cw, c);
		float rim = smoothstep(th - .05, th, c)*(1. - chip);
		float scratch = wear*smoothstep(.86 - .08*wear, .89 - .08*wear, patNoise(vec3(q.x*.22, q.y*.22, q.z*26.)))
				*smoothstep(.55, .7, patNoise(q*.35 + 7.));
		result.rgb *= 1. - .45*rim;
		result.a *= (1. - chip)*(1. - .6*scratch);
	}
	float weather = vertPatParm2.w;
	if(weather > 0.)
		result.a *= 1. - .3*weather*patFbm(q*.23 + 31.);
	return result;
}

vec3 patternSurface(vec3 rgb)
{
	bool hull = mod(vertPaintC.a, 2.) > .5;
	if(!hull && hullState.x <= 0.)
		return rgb;
	vec3 q = vertCloakP.xyz;
	float finish = vertPatParm3.z;
	if(hull && (finish < .5 || finish > 1.5))
	{
		vec3 n = normalize(vertPatN);
		vec3 v = normalize(vertPatE);
		float facing = abs(dot(n, v));
		float graze = pow(1. - facing, 4.);
		float lum = dot(rgb, vec3(.3, .59, .11));
		float brush = 0.;
		if(finish > 4.5)
		{
			brush = .6*patNoise(vec3(q.x*.7, q.y*.7, q.z*70.)) + .4*patNoise(vec3(q.x*2.1, q.y*2.1, q.z*190.)) - .5;
			n = normalize(n + vec3(0., brush*.5, 0.));
		}
		float h = reflect(v, n).y;
		vec3 sky = mix(vec3(.92, .95, 1.), vec3(.3, .46, .78), smoothstep(0., .7, h));
		vec3 ground = mix(vec3(.5, .46, .42), vec3(.07, .07, .08), smoothstep(0., -.45, h));
		vec3 room = mix(ground, sky, smoothstep(-.06, .06, h));
		room += vec3(1., .97, .9)*(1. - smoothstep(.0, .06, abs(h - .32)))*.6;
		if(finish < .5)
			rgb = mix(rgb, mix(room, vec3(.5), .65), .05 + .2*graze);
		else if(finish < 2.5)
		{
			rgb = mix(vec3(lum), rgb, 1.15)*.92;
			rgb = mix(rgb, room, .1 + .55*graze);
		}
		else if(finish < 3.5)
		{
			rgb = mix(rgb, vec3(lum), .12)*(.95 + .1*patNoise(q*24.)) + .025;
			rgb = mix(rgb, vec3(.8), .06*graze);
		}
		else if(finish < 4.5)
		{
			rgb *= mix(.72, 1.18, facing);
			rgb = mix(rgb, room, .12 + .45*graze);
			vec3 cell = floor(q*42.);
			float flake = step(.965, patHash(cell))*pow(max(0., 1. - 2.*abs(patHash(cell + 9.) - fract(h*3. + facing*5.))), 6.);
			rgb += flake*(.35 + .5*lum);
		}
		else
		{
			rgb = rgb*(.9 + .35*brush) + .02;
			rgb = mix(rgb, room, .14 + .4*graze);
		}
	}
	float weather = vertPatParm2.w;
	if(weather > 0.)
	{
		float zr = clamp(q.z - vertPatParm.y, 0., patDeckHeight);
		float top = patDeckHeight - zr;
		float deck = vertPatParm.y*.37;
		float column = .65*patNoise(vec3(q.x*5.5, q.y*5.5, deck)) + .35*patNoise(vec3(q.x*13., q.y*13., deck + 3.));
		float reach = .6 + 7.*pow(patNoise(vec3(q.x*1.4, q.y*1.4, deck + 7.)), 1.6);
		float drip = smoothstep(.5, .8, column)*smoothstep(0., .5, top)*(1. - smoothstep(reach*.25, reach, top));
		float foot = smoothstep(1.4, 0., zr);
		float grime = clamp(.5*drip + .45*foot*patFbm(q*.8 + 2.) + .35*patFbm(q*.4 + 3.), 0., 1.);
		rgb = mix(rgb, patGrime, .75*weather*grime);
		float lum = dot(rgb, vec3(.3, .59, .11));
		rgb = mix(rgb, vec3(lum*1.05), .3*weather*patFbm(q*.15 + 31.));
		float keel = 1. - smoothstep(vertPatParm3.x, vertPatParm3.x + 6., q.z);
		float bloom = smoothstep(.56, .7, patFbm(q*.6 + 5.) + .22*keel);
		float tail = smoothstep(.6, .74, patFbm(vec3(q.x*1.1, q.y*1.1, q.z*.18) + 9.) + .22*keel);
		vec3 rust = mix(patRustDark, patRustLight, patFbm(q*1.3 + 21.));
		rgb = mix(rgb, rust, weather*(.15 + .85*keel)*max(bloom, .6*tail));
	}
	if(hullState.x > 0.)
	{
		float d = hullState.x;
		vec3 p = q*.19 + hullState.w*.137;
		float ragged = .09*(patFbm(q*.9 + 13.) - .5);
		float large = .7*patNoise(p) + .3*patNoise(p*2.1 + 9.) - max(.83 - .42*d, .64);
		float small = .6*(.7*patNoise(p*2.6 + 23.) + .3*patNoise(p*5.3 + 4.) - max(1.02 - .42*d, .68));
		float field = max(large, small) + ragged;
		rgb *= 1. - .35*d*patFbm(q*.3 + 17.);
		float soot = smoothstep(-.17, .03, field);
		float core = smoothstep(.05, .07, field);
		float ring = smoothstep(.0, .025, field)*(1. - core);
		vec3 pc = q*.8 + 4.;
		vec3 pi = floor(pc);
		vec3 pj = .3 + .4*vec3(patHash(pi), patHash(pi + 13.), patHash(pi + 29.));
		float pr = .08 + .2*patHash(pi + 41.);
		float pd = length(pc - pi - pj);
		float pk = step(.62, patHash(pi + 57.))*soot;
		float pits = pk*(1. - smoothstep(pr*.75, pr, pd));
		rgb *= 1. - .45*pk*(1. - smoothstep(pr, pr*2.2, pd));
		rgb = mix(rgb, rgb*.2 + patSoot, .9*soot*soot);
		rgb = mix(rgb, patBurntMetal*(.5 + patFbm(q*2.2)), .8*ring);
		rgb = mix(rgb, vec3(.015) + .07*patFbm(q*5.), max(core, pits));
	}
	return rgb;
}
