// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

uniform mat4							p;
uniform mat4							mv;
uniform sampler2D						tex;
uniform sampler2D						texBump;
uniform sampler2D						texDepth;
uniform sampler2D						texScene;
uniform sampler2D						texWx;
uniform vec4							viewRect;
uniform vec2							depthP;
uniform vec2							texOffset;
uniform vec4							seaTint;
uniform vec3							eyeLocal;
uniform vec3							sunPos[3];
uniform vec3							sunCol[3];
uniform float							sunAtten[3];
uniform int								lightCount;
uniform vec3							lightPos[8];
uniform vec3							lightCol[8];
uniform vec2							lightK[8];
uniform float							ambient;
uniform float							skyLevel;
uniform vec3							airColor;
uniform float							fogDensity;
uniform vec3							fogColor;
uniform float							waveTime;
uniform vec3							waveOrigin;
uniform vec3							waveDir[5];
uniform float							waveAmp[5];
uniform vec3							flowOffset;
uniform float							windLevel;
uniform int								ssrSteps;
uniform float							ringR;
uniform vec2							sunSquare[3];
uniform vec3							sunX[3];
uniform vec3							sunY[3];
uniform float							waveG;
uniform float							rainLevel;
uniform float							cloudRadius;
uniform vec2							offWx;
uniform vec2							minWx;
uniform vec2							maxWx;

in vec3									vertPos;
in vec3									vertView;
in vec2									vertTex;

out vec4								fragColor;

const float								TWO_PI = 6.2831853;

#ifdef SHADOW_MAPS
#define SHADOW_MAP_CASCADES 3
uniform sampler2DArrayShadow			sunShadowMap;
uniform mat4							sunShadowMapMatrixLocal[SHADOW_MAP_CASCADES*2];
uniform vec4							sunShadowMapCascadeLocal[SHADOW_MAP_CASCADES*2];
uniform vec3							sunShadowMapDirLocal;
uniform vec3							sunShadowMapDir2Local;
uniform vec4							sunShadowMapInfoLocal;

float sunShadowMapSample(int k, vec3 P, vec3 N, float slope, out float edge)
{
	vec3 Q = P + N*(sunShadowMapCascadeLocal[k].x*(.5 + 2.*slope));
	vec3 c = (sunShadowMapMatrixLocal[k]*vec4(Q, 1.)).xyz;
	vec3 e = abs(c*2. - 1.);
	edge = max(max(e.x, e.y), e.z);
	if(edge >= 1.)
		return 1.;
	float depth = c.z - sunShadowMapCascadeLocal[k].y;

#ifndef SHADOW_MAP_PCF_FAR
#define SHADOW_MAP_PCF_FAR 0
#endif
	int pcf = (k % SHADOW_MAP_CASCADES) == 0 ? SHADOW_MAP_PCF : SHADOW_MAP_PCF_FAR;
	float lit = 0.;
	for(int j=-pcf; j<=pcf; j++)
		for(int i=-pcf; i<=pcf; i++)
			lit += texture(sunShadowMap, vec4(c.xy + vec2(float(i), float(j))*sunShadowMapInfoLocal.y, float(k), depth));
	return lit/float((2*pcf + 1)*(2*pcf + 1));
}

float sunShadowMapLit(vec3 P, vec3 N, vec3 sunPosition)
{
	int count = int(sunShadowMapInfoLocal.x + .5);
	if(count < 1)
		return 1.;
	vec3 L = normalize(sunPosition - P);
	int first = 0;
	if(dot(L, sunShadowMapDirLocal) < .999)
	{
		count = int(sunShadowMapInfoLocal.z + .5);
		if(count < 1 || dot(L, sunShadowMapDir2Local) < .999)
			return 1.;
		first = SHADOW_MAP_CASCADES;
	}
	float NdotL = dot(N, L);
	if(NdotL <= 0.)
		return 1.;
	float slope = sqrt(max(0., 1. - NdotL*NdotL));

	for(int k=0; k<SHADOW_MAP_CASCADES; k++)
	{
		if(k >= count)
			break;
		float edge;
		float lit = sunShadowMapSample(first + k, P, N, slope, edge);
		if(edge >= 1.)
			continue;
		float blend = smoothstep(.8, 1., edge);
		if(blend <= 0.)
			return lit;
		float next = 1.;
		if(k + 1 < count)
		{
			float nextEdge;
			next = sunShadowMapSample(first + k + 1, P, N, slope, nextEdge);
		}
		return mix(lit, next, blend);
	}
	return 1.;
}
#define SEA_SHADOW(N, sun) sunShadowMapLit(P, N, sun)
#else
#define SEA_SHADOW(N, sun) 1.
#endif

vec3 surfaceUp(vec3 P)
{
	return ringR > 0. ? normalize(vec3(-P.x, 0., ringR - P.z)) : normalize(P);
}

vec3 seaRecolor(vec3 c)
{
	if(seaTint.a <= 0.)
		return c;
	return mix(c, seaTint.rgb*(dot(c, vec3(.299, .587, .114))/.27), seaTint.a);
}

#ValueNoise

float layeredNoise(vec3 q)
{
	return valueNoise(q)*.55 + valueNoise(q*2.03 + 3.1)*.3 + valueNoise(q*4.1 + 7.7)*.15;
}

vec3 planeWeights(vec3 up)
{
	vec3 w = pow(abs(up), vec3(6.));
	return w/(w.x + w.y + w.z);
}

vec4 planeSample(sampler2D s, vec3 q, vec3 w)
{
	return texture(s, q.yz)*w.x + texture(s, q.xz)*w.y + texture(s, q.xy)*w.z;
}

float viewDepth(float d)
{
	return depthP.y/(d*2. - 1. + depthP.x);
}

float sceneDepth(vec2 uv)
{
	return viewDepth(texture(texDepth, uv).r);
}

vec2 screenOf(vec3 v)
{
	vec4 c = p*vec4(v, 1.);
	return c.xy/c.w*.5 + .5;
}

vec3 waveNormal(vec3 P, vec3 up, out float height)
{
	const float lengths[5] = float[5](96., 53., 29., 15., 7.);
	vec3 grad = vec3(0.);
	height = 0.;
	float total = .01;
	for(int i=0; i<5; i++)
	{
		float k = TWO_PI/lengths[i];
		float along = dot(P - waveOrigin, waveDir[i]);
		float phase = along*k - waveTime*sqrt(waveG*k);
		float fade = 1. - smoothstep(.35, 1.4, fwidth(along)*k);
		total += waveAmp[i];
		if(fade <= 0.)
			continue;
		float amp = waveAmp[i]*fade;
		grad += (waveDir[i] - up*dot(waveDir[i], up))*cos(phase)*amp*k;
		height += sin(phase)*amp;
	}
	height /= total;
	vec3 axis = abs(up.z) < .9 ? vec3(0., 0., 1.) : vec3(1., 0., 0.);
	vec3 t = normalize(cross(axis, up));
	vec3 b = cross(up, t);
	vec3 w = planeWeights(up);
	vec2 d1 = planeSample(texBump, P/190. - flowOffset/190., w).rg - .5;
	vec2 d2 = planeSample(texBump, P.yzx*vec3(1., -1., 1.)/61. - flowOffset.yzx*vec3(1., -1., 1.)/44., w).rg - .5;
	float closeUp = 1. - smoothstep(600., 5000., -vertView.z);
	vec2 d3 = planeSample(texBump, P.zxy/17. - flowOffset.zxy/9., w).rg - .5;
	vec2 d = d1*.16 + d2*.1*closeUp + d3*.09*(1. - smoothstep(120., 900., -vertView.z));
	return normalize(up - grad + t*d.x + b*d.y);
}

vec3 seaHorizon()
{
	vec3 h = min(mix(airColor, vec3(1.), .2)*skyLevel, vec3(.9));
	if(fogDensity > 0.)
		h = mix(h, fogColor, .5);
	return h*(1. - .25*rainLevel);
}

vec3 skyAt(vec3 P, vec3 R, vec3 up)
{
	float s = max(dot(R, up), 0.);
	vec3 zenith = airColor*skyLevel;
	vec3 horizon = seaHorizon();
	vec3 sky = mix(horizon, zenith, sqrt(s));
	if(cloudRadius > 0.)
	{
		float b = dot(P, R);
		float c = dot(P, P) - cloudRadius*cloudRadius;
		float h = b*b - c;
		if(h > 0.)
		{
			vec3 q = normalize(P + R*(-b + sqrt(h)));
			float v = (asin(clamp(q.z, -1., 1.)) + 1.5707963)/3.1415926;
			float u = atan(q.y, q.x)/TWO_PI;
			float sp = minWx.x + texture(texWx, vec2(fract(u - offWx.x + 1.), v)).r*(maxWx.x - minWx.x);
			float vp = minWx.y + texture(texWx, vec2(fract(u - offWx.y + 1.), v)).g*(maxWx.y - minWx.y);
			if(sp > 0. && vp > sp)
				sky = mix(sky, vec3(.8)*skyLevel, clamp((vp/sp - 1.)*1.6, 0., .9)*smoothstep(.02, .18, s));
		}
	}
	return sky;
}

float rainRings(vec3 P)
{
	vec3 offset = P - waveOrigin;
	vec2 q = vec2(dot(offset, waveDir[0]), dot(offset, waveDir[3]))/2.5;
	vec2 cell = floor(q);
	float sum = 0.;
	for(int y=-1; y<=1; y++)
		for(int x=-1; x<=1; x++)
		{
			vec2 c = cell + vec2(float(x), float(y));
			float h = hash3(vec3(c, 3.));
			float age = fract(waveTime*(.7 + h*.5) + h*7.);
			float d = length(q - c - .5 - (h - .5)*.6);
			sum += (1. - smoothstep(0., .07, abs(d - age*.9)))*(1. - age);
		}
	return sum;
}

bool reflectScene(vec3 Nv, out vec3 color, out float weight)
{
	color = vec3(0.);
	weight = 0.;
	vec3 Rv = reflect(normalize(vertView), Nv);
	if(Rv.z > .6)
		return false;
	float dist = max(-vertView.z*.012, 1.5);
	float t = dist;
	float last = 0.;
	for(int i=0; i<ssrSteps; i++)
	{
		vec3 q = vertView + Rv*t;
		if(q.z > -1.)
			return false;
		vec2 uv = screenOf(q);
		if(uv.x < 0. || uv.x > 1. || uv.y < 0. || uv.y > 1.)
			return false;
		float gap = -q.z - sceneDepth(uv);
		if(gap > 0.)
		{
			if(gap > (t - last)*2.5 + 4.)
				return false;
			float lo = last, hi = t;
			for(int j=0; j<5; j++)
			{
				float mid = (lo + hi)*.5;
				vec3 m = vertView + Rv*mid;
				if(-m.z - sceneDepth(screenOf(m)) > 0.)
					hi = mid;
				else
					lo = mid;
			}
			uv = screenOf(vertView + Rv*hi);
			vec2 e = min(uv, 1. - uv);
			weight = smoothstep(0., .08, min(e.x, e.y))*(1. - float(i)/float(ssrSteps))*(1. - smoothstep(.1, .6, Rv.z));
			color = texture(texScene, uv).rgb;
			return true;
		}
		last = t;
		t += dist;
		dist *= 1.14;
	}
	return false;
}

void main()
{
	vec3 P = vertPos;
	vec3 up = surfaceUp(P);
	vec3 V = normalize(eyeLocal - P);
	float height;
	vec3 n = waveNormal(P, up, height);
	vec3 Nv = normalize(mat3(mv)*n);

	float zWater = -vertView.z;
	vec2 uv = (gl_FragCoord.xy - viewRect.xy)/viewRect.zw;
	float rayLen = length(vertView)/max(zWater, .001);
	float detail = 1. - smoothstep(900., 3500., zWater);

	vec2 bent = uv + Nv.xy*(.02*clamp(60./zWater, 0., 1.));
	float zScene = sceneDepth(bent);
	if(zScene <= zWater)
	{
		bent = uv;
		zScene = sceneDepth(uv);
	}
	float path = max(zScene - zWater, 0.)*rayLen;
	float upness = max(dot(up, V), .05);
	float depth = path*upness;

	vec3 weights = planeWeights(up);
	vec3 base = mix(planeSample(tex, P/420., weights).rgb, planeSample(tex, P.zxy/1370. + .37, weights).rgb,
			smoothstep(.3, .7, valueNoise(P/900.)))*.5;
	base = seaRecolor(base*(.92 + .16*valueNoise(P/260.)));

	vec3 sunLit = vec3(0.);
	vec3 spec = vec3(0.);
	vec3 glow = vec3(0.);
	float sparkle = smoothstep(.58, .82, valueNoise((P - flowOffset)*.9));
	vec3 R = reflect(-V, n);
	for(int i=0; i<3; i++)
	{
		vec3 toSun = sunPos[i] - P;
		float d = length(toSun);
		vec3 L = toSun/d;
		float over = dot(L, up);
		if(sunAtten[i] <= 0. || over <= 0.)
			continue;
		float open = SEA_SHADOW(up, sunPos[i]);
		if(sunSquare[i].y > 0.)
		{
			vec3 fromSun = P - sunPos[i];
			float ang = atan(dot(fromSun, sunY[i]), dot(fromSun, sunX[i])) - sunSquare[i].x;
			open *= clamp(sin(ang*sunSquare[i].y)*2., 0., 1.);
		}
		if(open <= 0.)
			continue;
		sunLit += sunCol[i]*over*open/(sunAtten[i]*d*d);
		float r = max(dot(R, L), 0.);
		float rise = smoothstep(0., .08, over)*open;
		spec += sunCol[i]*(smoothstep(.9945, .998, r)*1.1 + smoothstep(.93, .965, r)*.6*sparkle + pow(r, 90.)*.07)*rise;
		glow += sunCol[i]*(pow(r, 9.)*.34*rise + pow(max(dot(-V + up*dot(V, up)*2., L), 0.), 6.)*.2*rise);
	}
	sunLit = clamp(sunLit, vec3(0.), vec3(1.));
	vec3 pointLit = vec3(0.);
	for(int i=0; i<lightCount; i++)
	{
		vec3 toLight = lightPos[i] - P;
		float d = length(toLight);
		pointLit += lightCol[i]*max(dot(n, toLight/d), 0.)/(lightK[i].x*d + lightK[i].y*d*d + .001);
	}
	vec3 lit = sunLit + vec3(ambient) + min(pointLit, vec3(1.));
#ifdef EXP_LIGHT
	vec3 expFillW = expGroundA.rgb + expSkySH[0].rgb*.282095 + vec3(expGroundB.w);
	lit = mix(lit, expEncode(sunLit + min(pointLit, vec3(1.)) + expFillW), expGroundA.w);
#endif

	vec3 body = base*lit;
	vec3 tint = clamp(base/max(max(base.r, max(base.g, base.b)), .001), vec3(.05), vec3(1.));
	float murk = (1. - exp(-path/26.))*4.;
	float band = (floor(murk) + smoothstep(.38, .62, fract(murk)))/4.;
	vec3 tone = mix(min(base*2.1 + tint*.06, vec3(1.))*lit, body*.82, band);
	vec3 seen = detail > 0. ? texture(texScene, bent).rgb*mix(vec3(1.), tint, .35) : vec3(0.);
	vec3 refr = mix(body, mix(tone, seen, (1. - band)*(1. - band)*.8), detail);

	float cosV = clamp(dot(n, V), 0., 1.);
	float fresnel = .02 + .98*pow(1. - cosV, 5.);
	fresnel = mix(fresnel, max(fresnel, .62), smoothstep(400., 7000., zWater)*pow(1. - upness, 3.));
	fresnel *= 1. - .3*rainLevel;
	vec3 refl = skyAt(P, normalize(R + up*max(-dot(R, up), 0.)*1.05), up) + glow;
	if(ssrSteps > 0 && detail > 0.)
	{
		vec3 hit;
		float weight;
		if(reflectScene(Nv, hit, weight))
			refl = mix(refl, hit, weight*detail);
	}

	vec3 color = mix(refr, refl, fresnel) + spec;
	color *= 1. - .14*windLevel*smoothstep(.52, .68, layeredNoise((P - flowOffset*1.6)*.011));
	if(rainLevel > 0. && zWater < 260.)
		color += vec3(.1)*rainRings(P)*rainLevel*skyLevel*(1. - smoothstep(90., 260., zWater));

	float foam = 0.;
	if(zWater < 1500. && (zWater < 520. || depth < max(15., 7.25*(1. + windLevel*.8))))
	{
	float lace = layeredNoise((P - flowOffset)*.11);
	float fine = layeredNoise((P - flowOffset*1.4)*.37);
	float reach = 5.*(.55 + .9*lace)*(1. + windLevel*.8);
	float edge = 1. - smoothstep(0., reach, depth);
	float swash = sin(depth*.55 - waveTime*.5 + lace*5.)*.5 + .5;
	float nearShore = 1. - smoothstep(450., 1500., zWater);
	float cover = edge*edge*(.6 + .4*swash)*nearShore*1.35;
	foam = smoothstep(fine*.9, fine*.9 + .1, cover)*smoothstep(.02, .3, depth);
	float ring = fract(depth/5.5 - waveTime*.07 + lace*.9);
	ring = smoothstep(.0, .05, ring)*(1. - smoothstep(.09, .14, ring))*(1. - smoothstep(3., 15., depth))
			*smoothstep(.3, .55, fine);
	foam = max(foam*.9, ring*.6*nearShore*smoothstep(.02, .3, depth));
	if(zWater < 520.)
	{
		const vec2 taps[6] = vec2[6](vec2(1., 0.), vec2(.5, .87), vec2(-.5, .87), vec2(-1., 0.), vec2(-.5, -.87), vec2(.5, -.87));
		float spread = clamp(26./zWater, .002, .03);
		float contact = 0.;
		for(int i=0; i<6; i++)
		{
			float tapDepth = sceneDepth(uv + taps[i]*spread*vec2(viewRect.w/viewRect.z, 1.));
			if(tapDepth < zWater - 1. && tapDepth > zWater - 40.)
				contact += 1./6.;
		}
		foam = max(foam, smoothstep(.12, .5, contact)*smoothstep(.3, .6, fine)*.85*(1. - smoothstep(260., 520., zWater)));
	}
	}
	vec3 foamLit = sunLit + vec3(ambient) + min(pointLit, vec3(.5));
#ifdef EXP_LIGHT
	foamLit = mix(foamLit, expEncode(sunLit + min(pointLit, vec3(.5)) + expFillW), expGroundA.w);
#endif
	foamLit /= max(1., max(foamLit.r, max(foamLit.g, foamLit.b)));
	color = mix(color, mix(vec3(.85), tint, .15)*foamLit, clamp(foam, 0., .8));

	vec3 horizon = seaHorizon() + glow*.7;
	color = mix(color, horizon, smoothstep(1500., 16000., zWater)*pow(1. - upness, 6.)*.85);

	float fog = zWater*fogDensity;
	color = mix(color, fogColor, 1. - clamp(1./exp(fog*fog), 0., 1.));
	fragColor = vec4(min(color, vec3(1.)), mix(smoothstep(0., 30., path), 1., detail));
}
