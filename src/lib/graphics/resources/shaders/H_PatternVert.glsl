// Copyright (c) 2026 OpenShores

uniform sampler2D						patLooks;
uniform vec4							hullState;

const float							patFlickerRate = 9.;
const float							patWindowDark = .3;
const float							patWindowFailing = .25;

flat out vec4							vertPaintB;
flat out vec4							vertPaintC;
flat out vec4							vertTrim;
flat out vec4							vertPatParm;
flat out vec4							vertPatParm2;
flat out vec3							vertPatParm3;
out vec3								vertPatE;
out vec3								vertPatN;

float patEffect()
{
	float w = floor(texEffectAppl.w + .5);
	return w - 2.*floor(w*.5);
}

int patId()
{
	return int(texEffectAppl.w + .5) >> 1;
}

vec4 patTexel(int id, int k)
{
	return texelFetch(patLooks, ivec2((id & 255)*8 + k, id >> 8), 0);
}

float patByte(float v)
{
	return floor(v*255. + .5);
}

float patWord(vec2 v)
{
	return (patByte(v.x) + 256.*patByte(v.y) - 32768.)/16.;
}

void patEye(vec3 e, vec3 n)
{
	vertPatE = e;
	vertPatN = n;
}

void patLook()
{
	vertPaintB = vec4(0.);
	vertPaintC = vec4(0.);
	vertTrim = vec4(0.);
	vertPatParm = vec4(0.);
	vertPatParm2 = vec4(0.);
	vertPatParm3 = vec3(0.);
	int id = patId();
	if(id == 0)
		return;
	vec4 t0 = patTexel(id, 0);
	vec4 t1 = patTexel(id, 1);
	vec4 t3 = patTexel(id, 3);
	vec4 t4 = patTexel(id, 4);
	vec4 t5 = patTexel(id, 5);
	vec4 t6 = patTexel(id, 6);
	vertPaintB = vec4(t0.rgb, patByte(t0.a));
	vertPaintC = vec4(t1.rgb, patByte(t1.a));
	vertTrim = patTexel(id, 2);
	vertPatParm = vec4(patByte(t3.r)*.25, patWord(t5.rg), patByte(t4.r)/16., patByte(t4.g)/16.);
	vertPatParm2 = vec4(patByte(t3.g)*.0174532925, t3.b, t3.a, t4.b);
	vertPatParm3 = vec3(patWord(t5.ba), patWord(t6.rg), patByte(t6.b));
}

float patChance(float tick, float window)
{
	uint n = uint(tick)*1597334673u ^ uint(window*63. + .5)*3812015801u;
	n = (n ^ (n >> 15u))*2246822519u;
	n ^= n >> 13u;
	return float(n & 16777215u)/16777215.;
}

vec4 patGlow()
{
	int id = patId();
	if(id == 0)
		return glowSelfIllum;
	int flags = int(patByte(patTexel(id, 1).a));
	if((flags & 4) == 0)
		return glowSelfIllum;
	int window = int(patByte(patTexel(id, 4).a));
	int mode = window & 3;
	float h = float(window >> 2)/63.;
	float lit = glowSelfIllum.w;
	if(hullState.y > .5)
		lit = 0.;
	else if(mode == 2)
		lit *= h < patWindowDark ? .08 : .55 + .45*fract(h*7.3);
	else if(mode == 3)
	{
		float f = patChance(floor(hullState.z*patFlickerRate), h);
		lit *= (h < patWindowFailing && f < .35) ? .25 : .85 + .15*f;
	}
	return vec4(glowSelfIllum.rgb, lit);
}
