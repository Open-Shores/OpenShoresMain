// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texProfile;
uniform float							seed;
uniform int								ringKind;
uniform vec2							gaps;
uniform vec4							thinGaps;
uniform int								ringColor;
uniform int								cassiniOn;
uniform float							ringTau;
uniform float							bakeW;

in vec2									vertUV;

out vec4								fragColor;
out vec4								fragTrans;

uniform vec4							ringZone;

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

float rHash(float i)
{
	uint n = uint(int(i) + 1048576)*747796405u + 2891336453u;
	n = ((n >> ((n >> 28u) + 4u)) ^ n)*277803737u;
	n = (n >> 22u) ^ n;
	return float(n)*(1./4294967295.);
}

float rNoise(float x)
{
	float i = floor(x), f = fract(x);
	f = f*f*(3. - 2.*f);
	return mix(rHash(i), rHash(i + 1.), f);
}

float aaFade(float fw, float freq)
{
	return 1. - smoothstep(.25, .6, fw*freq);
}

float hardGap(float x, float c, float sigma, float hw, float depth, float fw, inout float dens, float waveSide)
{
	float d = abs(x - c);
	float reach = sigma*2.4;
	if(d > reach*4.)
		return 1.;
	float side = sign(x - c);
	if(d < reach)
		dens = textureLod(texProfile, vec2(c + side*reach, .5), 0.).a;
	float edgeW = max(fw*.75, hw*.02);
	float open = smoothstep(hw - edgeW, hw + edgeW, d);
	float wave = 1.;
	if(side == waveSide)
	{
		float o = max(d - hw, 0.);
		float L = hw*5.;
		float k0 = 60./L;
		float freq = k0*2.*o/L/6.2831853 + 1./L;
		float ph = k0*o*o/L;
		wave = 1. + .38*sin(ph)*exp(-o/L)*aaFade(fw, freq);
	}
	return mix(1. - depth, 1., open)*wave;
}

void main()
{
	float x = vertUV.x;
	float fw = 1./bakeW;
	vec4 profile = textureLod(texProfile, vec2(x, .5), 0.);
	float density = profile.a;
	float tone = 0.;
	bool zoned = ringColor != 0 && ringKind != 2;
	bool rich = ringZone.w > 0. && zoned;
	float zC = 0., zA = 0., band = 0., zK = 1.;
	if(zoned)
		zK = hdRingZoneK(x, zC, zA, band);
	float zB = zoned ? (1. - zC)*(1. - zA) : 0.;
	float g = 1.;
	g *= hardGap(x, gaps.x, .009, .0105, .96, fw, density, 1.);
	g *= hardGap(x, gaps.y, .0045, .0042, .97, fw, density, -1.);
	for(int k=0; k<4; k++)
		g *= hardGap(x, thinGaps[k], .0016, .0011, .93, fw, density, k == 1 || k == 3 ? 1. : -1.);
	density *= g;
	float gapK = clamp(1. - g, 0., 1.);
	float sum = 0.;
	float freq = 48.;
	float amp = .5;
	for(int i=0; i<8; i++)
	{
		float show = aaFade(fw, freq);
		float n = rNoise(x*freq + seed*(37. + float(i)*11.));
		float ridge = 1. - abs(2.*n - 1.);
		float v = mix(n, ridge*ridge, .45) - mix(.5, .4667, .45);
		sum += v*amp*show;
		if(i < 4)
			tone += (n - .5)*amp*show*.7;
		freq *= 2.25;
		amp *= i < 2 ? .9 : .8;
	}
	float grooveK = 1.9;
	if(rich)
		grooveK = mix(1.15, .75, zA)*mix(1., .6, zC);
	density *= clamp(1. + sum*grooveK, .04, 2.4);
	float albVar = 1. + (rNoise(x*650. + seed*91.) - .5)*.34 + (rNoise(x*140. + seed*13.) - .5)*.3;
	float dust = smoothstep(.35, .8, rNoise(x*55. + seed*7.))*.6*(1. - .85*zB) + (1. - smoothstep(.05, .35, density))*.4;

	vec3 zoneTint = vec3(1.);
	float divK = 0., divTau = 0., bm = 0.;
	if(zoned)
	{
		density *= zK;
		vec3 warm = ringKind == 1 ? vec3(1.1, .97, .82) : vec3(1.12, .96, .78);
		if(ringZone.w > 0.)
		{
			float sh = 0., cw = 0.;
			float fq = 29.;
			for(int i=0; i<3; i++)
			{
				float show = aaFade(fw, fq*2.);
				float u = x*fq + seed*(13. + float(i)*7.);
				float iu = floor(u), fu = fract(u);
				float w = clamp(fw*fq*3.5, .03, .6);
				float h0 = rHash(iu + float(i)*977.), h1 = rHash(iu + 1. + float(i)*977.);
				float v = mix(h0, h1, smoothstep(1. - w, 1., fu));
				sh += (v - .5)*show*(i == 0 ? .7 : i == 1 ? .5 : .35);
				float q0 = rHash(iu + float(i)*577. + 51.), q1 = rHash(iu + 1. + float(i)*577. + 51.);
				cw += (mix(q0, q1, smoothstep(1. - w, 1., fu)) - .5)*show*(i == 0 ? .5 : .35);
				fq *= 2.9;
			}
			density *= clamp(1. + sh*mix(1.6, 1., zB), .15, 2.2);
			float hw = .02;
			float dg = abs(x - gaps.x);
			float div = 1. - smoothstep(hw - fw - .001, hw + fw + .001, dg);
			if(cassiniOn != 0)
			{
				float u = (x - gaps.x + hw)/(2.*hw);
				float lw = max(.035, fw/(2.*hw)*1.5);
				float rl = 0.;
				for(int k=0; k<4; k++)
				{
					float c = .14 + .24*float(k) + (rHash(float(k) + seed*31.) - .5)*.1;
					float d = (u - c)/lw;
					rl += exp(-d*d)*(.5 + .5*rHash(float(k) + seed*57.));
				}
				density = mix(density, density*(.025 + .16*rl), div);
				divTau = (.03 + .1*rl)*div;
			}
			else
				density = mix(density, density*(.03 + .05*smoothstep(.3, .7, rNoise(x*900. + seed*3.))), div);
			vec3 cool = vec3(.92, .97, 1.07), hot = vec3(1.09, .98, .86);
			vec3 bTan = ringKind == 1 ? vec3(1.17, .95, .8) : vec3(1.2, .94, .75);
			zoneTint = mix(vec3(1.), bTan, zB*(.6 + .4*band) + zA*.45)*mix(vec3(1.), vec3(.86, .8, .74)*.8, zC)*(.84 + .32*band);
			zoneTint *= mix(cool, hot, clamp(.5 + cw*1.8, 0., 1.));
			zoneTint = mix(zoneTint, cassiniOn != 0 ? vec3(.64, .66, .7) : vec3(.7, .76, .86), div);
			divK = div;
			float bx = (x - gaps.x*.44)/max(gaps.x*.56, 1e-3);
			bm = zB*smoothstep(.15, .35, bx)*(1. - smoothstep(.65, .9, bx));
		}
		else
			zoneTint = mix(vec3(1.), warm, zB*(.5 + .5*band) + zA*.35)*mix(vec3(1.), vec3(.78, .8, .84), zC)*(.88 + .24*band);
	}

	vec3 base = ringKind == 1 ? vec3(.82, .88, .96) : ringKind == 2 ? vec3(.56, .34, .21) : vec3(.46, .41, .36);
	base *= profile.rgb*2.*(1. + tone*.8);
	base = pow(clamp(base*albVar, 0., 1.), vec3(2.2));
	float bl = dot(base, vec3(.2126, .7152, .0722));
	base = cassiniOn != 0 ? mix(base, bl*vec3(1.12, .99, .86), dust*.35*(1. - max(divK, gapK))) : mix(base, bl*vec3(1.3, .97,
			.7), dust*.5);
	if(cassiniOn != 0)
	{
		float sparse = max(max(divK, gapK), (1. - smoothstep(.08, .4, density))*.8);
		base = mix(base, dot(base, vec3(.2126, .7152, .0722))*vec3(.8, .83, .88), sparse);
		dust *= 1. - gapK;
	}
	dust *= 1. - divK;
	float tau = ringTau*pow(max(density, 0.), 2.3);
	tau = max(tau, ringTau*max(divTau, cassiniOn != 0 ? .03*gapK : 0.));
	vec3 zt = pow(zoneTint, vec3(2.2));
	if(cassiniOn != 0)
	{
		float zl = dot(zt, vec3(.2126, .7152, .0722));
		zt = mix(vec3(zl), zt, .5 + .3*smoothstep(.2, .7, density));
	}
	vec3 omega = min(min(base*1.7, vec3(.92))*zt, vec3(.95));
	fragColor = vec4(omega, tau);
	fragTrans = vec4(dust, bm, density, max(divK, gapK));
}
