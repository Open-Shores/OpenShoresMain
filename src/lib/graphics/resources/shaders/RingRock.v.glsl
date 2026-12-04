// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							p;
uniform mat4							mv;
uniform sampler2D						texProfile;
uniform vec3							eyeLocal;
uniform vec3							cellBase;
uniform vec3							cellFrac;
uniform float							cellSize;
uniform float							inner;
uniform float							outer;
uniform float							thickness;
uniform float							seed;
uniform float							ringTime;
uniform vec4							moonA;
uniform vec4							moonB;
uniform int								moonMode;

in vec3									position;
in float								texCoord;

out vec3								vertView;
out vec3								vertLocal;
out vec3								vertShape;
out vec3								vertNormal;
out float								vertTone;

const int								GRID = 20;
const int								LAYERS = 7;

#ValueNoise

mat3 tumble(vec3 axis, float angle)
{
	float c = cos(angle), s = sin(angle), k = 1. - c;
	return mat3(k*axis.x*axis.x + c, k*axis.x*axis.y + s*axis.z, k*axis.x*axis.z - s*axis.y,
		k*axis.x*axis.y - s*axis.z, k*axis.y*axis.y + c, k*axis.y*axis.z + s*axis.x,
		k*axis.x*axis.z + s*axis.y, k*axis.y*axis.z - s*axis.x, k*axis.z*axis.z + c);
}

vec3 rockShape(vec3 q, float h)
{
	vec3 n = normalize(q);
	float r = length(q);
	float lobe = sin(n.x*2.6 + h*19.)*sin(n.y*2.1 + h*31.)*.2;
	r *= 1. + lobe;
	for(int i=0; i<4; i++)
	{
		float a = hash3(vec3(h*37., float(i), 1.))*6.2831853;
		float z = hash3(vec3(h*41., float(i), 2.))*2. - 1.;
		float s = sqrt(1. - z*z);
		vec3 center = vec3(cos(a)*s, sin(a)*s, z);
		float size = .78 + .16*hash3(vec3(h*43., float(i), 3.));
		float dent = smoothstep(size, 1., dot(n, center));
		r *= 1. - dent*dent*(.2 + .24*hash3(vec3(h*47., float(i), 4.)));
	}
	vec3 p2 = n*r;
	p2.x *= 1. + 1.1*fract(h*3.7);
	p2.y += p2.x*p2.x*(fract(h*9.1) - .5)*.45;
	p2.z *= .6 + .45*fract(h*5.9);
	return p2;
}

void main()
{
	vec3 offset;
	float scale;
	float h;
	if(moonMode != 0)
	{
		vec4 moon = gl_InstanceID == 0 ? moonA : moonB;
		offset = moon.xyz - eyeLocal;
		scale = moon.w;
		h = .3 + float(gl_InstanceID)*.3;
	}
	else
	{
		int id = int(texCoord + .5);
		ivec3 c = ivec3(id%GRID, (id/GRID)%GRID, id/(GRID*GRID));
		vec3 cell = vec3(c) - vec3(float(GRID)*.5, float(GRID)*.5, float(LAYERS)*.5);
		vec3 key = mod(cellBase + cell, 1024.);
		h = hash3(key + seed*91.);
		vec3 jitter = vec3(hash3(key + 1.3), hash3(key + 2.7), hash3(key + 4.1));
		float glide = jitter.x*.7 + .15 + sin(ringTime*(.02 + h*.04) + h*30.)*.12;
		offset = (cell + vec3(glide, jitter.y, jitter.z) - cellFrac)*cellSize;
		vec3 world = eyeLocal + offset;
		float x = (length(world.xy) - inner)/(outer - inner);
		float density = x > 0. && x < 1. ? textureLod(texProfile, vec2(x, .5), 0.).a : 0.;
		float clump = hash3(floor(mod(cellBase + cell, 1024.)/7.) + seed*17.);
		float keep = step(h*.7, density*2.6)*step(.12, clump)*step(abs(world.z), max(thickness, 8000.));
		float grow = h*h*h;
		scale = cellSize*(.0052 + .052*grow)*keep*(1. - smoothstep(.45, .95, length(offset)/(cellSize*float(GRID)*.5)));
	}
	vec3 axis = normalize(vec3(h - .5, fract(h*7.3) - .5, fract(h*13.1) - .5) + .01);
	mat3 spin = tumble(axis, ringTime*(.01 + h*.09) + h*40.);
	vec3 stretch = rockShape(position, h);
	vec3 shaped = spin*(stretch*scale);
	vertLocal = shaped + offset;
	vertShape = position + h*9.;
	vertNormal = spin*normalize(stretch);
	vertTone = h;
	vec4 view = vec4(mat3(mv)*vertLocal, 1.);
	vertView = view.xyz;
	gl_Position = p*view;
}
