// Copyright (c) 2026 OpenShores

uniform vec3							terPalette[5];
uniform vec3							terMean[5];
uniform vec4							terLook;
uniform vec4							terLook2;
uniform float							terMineral;
uniform vec4							terSea;
uniform vec3							terSeaShallow;
uniform vec3							terSeaDeep;
uniform float							terDry;

float									terVeg = -1.;

float									terW[5];
float									terLand = 0.;
float									landRockF = 0.;
vec3									landRockC = vec3(0.);

struct TerUV
{
	vec2								uv;
	vec2								dx;
	vec2								dy;
};

float terLuma(vec3 c)
{
	return dot(c, vec3(.299, .587, .114));
}

float terHash(vec2 p)
{
	vec3 p3 = fract(vec3(p.xyx)*.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y)*p3.z);
}

float terNoise(vec2 p)
{
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f*f*(3. - 2.*f);
	return mix(mix(terHash(i), terHash(i + vec2(1., 0.)), f.x),
			mix(terHash(i + vec2(0., 1.)), terHash(i + vec2(1., 1.)), f.x), f.y);
}

vec4 terGrassAt(sampler2D tex, vec2 uv, vec2 dx, vec2 dy, float i)
{
	float r = fract(sin(i*12.9898)*43758.5453)*6.2831853;
	mat2 m = mat2(cos(r), sin(r), -sin(r), cos(r));
	return textureGrad(tex, m*uv + sin(vec2(3., 7.)*i), m*dx, m*dy);
}

vec4 terGrass(sampler2D tex, vec2 uv, float salt)
{
	if(terLook.w <= 0.)
		return texture(tex, uv);
	float blur = salt < 1.5 ? 24. : salt < 2.5 ? 4. : 1.;
	vec2 dx = dFdx(uv)*blur, dy = dFdy(uv)*blur;
	float l = terNoise(uv*(salt < 1.5 ? .37 : salt < 2.5 ? .9 : 1.3) + vec2(salt*17.3, salt*5.1))*6.;
	float i = floor(l);
	vec4 a = terGrassAt(tex, uv, dx, dy, i + salt*7.);
	vec4 b = terGrassAt(tex, uv, dx, dy, i + 1. + salt*7.);
	return mix(a, b, smoothstep(.25, .75, l - i));
}

vec3 terMineralTint(vec3 c, vec4 tint, vec2 uv)
{
	float a = tint.a*terMineral;
	if(a <= 0. || tint.r + tint.g + tint.b <= 0.)
		return c;
	a *= .55 + .45*terNoise(uv*.37);
	vec3 hue = tint.rgb*(terLuma(c)/max(terLuma(tint.rgb), .05));
	return mix(c, mix(hue, tint.rgb, .35), clamp(a, 0., .45));
}

TerUV terUV(vec2 uv)
{
	TerUV t;
	t.uv = uv;
	t.dx = dFdx(uv);
	t.dy = dFdy(uv);
	return t;
}

vec3 terRecolor(vec3 c, vec3 mean, vec3 target)
{
	if(terLook.x <= 0.)
		return c;
	float ratio = terLuma(c)/max(terLuma(mean), .02);
	ratio = mix(1., ratio, terLook2.w > 0. ? terLook2.w : 1.);
	vec3 shifted = target*ratio;
	shifted = mix(vec3(terLuma(shifted)), shifted, terLook2.z > 0. ? terLook2.z : 1.);
	return mix(c, clamp(shifted, 0., 1.), min(terLook.x, 1.));
}

bool									terVarHave[10];
float									terVarF[10];
vec2									terVarO[20];
vec2									terVarCS[20];
vec3									terFineTop[5];

vec3 terVariantAt(sampler2D tex, vec2 uv, vec2 dx, vec2 dy, vec2 o, vec2 cs, bool turn)
{
	if(!turn)
		return textureGrad(tex, uv + o, dx, dy).rgb;
	mat2 m = mat2(cs.x, cs.y, -cs.y, cs.x);
	return textureGrad(tex, m*uv + o, m*dx, m*dy).rgb;
}

vec3 terSample(sampler2D tex, TerUV t, float div, bool turn, int slot)
{
	vec2 uv = t.uv/div;
	if(terLook.w <= 0.)
		return texture(tex, uv).rgb;
	vec2 dx = t.dx/div, dy = t.dy/div;
	float f;
	vec2 oa, ob, ca = vec2(1., 0.), cb = vec2(1., 0.);
	if(slot >= 0 && terVarHave[slot])
	{
		f = terVarF[slot];
		oa = terVarO[slot*2];
		ob = terVarO[slot*2 + 1];
		ca = terVarCS[slot*2];
		cb = terVarCS[slot*2 + 1];
	}
	else
	{
		float l = terNoise(uv*(div > 100. ? 1.4 : div > 10. ? .9 : .45) + vec2(div*.013, div*.007))*8.;
		float i = floor(l);
		f = l - i;
		oa = sin(vec2(3., 7.)*i);
		ob = sin(vec2(3., 7.)*(i + 1.));
		if(turn)
		{
			float ra = fract(sin(i*12.9898)*43758.5453)*6.2831853;
			float rb = fract(sin((i + 1.)*12.9898)*43758.5453)*6.2831853;
			ca = vec2(cos(ra), sin(ra));
			cb = vec2(cos(rb), sin(rb));
		}
		if(slot >= 0)
		{
			terVarHave[slot] = true;
			terVarF[slot] = f;
			terVarO[slot*2] = oa;
			terVarO[slot*2 + 1] = ob;
			terVarCS[slot*2] = ca;
			terVarCS[slot*2 + 1] = cb;
		}
	}
	vec3 a = terVariantAt(tex, uv, dx, dy, oa, ca, turn);
	vec3 b = terVariantAt(tex, uv, dx, dy, ob, cb, turn);
	return mix(a, b, smoothstep(.2, .8, f - .1*dot(a - b, vec3(1.))));
}

vec3 terScales(sampler2D tex, TerUV t, bool fine, bool turn, int slot, out vec3 fineC)
{
	vec3 c = mix(terSample(tex, t, 30., turn, slot), terSample(tex, t, 900., turn, slot + 1), .5);
	fineC = vec3(0.);
	if(fine)
	{
		fineC = terSample(tex, t, 1., turn, slot + 2);
		c = mix(c, fineC, .5);
	}
	return c;
}

vec3 terTile(sampler2D tex, vec3 mean, TerUV top, TerUV sideE, TerUV sideN, vec3 tw, bool fine, float detailFade, int tile)
{
	vec3 fineSide;
	if(terLook.y <= 0.)
		return terScales(tex, top, fine, true, 0, terFineTop[tile]);
	vec3 c = terScales(tex, top, fine, true, 0, terFineTop[tile])*tw.x;
	if(tw.y > .01)
		c += terScales(tex, sideE, fine, false, 3, fineSide)*tw.y;
	if(tw.z > .01)
		c += terScales(tex, sideN, fine, false, 6, fineSide)*tw.z;
	if(fine && terLook2.x > 0. && detailFade > 0. && terLuma(mean) > 0.)
	{
		float ratio = terLuma(terLook.w > 0. ? terSample(tex, TerUV(top.uv*6.37, top.dx*6.37, top.dy*6.37), 1., true, 9)
				: textureGrad(tex, top.uv*6.37, top.dx*6.37, top.dy*6.37).rgb)/max(terLuma(mean), .02);
		c *= mix(1., ratio, terLook2.x*detailFade*tw.x);
	}
	return c;
}

float terAlpha(vec2 tc)
{
	vec2 a = tc/30., b = tc/900.;
	float s = 0.;
	if(terW[0] > 0.)
		s += terW[0]*(texture(texTerrain[0], a).a + texture(texTerrain[0], b).a);
	if(terW[1] > 0.)
		s += terW[1]*(texture(texTerrain[1], a).a + texture(texTerrain[1], b).a);
	if(terW[2] > 0.)
		s += terW[2]*(texture(texTerrain[2], a).a + texture(texTerrain[2], b).a);
	if(terW[3] > 0.)
		s += terW[3]*(texture(texTerrain[3], a).a + texture(texTerrain[3], b).a);
	if(terW[4] > 0.)
		s += terW[4]*(texture(texTerrain[4], a).a + texture(texTerrain[4], b).a);
	return s*.5;
}

float terHeight(sampler2D tex, vec2 uv, TerUV t)
{
	return terLuma(terSample(tex, TerUV(uv, t.dx, t.dy), 1., true, -1));
}

vec3 terShallows(vec3 c, float alt, vec2 uv)
{
	if(terSea.z <= 0. || alt >= terSea.x)
		return c;
	float depth = (terSea.x - alt)*terSea.y;
	float d = smoothstep(0., 1., sqrt(depth/terSea.w));
	vec3 shallow = mix(c, terSeaShallow*(.6 + .8*terLuma(c)), .55);
	vec3 s = mix(shallow, terSeaDeep, d);
	float foam = (1. - smoothstep(0., 2.5, depth))*smoothstep(.35, .7, terNoise(uv*.9));
	s = mix(s, vec3(.9, .93, .92), foam*.45);
	return mix(c, s, terSea.z);
}

vec3 terrainLook(vec2 tc, float teralt, vec3 P, vec3 N, bool fine, out vec3 shadeN)
{
	for(int i=0; i<10; i++)
		terVarHave[i] = false;
	float rockH = 0.;
	bool rockHave = false;
	vec3 up = dot(P, P) > 0. ? normalize(P) : vec3(0., 0., 1.);
	vec3 east = vec3(-up.y, up.x, 0.);
	east = dot(east, east) > 1e-8 ? normalize(east) : vec3(1., 0., 0.);
	vec3 north = cross(up, east);
	shadeN = N;

	vec2 topUV = terLook.y > 0. ? vec2(tc.x, tc.y*.5) : tc;
	float vert = length(P)*terLook.y;
	TerUV top = terUV(topUV);
	TerUV sideE = terUV(vec2(topUV.y, vert));
	TerUV sideN = terUV(vec2(topUV.x, vert));
	vec3 tw = pow(abs(vec3(dot(N, up), dot(N, east), dot(N, north))), vec3(4.));
	tw /= max(tw.x + tw.y + tw.z, 1e-5);

	float w[5];
	for(int i=0; i<5; i++)
		w[i] = 0.;
	for(int k=-2; k<=2; k++)
	{
		float a = clamp(teralt + float(k)*terLook.w, 0., 1023./1024.);
		int idx = min(int(round(texture(texLookup, vec2(a, 0.)).r*5.)), 4);
		w[idx] += (3. - abs(float(k)))/9.;
	}
	if(terDry > 0. && terVeg >= 0. && teralt > terSea.x)
	{
		float dry = (1. - smoothstep(.05, .25, terVeg))*terDry;
		for(int i=0; i<4; i++)
		{
			w[4] += w[i]*dry;
			w[i] *= 1. - dry;
		}
	}
	if(terLook.y > 0.)
	{
		float rock = smoothstep(.22, .45, 1. - dot(N, up))*terLook.z;
		if(terLand > 0.)
		{
			float sl = 1. - dot(N, up);
			float hh = terLuma(texture(texTerrain[0], topUV/30.).rgb)/max(terLuma(terMean[0]), .05);
			rockH = hh;
			rockHave = true;
			float nn = terNoise(topUV*.21)*.6 + terNoise(topUV*.047)*.4;
			float broken = smoothstep(0., .05, (sl - .17)*2.2 + (hh - 1.)*.24 + (nn - .5)*.24)*max(terLook.z, .85);
			rock = mix(rock, broken, terLand);
			int dom = 1;
			for(int i=2; i<5; i++)
				if(w[i] > w[dom])
					dom = i;
			landRockC = terPalette[dom];
			landRockF = rock;
		}
		for(int i=0; i<5; i++)
			w[i] *= 1. - rock;
		w[0] += rock;
	}

	if(terLand > 0. && terLook.y > 0.)
	{
		float h[5];
		h[0] = w[0] > .01
				? (rockHave ? rockH : terLuma(texture(texTerrain[0], topUV/30.).rgb)/max(terLuma(terMean[0]), .05))
				: 0.;
		h[1] = w[1] > .01 ? terLuma(texture(texTerrain[1], topUV/30.).rgb)/max(terLuma(terMean[1]), .05) : 0.;
		h[2] = w[2] > .01 ? terLuma(texture(texTerrain[2], topUV/30.).rgb)/max(terLuma(terMean[2]), .05) : 0.;
		h[3] = w[3] > .01 ? terLuma(texture(texTerrain[3], topUV/30.).rgb)/max(terLuma(terMean[3]), .05) : 0.;
		h[4] = w[4] > .01 ? terLuma(texture(texTerrain[4], topUV/30.).rgb)/max(terLuma(terMean[4]), .05) : 0.;
		float peak = 0., sum = 0.;
		for(int i=0; i<5; i++)
			if(w[i] > .01)
				peak = max(peak, w[i] + h[i]*.35);
		for(int i=0; i<5; i++)
		{
			w[i] = w[i] > .01 ? mix(w[i], max(w[i] + h[i]*.35 - peak + .22, 0.), terLand) : 0.;
			sum += w[i];
		}
		for(int i=0; i<5; i++)
			w[i] /= max(sum, 1e-4);
	}
	vec2 fw = fwidth(tc);
	float detailFade = fine ? 1. - smoothstep(.15, .6, max(fw.x, fw.y)) : 0.;

	vec3 c = vec3(0.);
	float total = 0.;
	if(w[0] > .01)
	{
		c += terRecolor(terTile(texTerrain[0], terMean[0], top, sideE, sideN, tw, fine, detailFade, 0), terMean[0],
				mix(terPalette[0], mix(terPalette[0], landRockC*.82, .9), landRockF))*w[0];
		total += w[0];
	}
	if(w[1] > .01)
	{
		c += terRecolor(terTile(texTerrain[1], terMean[1], top, sideE, sideN, tw, fine, detailFade, 1), terMean[1],
				terPalette[1])*w[1];
		total += w[1];
	}
	if(w[2] > .01)
	{
		c += terRecolor(terTile(texTerrain[2], terMean[2], top, sideE, sideN, tw, fine, detailFade, 2), terMean[2],
				terPalette[2])*w[2];
		total += w[2];
	}
	if(w[3] > .01)
	{
		c += terRecolor(terTile(texTerrain[3], terMean[3], top, sideE, sideN, tw, fine, detailFade, 3), terMean[3],
				terPalette[3])*w[3];
		total += w[3];
	}
	if(w[4] > .01)
	{
		c += terRecolor(terTile(texTerrain[4], terMean[4], top, sideE, sideN, tw, fine, detailFade, 4), terMean[4],
				terPalette[4])*w[4];
		total += w[4];
	}
	c /= max(total, 1e-4);
	for(int i=0; i<5; i++)
		terW[i] = w[i] > .01 ? w[i]/max(total, 1e-4) : 0.;
	if(terLook.w > 0.)
		c *= mix(.86, 1.14, terNoise(topUV*.0023));

	if(fine && terLook.y > 0. && terLook2.y > 0. && detailFade > 0.)
	{
		int dom = 0;
		for(int i=1; i<5; i++)
			if(w[i] > w[dom])
				dom = i;
		vec2 e = vec2(1./256., 0.);
		vec3 h;
		if(dom == 0)
			h = vec3(w[0] > .01 ? terLuma(terFineTop[0]) : terHeight(texTerrain[0], topUV, top),
					terHeight(texTerrain[0], topUV + e.xy, top), terHeight(texTerrain[0], topUV + e.yx, top));
		else if(dom == 1)
			h = vec3(w[1] > .01 ? terLuma(terFineTop[1]) : terHeight(texTerrain[1], topUV, top),
					terHeight(texTerrain[1], topUV + e.xy, top), terHeight(texTerrain[1], topUV + e.yx, top));
		else if(dom == 2)
			h = vec3(w[2] > .01 ? terLuma(terFineTop[2]) : terHeight(texTerrain[2], topUV, top),
					terHeight(texTerrain[2], topUV + e.xy, top), terHeight(texTerrain[2], topUV + e.yx, top));
		else if(dom == 3)
			h = vec3(w[3] > .01 ? terLuma(terFineTop[3]) : terHeight(texTerrain[3], topUV, top),
					terHeight(texTerrain[3], topUV + e.xy, top), terHeight(texTerrain[3], topUV + e.yx, top));
		else
			h = vec3(w[4] > .01 ? terLuma(terFineTop[4]) : terHeight(texTerrain[4], topUV, top),
					terHeight(texTerrain[4], topUV + e.xy, top), terHeight(texTerrain[4], topUV + e.yx, top));
		vec2 slope = vec2(h.y - h.x, h.z - h.x)*terLook2.y*terLook.y/e.x*detailFade;
		shadeN = normalize(N - (east*slope.x + north*slope.y)*max(dot(N, up), 0.));
	}
	return c;
}
