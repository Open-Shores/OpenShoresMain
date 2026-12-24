// Copyright (c) 2026 OpenShores

#version 150

uniform float							atmTop;
uniform float							atmHR;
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

in vec2									vertUV;
out vec4								fragColor;

void main()
{
	float muS = vertUV.x*2. - 1.;
	float r = 1. + vertUV.y*(atmTop - 1.);
	vec3 sunDir = vec3(sqrt(max(1. - muS*muS, 0.)), 0., muS);
	vec3 P = vec3(0., 0., r);
	vec3 L2 = vec3(0.), Fms = vec3(0.);
	const int SQ = 8;
	const int STEPS = 24;
	for(int a=0; a<SQ; a++)
		for(int b=0; b<SQ; b++)
		{
			float u = (float(a) + .5)/float(SQ), v = (float(b) + .5)/float(SQ);
			float th = acos(1. - 2.*u), ph = 2.*PI_A*v;
			vec3 dir = vec3(sin(th)*cos(ph), sin(th)*sin(ph), cos(th));
			float mu = dir.z;
			vec2 g = sphereSpan(r, mu, 1.);
			bool ground = g.y > g.x && g.x > 0.;
			float tMax = ground ? g.x : distTop(r, mu);
			vec3 T = vec3(1.), L = vec3(0.), F = vec3(0.);
			float dt = tMax/float(STEPS);
			for(int i=0; i<STEPS; i++)
			{
				vec3 X = P + dir*(float(i) + .5)*dt;
				float rr = length(X);
				vec3 d = atmDensity(rr);
				vec3 ss = betaR*d.x + betaM*d.y;
				vec3 st = atmExtinction(rr);
				vec3 Ts = exp(-st*dt);
				vec3 sunT = sunTransmittance(rr, dot(X/rr, sunDir), .002);
				vec3 S = sunT*ss/(4.*PI_A);
				L += T*(S - S*Ts)/max(st, vec3(1e-7));
				F += T*(ss - ss*Ts)/max(st, vec3(1e-7));
				T *= Ts;
			}
			if(ground)
			{
				vec3 Xg = P + dir*tMax;
				vec3 n = normalize(Xg);
				L += T*sunTransmittance(1., dot(n, sunDir), .002)*max(dot(n, sunDir), 0.)*groundAlbedo/PI_A;
			}
			L2 += L/float(SQ*SQ);
			Fms += F/float(SQ*SQ);
		}
	fragColor = vec4(L2/(vec3(1.) - Fms), 1.);
}
