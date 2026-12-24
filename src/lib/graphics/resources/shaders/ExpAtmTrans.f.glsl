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
	float r, mu;
	transRMu(vertUV, r, mu);
	float d = distTop(r, mu);
	vec3 tau = vec3(0.);
	const int N = 80;
	for(int i=0; i<N; i++)
	{
		float t = (float(i) + .5)/float(N)*d;
		float rr = sqrt(r*r + t*t + 2.*r*mu*t);
		tau += atmExtinction(rr)*(d/float(N));
	}
	fragColor = vec4(exp(-tau), 1.);
}
