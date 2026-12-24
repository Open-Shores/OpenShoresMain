// Copyright (c) 2026 OpenShores

#version 150

uniform float							atmTop;
uniform float							atmHR;
uniform float							airglowK;
uniform vec2							airglowR;
uniform float							auroraK;
uniform vec3							auroraCol;
uniform float							auroraT;
uniform float							atmHM;
uniform vec3							betaR;
uniform vec3							betaM;
uniform vec3							betaMext;
uniform vec3							betaA;
uniform vec3							betaH;
uniform float							atmHH;
uniform float							hazeG;
uniform float							mieG;
uniform float							groundAlbedo;
uniform float							atmTaper;
uniform sampler2D						texTrans;

const float								PI_A = 3.14159265358979;

float atmFade(float r)
{
	if(atmTaper <= 0.)
		return 1.;
	float x = clamp((atmTop - r)/(atmTaper*(atmTop - 1.)), 0., 1.);
	return x*x*(3. - 2.*x);
}

vec3 atmDensity(float r)
{
	float h = max(r - 1., 0.);
	float oz = max(0., 1. - abs(h - atmHR*3.)/(atmHR*2.));
	return vec3(exp(-h/atmHR), exp(-h/atmHM), oz)*atmFade(r);
}

float hazeDensity(float r)
{
	return exp(-max(r - 1., 0.)/max(atmHH, 1e-4))*atmFade(r);
}

vec3 atmExtinction(float r)
{
	vec3 d = atmDensity(r);
	return betaR*d.x + betaMext*d.y + betaA*d.z + betaH*hazeDensity(r);
}

vec2 sphereSpan(float r, float mu, float rad)
{
	float b = r*mu;
	float c = r*r - rad*rad;
	float disc = b*b - c;
	if(disc < 0.)
		return vec2(1., -1.);
	float s = sqrt(disc);
	return vec2(-b - s, -b + s);
}

float distTop(float r, float mu)
{
	return max(0., -r*mu + sqrt(max(r*r*(mu*mu - 1.) + atmTop*atmTop, 0.)));
}

vec2 transUV(float r, float mu)
{
	float H = sqrt(atmTop*atmTop - 1.);
	float rho = sqrt(max(r*r - 1., 0.));
	float d = distTop(r, mu);
	float dmin = atmTop - r, dmax = rho + H;
	return vec2((d - dmin)/max(dmax - dmin, 1e-6), rho/H);
}

void transRMu(vec2 uv, out float r, out float mu)
{
	float H = sqrt(atmTop*atmTop - 1.);
	float rho = H*uv.y;
	r = sqrt(rho*rho + 1.);
	float dmin = atmTop - r, dmax = rho + H;
	float d = dmin + uv.x*(dmax - dmin);
	mu = d == 0. ? 1. : (H*H - rho*rho - d*d)/(2.*r*d);
	mu = clamp(mu, -1., 1.);
}

vec3 transmittance(float r, float mu)
{
	vec2 uv = transUV(r, mu);
	return texture(texTrans, vec2(.5/256. + uv.x*(255./256.), .5/64. + uv.y*(63./64.))).rgb;
}

vec3 sunTransmittance(float r, float mu, float sunAng)
{
	float horizon = -sqrt(max(1. - 1./(r*r), 0.));
	float vis = smoothstep(-sunAng, sunAng, (mu - horizon)*r);
	return transmittance(r, max(mu, horizon + 1e-4))*vis;
}

float phaseR(float nu)
{
	return 3./(16.*PI_A)*(1. + nu*nu);
}

float phaseM(float nu, float g)
{
	float g2 = g*g;
	return 3./(8.*PI_A)*((1. - g2)*(1. + nu*nu))/((2. + g2)*pow(max(1. + g2 - 2.*g*nu, 1e-4), 1.5));
}

uniform sampler2D						texDepth;
uniform sampler2D						texScene;
uniform sampler2D						texMs;
uniform vec3							eyeL;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							R;
uniform int								sunCount;
uniform vec3							sunPosL[3];
uniform vec3							sunE[3];
uniform float							sunRad[3];
uniform float							limbW;
uniform int								steps;
uniform int								minSteps;
uniform float							scatterGain;
uniform float							hazeGain;
uniform float							msGain;
uniform int								twilight;
uniform float							limbLayers;
uniform int								minlimbSoft;
uniform int								outMode;
uniform int								shadowBodyLocalCount;
uniform vec4							shadowBodyLocal[8];
uniform int								moonCount;
uniform vec4							moonDir[4];
uniform float							moonLum[4];
uniform int								starCount;
uniform vec4							starDir[32];
uniform float							pixAng;

in vec2									vertUV;
out vec4								fragColor;
out vec4								fragStar;

float									phR[3], phM[3], phH[3];
float									eclA[3], eclM[3], eclB[3];
float									eclT0 = 0., eclT1 = 1., eclT = 0.;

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

float eclipseAt(int i)
{
	float x = clamp((eclT - eclT0)/max(eclT1 - eclT0, 1e-6), 0., 1.);
	return x < .5 ? mix(eclA[i], eclM[i], x*2.) : mix(eclM[i], eclB[i], x*2. - 1.);
}

vec3 multiScatter(float r, float muS)
{
	vec2 uv = vec2(muS*.5 + .5, clamp((r - 1.)/(atmTop - 1.), 0., 1.));
	return texture(texMs, vec2(.5/32. + uv.x*(31./32.), .5/32. + uv.y*(31./32.))).rgb;
}

float shellEdge(vec3 eye, vec3 dir)
{
	if(atmTaper <= 0.)
		return 1.;
	float E = length(eye);
	float tca = -dot(eye, dir);
	return atmFade(tca > 0. ? sqrt(max(E*E - tca*tca, 0.)) : E);
}

vec2 hitSphere(vec3 o, vec3 d, float r)
{
	float b = dot(o, d);
	float c = dot(o, o) - r*r;
	float h = b*b - c;
	if(h < 0.)
		return vec2(1., -1.);
	h = sqrt(h);
	return vec2(-b - h, -b + h);
}

vec3 sunLight(vec3 X, float rr, int i, out vec3 L)
{
	vec3 toSun = sunPosL[i] - X*R;
	float dist = length(toSun);
	L = toSun/dist;
	return sunE[i]*sunTransmittance(rr, dot(X/rr, L), sunRad[i]/dist)*eclipseAt(i);
}

vec3 shadowSky(vec3 X, float rr, int i, vec3 L)
{
	float muS = dot(X/rr, L);
	float horizon = -sqrt(max(1. - 1./(rr*rr), 0.));
	float w = smoothstep(horizon - .14, horizon - .025, muS)*(1. - smoothstep(horizon - .025, horizon + .01, muS));
	return sunE[i]*w*vec3(.16, .3, .72);
}

void airSeg(vec3 eye, vec3 dir, float ta, float tb, inout vec3 Lsum, inout vec3 T)
{
	eclT = ta + (tb - ta)*.5;
	vec3 X = eye + dir*eclT;
	float rr = length(X);
	vec3 d = atmDensity(rr);
	float hz = hazeDensity(rr);
	vec3 ssR = betaR*d.x, ssM = betaM*d.y, ssH = betaH*hz;
	vec3 st = betaR*d.x + betaMext*d.y + betaA*d.z + betaH*hz;
	vec3 S = vec3(0.);
	for(int i=0; i<3; i++)
	{
		if(i >= sunCount)
			break;
		vec3 L;
		vec3 E = sunLight(X, rr, i, L);
		S += E*(ssR*phR[i] + ssM*phM[i] + ssH*phH[i]);
		S += sunE[i]*multiScatter(rr, dot(X/rr, L))*(ssR + ssM)*scatterGain*msGain;
		if(twilight != 0)
			S += shadowSky(X, rr, i, L)*(ssR + ssH*.35)*scatterGain*.01;
	}
	vec3 Ts = exp(-st*(tb - ta));
	Lsum += T*(S - S*Ts)/max(st, vec3(1e-7));
	T *= Ts;
}

float nightAt(vec3 X)
{
	float day = 0.;
	for(int i=0; i<3; i++)
		if(i < sunCount)
			day = max(day, smoothstep(-.12, .1, dot(X, normalize(sunPosL[i] - X*R))));
	return 1. - day;
}

vec3 airglowAt(vec3 eye, vec3 dir, bool ground)
{
	float Ra = airglowR.x, sg = airglowR.y;
	float E = length(eye);
	float tca = -dot(eye, dir);
	if(E < Ra)
	{
		float mu = dot(eye/E, dir);
		float sinA = sqrt(max(1. - (E*E)/(Ra*Ra)*(1. - mu*mu), 0.));
		return vec3(.5, 1., .3)*airglowK*sg*2.5066/max(sinA, .05)*nightAt(eye/E);
	}
	if(E < Ra + 3.*sg)
		return vec3(0.);
	float p = tca > 0. ? sqrt(max(E*E - tca*tca, 0.)) : E;
	float dd = (Ra - p)/sg;
	if(dd < -4.)
		return vec3(0.);
	float H = 2.5066/sqrt(max(dd, 0.) + 1.353)*exp(-.5*min(dd, 0.)*min(dd, 0.))/(1. + .35*max(-dd, 0.));
	vec3 X = normalize(eye + dir*max(tca, 0.));
	return vec3(.5, 1., .3)*airglowK*sqrt(2.*Ra*sg)*H*(ground ? .5 : 1.)*nightAt(X);
}

float aurHash(float x)
{
	return fract(sin(x*127.1)*43758.5453);
}

float aurNoise(float x)
{
	float i = floor(x), f = fract(x);
	f = f*f*(3. - 2.*f);
	return mix(aurHash(i), aurHash(i + 1.), f);
}

vec3 auroraAt(vec3 eye, vec3 dir, float t0, float t1)
{
	float r0 = 1. + 2.5*atmHR, r1 = 1. + 5.5*atmHR;
	vec2 o = hitSphere(eye, dir, r1);
	float a = max(max(o.x, t0), 0.), b = min(o.y, t1);
	if(b <= a)
		return vec3(0.);
	vec3 sum = vec3(0.);
	float dt = (b - a)/10.;
	for(int k=0; k<10; k++)
	{
		vec3 X = eye + dir*(a + dt*(float(k) + .5));
		float r = length(X);
		if(r < r0)
			continue;
		vec3 u = X/r;
		float lat = asin(clamp(u.z, -1., 1.)), lon = atan(u.y, u.x);
		float wob = (aurNoise(lon*5. + auroraT*.05) - .5)*.08;
		float band = exp(-pow((abs(lat) - 1.17 - wob)/.035, 2.));
		if(band < .01)
			continue;
		float fold = aurNoise(lon*40. + aurNoise(lon*7. + auroraT*.1)*4. + auroraT*.3);
		float curtain = pow(fold, 3.)*(.6 + .4*aurNoise(lon*120. - auroraT*.8));
		float h = (r - r0)/(r1 - r0);
		vec3 col = mix(auroraCol, vec3(.9, .2, .3)*max(auroraCol.g, .3), smoothstep(.45, .95, h))*exp(-h*1.6);
		sum += col*band*curtain*nightAt(u)*dt;
	}
	return sum*auroraK*6.;
}

float skyDrown(vec3 dst, vec3 L)
{
	float s = dot(dst, vec3(.2126, .7152, .0722));
	float l = dot(L, vec3(.2126, .7152, .0722));
	return smoothstep(.1, 1., s/max(l, 1e-7));
}

vec3 limbLayer(vec3 eye, vec3 dir, vec3 L, vec3 Ls)
{
	float tca = -dot(eye, dir);
	if(limbLayers <= 0. || tca <= 0.)
		return L;
	float p = sqrt(max(dot(eye, eye) - tca*tca, 0.));
	float h = (p - 1.)/atmHR;
	if(h < 0. || h > 7.)
		return L;
	vec3 X = (eye + dir*tca)/p;
	float fs = dot(dir, Ls);
	float xl = dot(X, Ls);
	float sl = smoothstep(-.22, .04, xl)*(1. - smoothstep(.12, .4, xl))*limbLayers*(.15 + .85*fs*fs*step(0., fs));
	if(sl <= 0.)
		return L;
	float trop = 1. - smoothstep(1.25, 1.6, h);
	float dl = (h - 1.6)/.08;
	float up = smoothstep(1.5, 2.1, h)*(1. - smoothstep(3.5, 6.5, h));
	float lum = dot(L, vec3(.2126, .7152, .0722));
	L *= vec3(1.) + trop*sl*mix(vec3(.22, -.3, -.55), vec3(.12, -.04, -.25), smoothstep(.7, 1.5, h));
	L += exp(-dl*dl)*sl*lum*vec3(.55, .5, .42);
	return mix(L, lum*vec3(.4, .74, 1.8), up*sl*.6);
}

void main()
{
	vec3 ray = camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y;
	float scale = length(ray);
	vec3 dir = ray/scale;
	vec3 eye = eyeL;
	float tSceneCmp = 1e30, tScene = 1e30;
	float z = texture(texDepth, vertUV).r;
	if(z < 1.)
	{
		float sceneT = depthP.y/(z*2. - 1. + depthP.x)*scale;
		tSceneCmp = (sceneT + sceneT*sceneT*4e-7/(abs(depthP.y)*scale))/R;
		tScene = sceneT/R;
	}
	float limbGain = 1.;
	float thick = atmTop - 1.;
	bool bent = false;
	if(limbW > thick*1.0001)
	{
		float E = length(eye);
		vec3 en = -eye/E;
		float c = dot(dir, en);
		float pr = E*sqrt(max(1. - c*c, 0.));
		if(c > 0. && pr > 1.)
		{
			if(pr > 1. + limbW)
				discard;
			float sn = (1. + (pr - 1.)*thick/limbW)/E;
			dir = en*sqrt(max(1. - sn*sn, 0.)) + normalize(dir - en*c)*sn;
			limbGain = minlimbSoft != 0 ? mix(1., thick/limbW, smoothstep(1., 1. + .3*limbW, pr)) : thick/limbW;
			bent = true;
		}
	}
	vec2 top = hitSphere(eye, dir, atmTop);
	float t0 = max(top.x, 0.), t1 = top.y;
	if(t1 <= t0)
		discard;
	vec2 g = hitSphere(eye, dir, 1.);
	bool ground = g.y > g.x && g.x > 0.;
	bool planetHit = ground;
	float tEnd = ground ? g.x : t1;
	if(!bent && tSceneCmp < tEnd)
	{
		tEnd = tScene;
		ground = true;
	}
	if(tEnd <= t0)
		discard;
	int n = ground ? max(steps*2/3, minSteps) : steps;
	float dt = (tEnd - t0)/float(n);
	vec3 Xmid = eye + dir*(t0 + tEnd)*.5;
	for(int i=0; i<3; i++)
	{
		float nu = i < sunCount ? dot(dir, normalize(sunPosL[i] - Xmid*R)) : 0.;
		phR[i] = phaseR(nu)*scatterGain;
		phM[i] = phaseM(nu, mieG)*scatterGain;
		phH[i] = mix(phaseR(nu), phaseM(nu, hazeG), .35)*hazeGain;
	}
	eclT0 = t0;
	eclT1 = tEnd;
	for(int i=0; i<3; i++)
	{
		eclA[i] = eclM[i] = eclB[i] = 1.;
		if(i < sunCount && shadowBodyLocalCount > 0)
		{
			eclA[i] = sunUnshadowed((eye + dir*t0)*R, sunPosL[i], sunRad[i]);
			eclM[i] = sunUnshadowed((eye + dir*(t0 + tEnd)*.5)*R, sunPosL[i], sunRad[i]);
			eclB[i] = sunUnshadowed((eye + dir*tEnd)*R, sunPosL[i], sunRad[i]);
		}
	}
	vec3 Lsum = vec3(0.), T = vec3(1.);
	for(int k=0; k<n; k++)
	{
		float ta = t0 + dt*float(k);
		airSeg(eye, dir, ta, ta + dt, Lsum, T);
	}
	if(airglowK > 0.)
		Lsum += airglowAt(eye, dir, ground)*T;
	if(auroraK > 0.)
		Lsum += auroraAt(eye, dir, t0, tEnd)*mix(vec3(1.), T, .5);
	for(int i=0; i<4; i++)
	{
		if(i >= moonCount)
			break;
		float ang = acos(clamp(dot(dir, moonDir[i].xyz), -1., 1.));
		Lsum += moonLum[i]*exp(-ang/(3.*max(moonDir[i].w, 1e-6)))/18.*(vec3(1.) - T)*.5;
	}
	if(sunCount > 0)
		Lsum = limbLayer(eye, dir, Lsum, normalize(sunPosL[0] - eye*R));
	if(!planetHit)
		limbGain *= shellEdge(eye, dir);
	vec3 Tm = mix(vec3(1.), T, limbGain);
	if(starCount > 0 && !(planetHit || ground))
	{
		float hw = 1. - smoothstep(.05, .3, dot(dir, normalize(eye)));
		if(hw > 0.)
		{
			float c0 = cos(2.5*pixAng);
			for(int i=0; i<32; i++)
			{
				if(i >= starCount)
					break;
				if(dot(dir, starDir[i].xyz) > c0)
				{
					float h = starDir[i].w;
					Tm *= 1. + .3*hw*(.6*sin(auroraT*(11. + 7.*h) + h*40.) + .4*sin(auroraT*(23. + 9.*h) + h*17.));
					break;
				}
			}
		}
	}
	if(outMode == 1)
	{
		bool bad = any(isnan(Lsum)) || any(isinf(Lsum)) || any(isnan(Tm)) || any(isinf(Tm));
		float viewZ = max(tEnd*R/scale, 1e-6);
		fragColor = vec4(bad ? vec3(0.) : Lsum*limbGain, log2(viewZ));
		fragStar = vec4(bad ? vec3(1.) : Tm, planetHit || ground ? 1. : .5);
		return;
	}
	vec4 s = texture(texScene, vertUV);
	vec3 src = pow(max(s.rgb, vec3(0.)), vec3(2.2));
	vec3 Ts = Tm;
	if(!(planetHit || ground))
	{
		float tl = dot(Tm, vec3(.2126, .7152, .0722));
		float wk = 1. - smoothstep(.5, 4., dot(src, vec3(.2126, .7152, .0722)));
		Ts = mix(Tm, mix(vec3(tl), Tm, .5)*sqrt(tl), wk);
	}
	vec3 dst = src*Ts;
	if(!(planetHit || ground))
		dst *= skyDrown(dst, Lsum*limbGain);
	vec3 outL = dst + Lsum*limbGain;
	if(any(isnan(outL)) || any(isinf(outL)))
		outL = src;
	fragColor = vec4(pow(max(outL, vec3(0.)), vec3(1./2.2)), s.a);
}
