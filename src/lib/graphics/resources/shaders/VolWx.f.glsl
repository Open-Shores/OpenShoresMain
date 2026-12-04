// Copyright (c) 2026 OpenShores

#version 150

#VolCloudCommon

uniform sampler2D						texDepth;
uniform sampler2D						texCloud;
uniform sampler2D						texCloudDist;
uniform int								cloudOn;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							pixelAngle;
uniform float							surfRadius;
uniform float							layerRadius;
uniform vec3							sunPos;
uniform vec3							sunColor;
uniform float							sunAtten;
uniform float							sunRadius;
uniform float							ambient;
uniform float							wxTime;

uniform float							gDensity;
uniform vec3							gColor;
uniform float							gTop;
uniform float							gEyeH;
uniform float							gReach;
uniform vec3							gWind;
uniform vec3							gGlow;
uniform float							gGrain;
uniform float							gForward;

uniform float							shaftAmount;

#define FUNNEL_MAX 6
uniform int								funnelCount;
uniform vec4							funnelA[FUNNEL_MAX];
uniform vec4							funnelU[FUNNEL_MAX];
uniform vec4							funnelB[FUNNEL_MAX];
uniform vec4							funnelC[FUNNEL_MAX];

#define PLUME_MAX 4
uniform int								plumeCount;
uniform vec4							plumeA[PLUME_MAX];
uniform vec4							plumeU[PLUME_MAX];
uniform vec4							plumeW[PLUME_MAX];
uniform vec4							plumeC[PLUME_MAX];

in vec2									vertUV;

out vec4								fragColor;
out vec4								fragDist;

#define PART_MAX 12
vec4 partC[PART_MAX];
float partD[PART_MAX];
int partN = 0;

vec3 gL;
vec3 gUp;
vec3 sunLit;
float jitter;

void addPart(vec3 c, float a, float dist)
{
	if(a <= .002 || partN >= PART_MAX)
		return;
	partC[partN] = vec4(c, a);
	partD[partN] = dist;
	partN++;
}

bool rayCyl(vec3 d, vec3 B, vec3 U, float R, out float ta, out float tb)
{
	vec3 w = -B;
	vec3 dp = d - U*dot(d, U);
	vec3 wp = w - U*dot(w, U);
	float a = dot(dp, dp);
	float b = dot(wp, dp);
	float c = dot(wp, wp) - R*R;
	ta = 0.;
	tb = 0.;
	if(a < 1e-9)
	{
		tb = 1e9;
		return c < 0.;
	}
	float disc = b*b - a*c;
	if(disc < 0.)
		return false;
	float s = sqrt(disc);
	ta = (-b - s)/a;
	tb = (-b + s)/a;
	return true;
}

bool clipHeight(vec3 d, vec3 B, vec3 U, float H, inout float t0, inout float t1)
{
	float h0 = -dot(B, U), hd = dot(d, U);
	if(abs(hd) < 1e-6)
		return h0 >= 0. && h0 <= H;
	float a = (0. - h0)/hd, b = (H - h0)/hd;
	t0 = max(t0, min(a, b));
	t1 = min(t1, max(a, b));
	return t1 > t0;
}

bool raySphere(vec3 d, float R, out float ta, out float tb)
{
	float le = length(eyePos);
	float b = dot(eyePos, d);
	float c = (le - R)*(le + R);
	float disc = b*b - c;
	ta = 0.;
	tb = 0.;
	if(disc < 0.)
		return false;
	float s = sqrt(disc);
	ta = -b - s;
	tb = -b + s;
	return true;
}

float lightAmount(vec3 n)
{
	return .55 + .45*dot(n, gL);
}

void groundVolume(vec3 d, float sceneDist)
{
	if(gDensity <= 0.)
		return;
	float dup = dot(d, gUp);
	float invTwoR = .5/max(surfRadius, 1.);
	float t0 = 0.;
	if(gEyeH > gTop)
	{
		if(dup >= -1e-4)
			return;
		t0 = (gEyeH - gTop)/(-dup);
	}
	float t1 = min(sceneDist, t0 + gReach);
	if(t1 <= t0)
		return;
	const int N = 14;
	vec3 sum = vec3(0.);
	float T = 1., dsum = 0., dw = 0.;
	float tPrev = t0;
	float sunUp = max(dot(gUp, gL), .12);
	float cosT = dot(d, gL);
	float ph = .7 + gForward*pow(max(cosT, 0.), 8.);
	for(int i=0; i<N; i++)
	{
		float u = (float(i) + jitter)/float(N);
		float t = t0 + (t1 - t0)*pow(u, 1.6);
		float dt = t - tPrev;
		tPrev = t;
		float h = gEyeH + t*dup + t*t*invTwoR;
		if(h > gTop || dt <= 0.)
			continue;
		float hn = max(h, 0.)/gTop;
		float profile = exp(-hn*2.5)*(1. - smoothstep(.7, 1., hn));
		vec3 p = eyePos + d*t;
		wxFootFeet = t*pixelAngle;
		vec3 q = p - gWind*wxTime;
		vec4 n = cloudNoise(q, 600.*gGrain);
		vec4 m = cloudNoise(q + n.gba*80., 150.*gGrain);
		float billow = n.r*.65 + m.g*.35;
		float dens = gDensity*profile*mix(.35, 1.25, smoothstep(.3, .75, billow));
		float a = 1. - exp(-dens*dt);
		float sunT = exp(-gDensity*gTop*.45*(1. - hn)/sunUp);
		vec3 col = gColor*(vec3(ambient) + sunLit*sunT*ph) + gGlow*(1. - hn)*(.6 + .4*billow);
		sum += T*a*col;
		dsum += T*a*t;
		dw += T*a;
		T *= 1. - a;
		if(T < .01)
			break;
	}
	if(dw > 0.)
		addPart(sum, 1. - T, dsum/dw);
}

void rainShafts(vec3 d, float sceneDist)
{
	if(shaftAmount <= 0. || stormCount <= 0)
		return;
	float ba, bb, ga, gb;
	if(!raySphere(d, layerRadius, ba, bb))
		return;
	bool hitGround = raySphere(d, surfRadius, ga, gb) && gb > 0.;
	float t0 = max(ba, 0.), t1 = bb;
	if(hitGround)
		t1 = min(t1, max(ga, 0.));
	t1 = min(t1, sceneDist);
	if(t1 <= t0)
		return;
	for(int i=0; i<stormCount; i++)
	{
		float s = stormP[i].x*stormP[i].w;
		if(s < .35)
			continue;
		vec3 c = stormC[i].xyz;
		float R = stormC[i].w*.45*layerRadius;
		float ca, cb;
		if(!rayCyl(d, -eyePos, c, R, ca, cb))
			continue;
		float s0 = max(t0, ca), s1 = min(t1, cb);
		if(s1 <= s0)
			continue;
		s1 = min(s1, s0 + 60000.);
		const int N = 8;
		float ds = (s1 - s0)/float(N);
		vec3 sum = vec3(0.);
		float T = 1., dsum = 0., dw = 0.;
		for(int k=0; k<N; k++)
		{
			float t = s0 + (float(k) + jitter)*ds;
			vec3 p = eyePos + d*t;
			float along = dot(p, c);
			vec3 perp = p - c*along;
			float rr = length(perp)/R;
			float prof = (1. - rr*rr);
			prof *= prof;
			float alt = length(p) - surfRadius;
			float band = smoothstep(0., .25, alt/(layerRadius - surfRadius))
					*(1. - smoothstep(.85, 1., alt/(layerRadius - surfRadius)));
			wxFootFeet = t*pixelAngle;
			vec3 q = perp + c*(along*.04);
			float n = cloudNoise(q + vec3(float(i)*913.), max(R*.5, 200.)).r;
			float curtain = smoothstep(.35, .7, n);
			float dens = prof*curtain*band*smoothstep(.35, .8, s)*shaftAmount/max(R*.8, 800.);
			float a = 1. - exp(-dens*ds);
			vec3 col = vec3(.52, .55, .6)*(vec3(ambient) + sunLit*.45);
			sum += T*a*col;
			dsum += T*a*t;
			dw += T*a;
			T *= 1. - a;
		}
		if(dw > 0.)
			addPart(sum, 1. - T, dsum/dw);
	}
}

void funnels(vec3 d, float sceneDist)
{
	for(int i=0; i<funnelCount; i++)
	{
		vec3 B = funnelA[i].xyz;
		float H = funnelA[i].w;
		vec3 U = funnelU[i].xyz;
		float rb = funnelU[i].w, rt = funnelB[i].x;
		int kind = int(funnelB[i].y + .5);
		float phase = funnelB[i].z, strength = funnelB[i].w;
		vec3 color = funnelC[i].rgb;
		float debris = funnelC[i].a;
		float env = max(rt*1.6, rb*(kind == 2 ? 2.5 : 5.));
		float t0, t1;
		if(!rayCyl(d, B, U, env, t0, t1))
			continue;
		if(!clipHeight(d, B, U, H, t0, t1))
			continue;
		t0 = max(t0, 0.);
		t1 = min(t1, sceneDist);
		if(t1 <= t0)
			continue;
		vec3 e1 = normalize(cross(U, abs(U.z) < .9 ? vec3(0., 0., 1.) : vec3(1., 0., 0.)));
		vec3 e2 = cross(U, e1);
		const int N = 12;
		float ds = (t1 - t0)/float(N);
		vec3 sum = vec3(0.);
		float T = 1., dsum = 0., dw = 0.;
		float spin = kind == 2 ? 1.6 : 0.9;
		for(int k=0; k<N; k++)
		{
			float t = t0 + (float(k) + jitter)*ds;
			vec3 local = d*t - B;
			float h = dot(local, U);
			float s = clamp(h/H, 0., 1.);
			vec3 perp = local - U*h;
			perp -= (e1*sin(s*2.7 + phase + wxTime*.21) + e2*cos(s*2.1 + phase*1.3 + wxTime*.17))*rt*.35*s;
			float px = dot(perp, e1), py = dot(perp, e2);
			float rho = length(vec2(px, py));
			float ang = -spin*wxTime - s*4. + phase;
			float ca = cos(ang), sa = sin(ang);
			vec3 q = e1*(ca*px - sa*py) + e2*(sa*px + ca*py) + U*h*.35 + vec3(phase*1700.);
			wxFootFeet = t*pixelAngle;
			float n = cloudNoise(q, max(rt, 8.)*1.4).r;
			vec3 c;
			float dens;
			if(kind == 2)
			{
				float r = mix(rb, rt, s);
				dens = smoothstep(r, r*.2, rho + (n - .5)*r*.5)*(.35 + .65*n)*pow(1. - s, 1.5)/12.;
				c = color;
			}
			else
			{
				float r = mix(rb, rt, pow(s, 1.7));
				float wall = smoothstep(r, r*.55, rho + (n - .5)*r*.45);
				dens = wall*(.55 + .45*n)/(kind == 1 ? 25. : 10.);
				c = color;
				if(s < .2 && debris > 0.)
				{
					float fall = 1. - s/.2;
					float rd = rb*(3. + n*1.8)*sqrt(fall);
					float dd = smoothstep(rd, rd*.3, rho)*fall*debris/(kind == 1 ? 40. : 25.);
					c = mix(c, kind == 1 ? vec3(.86, .88, .9) : vec3(.42, .36, .3), dd/max(dens + dd, 1e-6));
					dens += dd;
				}
			}
			dens *= strength;
			float a = 1. - exp(-dens*ds);
			vec3 nrm = rho > 1e-3 ? (e1*px + e2*py)/rho : U;
			vec3 col = c*(vec3(ambient) + sunLit*lightAmount(nrm));
			sum += T*a*col;
			dsum += T*a*t;
			dw += T*a;
			T *= 1. - a;
			if(T < .01)
				break;
		}
		if(dw > 0.)
			addPart(sum, 1. - T, dsum/dw);
	}
}

float plumeRadius(float r0, float s)
{
	return r0*(1. + 3.5*s) + r0*3.5*smoothstep(.7, 1., s);
}

vec3 plumePoint(vec3 V, vec3 U, vec3 W, float H, float bend, float s)
{
	return V + U*H*s + W*H*bend*s*s;
}

void plumes(vec3 d, float sceneDist)
{
	for(int i=0; i<plumeCount; i++)
	{
		vec3 V = plumeA[i].xyz;
		float H = plumeA[i].w;
		vec3 U = plumeU[i].xyz;
		float r0 = plumeU[i].w;
		vec3 W = plumeW[i].xyz;
		float bend = plumeW[i].w;
		vec3 glow = plumeC[i].rgb;
		float densScale = plumeC[i].a;
		vec3 sum = vec3(0.);
		float T = 1., dsum = 0., dw = 0.;
		for(int g=0; g<3; g++)
		{
			float sa = float(g)/3., sb = float(g + 1)/3.;
			vec3 A = plumePoint(V, U, W, H, bend, sa);
			vec3 Bp = plumePoint(V, U, W, H, bend, sb);
			vec3 axis = Bp - A;
			float len = length(axis);
			axis /= len;
			float env = plumeRadius(r0, sb)*1.3;
			float t0, t1;
			if(!rayCyl(d, A, axis, env, t0, t1))
				continue;
			if(!clipHeight(d, A, axis, len, t0, t1))
				continue;
			t0 = max(t0, 0.);
			t1 = min(t1, sceneDist);
			if(t1 <= t0)
				continue;
			const int N = 6;
			float ds = (t1 - t0)/float(N);
			for(int k=0; k<N; k++)
			{
				float t = t0 + (float(k) + jitter)*ds;
				vec3 p = d*t;
				float along = clamp(dot(p - A, axis)/len, 0., 1.);
				float s = mix(sa, sb, along);
				vec3 center = mix(A, Bp, along);
				float rho = length(p - center);
				float R = plumeRadius(r0, s);
				wxFootFeet = t*pixelAngle;
				vec3 q = (p - V) - U*wxTime*R*.08 + vec3(float(i)*2311.);
				vec4 n = cloudNoise(q, r0*3.5 + R*.6);
				float billow = n.r*.7 + n.g*.3;
				float dens = smoothstep(R, R*.35, rho + (billow - .5)*R*.7)*densScale*(1. - .55*s)/max(r0*.9, 20.);
				float a = 1. - exp(-dens*ds);
				vec3 nrm = rho > 1e-3 ? (p - center)/rho : U;
				vec3 col = vec3(.31, .29, .28)*(vec3(ambient) + sunLit*lightAmount(nrm)) +
						glow*exp(-s*6.)*(1. - clamp(rho/R, 0., 1.))*(.6 + .4*billow);
				sum += T*a*col;
				dsum += T*a*t;
				dw += T*a;
				T *= 1. - a;
			}
		}
		if(dw > 0.)
			addPart(sum, 1. - T, dsum/dw);
	}
}

void main()
{
	vec3 d = normalize(camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y);
	float sceneDist = 1e9;
	float z = texture(texDepth, vertUV).r;
	if(z < 1.)
		sceneDist = depthP.y/(z*2. - 1. + depthP.x)/dot(d, camF);
	fragColor = vec4(0.);
	fragDist = vec4(1e7, min(sceneDist, 1e7), 0., 0.);

	gUp = normalize(eyePos);
	gL = normalize(sunPos - eyePos);
	sunLit = labSun(gUp, eyePos, sunPos, sunColor, sunAtten, sunRadius, vec3(1., .5, .28), .55);
	jitter = fract(52.9829189*fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));

	groundVolume(d, sceneDist);
	rainShafts(d, sceneDist);
	funnels(d, sceneDist);
	plumes(d, sceneDist);
	if(partN == 0)
		return;

	vec4 cloud = vec4(0.);
	float cloudDist = 1e9;
	if(cloudOn != 0)
	{
		cloud = texture(texCloud, vertUV);
		cloudDist = texture(texCloudDist, vertUV).r;
	}
	vec3 sum = vec3(0.);
	float T = 1., dsum = 0., dw = 0.;
	for(int k=0; k<partN; k++)
	{
		int best = -1;
		float bestD = 1e30;
		for(int j=0; j<partN; j++)
			if(partD[j] >= 0. && partD[j] < bestD)
			{
				best = j;
				bestD = partD[j];
			}
		if(best < 0)
			break;
		vec4 c = partC[best];
		partD[best] = -1.;
		if(bestD > cloudDist)
			c *= 1. - clamp(cloud.a, 0., 1.);
		sum += T*c.rgb;
		dsum += T*c.a*bestD;
		dw += T*c.a;
		T *= 1. - c.a;
	}
	fragColor = vec4(sum, 1. - T);
	if(dw > 0.)
		fragDist.r = dsum/dw;
}
