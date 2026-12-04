// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texDepth;
uniform sampler2D						texBlue;
uniform sampler3D						texNoise;
uniform sampler2D						texArt;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							pixelAngle;
uniform int								volSamples;
uniform vec3							wScale;
uniform int								wShape;
uniform float							wGlow;
uniform float							wSwirl;
uniform float							wArms;
uniform float							wTwist;
uniform float							wArcs;
uniform float							wSpin;
uniform float							wTime;
uniform vec3							wHot;
uniform vec3							wArc;

in vec2									vertUV;

out vec4								fragColor;
out vec4								fragDist;

float rf(float z)
{
	return 1.5 + 5.6*exp(-(z + 1.5)/2.2);
}

float discZ(float r)
{
	return -1. + 2.2*exp(-(r - 1.2)/1.6);
}

float nz(vec3 p)
{
	return texture(texNoise, p).r;
}

float shapeDensity(vec3 p, float r, float ang, out float Rref, out float deep, out float rim)
{
	float z = p.z;
	Rref = max(r, .3);
	deep = 0.;
	rim = 0.;
	if(wShape == 1)
	{
		float zc = discZ(r);
		float hgt = .16 + .035*r;
		float arms = .55 + .45*cos(wArms*(ang - 1.7*wTwist*log(max(r, .5)) - wSpin*wTime*wSwirl*.5));
		float disc = exp(-pow((z - zc)/hgt, 2.))*smoothstep(9.2, 6.4, r)*smoothstep(1.2, 3.2, r)*(.35 + .9*arms);
		float tube = exp(-pow((r - 1.15)/.32, 2.))*smoothstep(discZ(1.2) - .4, discZ(1.2) + .6, z)*smoothstep(7.5, 4.5, z);
		Rref = max(r, 1.15);
		deep = max(smoothstep(1.8, .9, r)*.4, smoothstep(2., 5.5, z)*.7);
		rim = smoothstep(6.8, 8.4, r);
		return disc + tube*1.2;
	}
	if(z < -2.7 || z > 8.4)
		return 0.;
	float R = rf(z);
	Rref = R;
	float s = (r - R)/(.26 + .07*R);
	float shell = exp(-s*s);
	float fill = smoothstep(R, R*.15, r)*smoothstep(1., 5.5, z)*.10;
	float d;
	if(wShape == 2)
	{
		float arms = .5 + .5*cos(wArms*(ang - 1.9*wTwist*log(R) - wSpin*wTime*wSwirl*.6));
		d = shell*smoothstep(.55, .95, arms)*1.8*smoothstep(-2.7, -1.2, z)*smoothstep(8.2, 3.8, z)
				*smoothstep(8.6, 5.6, R) + fill*.6;
	}
	else
		d = (shell + fill)*smoothstep(-2.7, -1.2, z)*smoothstep(8.2, 3.8, z)*smoothstep(8.2, 5.2, R);
	deep = smoothstep(1.5, 7.6, z);
	rim = smoothstep(-.9, -2.3, z);
	return d;
}

void main()
{
	vec3 d = normalize(camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y);
	float sceneDist = 1e7;
	float zb = texture(texDepth, vertUV).r;
	if(zb < 1.)
		sceneDist = depthP.y/(zb*2. - 1. + depthP.x)/dot(d, camF);
	fragColor = vec4(0.);
	fragDist = vec4(1e7, sceneDist, 0., 0.);

	vec3 throat = vec3(0., 0., wShape == 1 ? 3. : 5.5)*wScale;
	float tc = dot(throat - eyePos, d);
	vec3 halo = vec3(0.);
	if(tc > 0. && tc < sceneDist)
	{
		vec3 off = eyePos + d*tc - throat;
		float bd = length(off);
		float angle = bd/tc;
		float rays = .7 + .6*nz(vec3(atan(dot(off, camU), dot(off, camR))*.48, wTime*.02, .37));
		halo = wHot*wGlow*(exp(-bd/(2.4*wScale.x))*.30*rays + exp(-angle/(pixelAngle*5.))*.55);
	}

	vec3 rom = eyePos/wScale;
	vec3 rdm = d/wScale;
	vec3 c = wShape == 1 ? vec3(0.) : vec3(0., 0., 2.6);
	float br = 10.6;
	vec3 oc = rom - c;
	float A = dot(rdm, rdm), B = dot(oc, rdm), C = dot(oc, oc) - br*br;
	float H = B*B - A*C;
	vec3 acc = vec3(0.);
	float T = 1.;
	if(H > 0.)
	{
		float ta = max((-B - sqrt(H))/A, 0.);
		float tb = min((-B + sqrt(H))/A, sceneDist);
		if(tb > ta)
		{
			float dt = (tb - ta)/float(volSamples);
			float dm = length(rdm)*dt;
			float blue = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
			float ds = 0., dw = 0.;
			for(int i=0; i<128; i++)
			{
				if(i >= volSamples)
					break;
				float t = ta + (float(i) + blue)*dt;
				vec3 p = rom + rdm*t;
				float r = length(p.xy);
				float an = atan(p.y, p.x);
				float R, deep, rim;
				float dens = shapeDensity(p, r, an, R, deep, rim);
				if(dens < .008)
					continue;
				float rot = wSpin*(wSwirl*wTime*(.25 + 1.3/(R*.45 + .4)) + .85*wTwist*log(R));
				vec2 q = vec2(cos(rot)*p.x - sin(rot)*p.y, sin(rot)*p.x + cos(rot)*p.y);
				vec3 tx = texture(texArt, q/17.2 + .5).rgb;
				float phi = an - wSpin*(wTime*wSwirl*1.1 + 2.4*wTwist*log(max(r, .3)));
				float n = nz(vec3(cos(phi)*r*.17, sin(phi)*r*.17, p.z*.06 - wTime*.035*wSwirl*wSpin));
				float fil = smoothstep(.35, .8, n);
				vec3 col = tx*(.45 + 1.25*fil);
				col = mix(col, wHot*1.35, deep*.45);
				col *= 1. + .9*exp(-r*r*.7)*deep;
				if(wArcs > 0. && rim > .01)
				{
					float ridge = 1. - abs(nz(vec3(an*.55 + p.z*.2 + r*.07, p.z*.3 + r*.05, wTime*.22))*2. - 1.);
					float flick = smoothstep(.5, .72, nz(vec3(an*.22, wTime*.45, .3)));
					col += wArc*pow(ridge, 14.)*flick*6.*rim*wArcs;
				}
				float a = 1. - exp(-dens*dm*1.7);
				acc += T*a*col*wGlow;
				ds += t*a*T;
				dw += a*T;
				T *= 1. - a*.8;
				if(T < .02)
					break;
			}
			if(dw > 0.)
				fragDist.r = ds/dw;
		}
	}
	fragColor = vec4(acc + halo, 1. - T);
}
