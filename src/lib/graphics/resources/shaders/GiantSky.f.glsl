// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						tex;
uniform sampler2D						texDepth;
uniform vec2							tileRange;
uniform int								tileFlip;
uniform float							seed;
uniform float							spinTime;
uniform vec3							eyePos;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform vec3							airColor;
uniform float							light;
uniform float							seaRadius;
uniform float							topHeight;

in vec2									vertUV;

out vec4								fragColor;

const float								PI = 3.1415926;

#DitherFrag

#ValueNoise

vec3 bandColor(vec3 n)
{
	float frac = acos(clamp(n.z, -1., 1.))/PI;
	float x = 1. - abs(1. - clamp(frac, 0., 1.)*2.);
	if(tileFlip != 0)
		x = 1. - x;
	float row = tileRange.x + x*(tileRange.y - tileRange.x);
	vec3 raw = textureLod(tex, vec2(fract(atan(n.y, n.x)/(2.*PI) + .5), row), 2.).rgb;
	vec3 mean = textureLod(tex, vec2(.5, (tileRange.x + tileRange.y)*.5), 6.).rgb;
	return clamp(mix(mean, airColor, .45) + (raw - mean)*2.2, vec3(.08), vec3(1.));
}

float density(vec3 local, float h, bool detail)
{
	if(h < 0. || h > 1.)
		return 0.;
	float scale = topHeight*.2;
	vec3 q = local/scale + vec3(seed*17., seed*5., spinTime*.004);
	float warp = valueNoise(q*.35 + 3.);
	float shape = valueNoise(q*vec3(.42, .42, .8) + warp*1.6);
	float towers = valueNoise(q*1.15 + warp);
	float deckA = 1. - abs(h - .2)/.1;
	float deckB = 1. - abs(h - .55)/.09;
	float deckC = (1. - abs(h - .86)/.06)*.7;
	float layer = clamp(max(deckA, max(deckB, deckC)), 0., 1.);
	float body = shape*.62 + towers*.38;
	float cloud = body + layer*.62 - .8;
	if(cloud <= 0.)
		return 0.;
	if(detail)
		cloud -= (1. - valueNoise(q*4.3 + warp*2.))*.1 + (1. - valueNoise(q*11.))*.045;
	return clamp(cloud*5.2, 0., 1.);
}

void main()
{
	vec3 d = camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y;
	float scale = length(d);
	vec3 ray = d/scale;
	float z = texture(texDepth, vertUV).r;
	float reach = z >= 1. ? topHeight*8. : min(depthP.y/(z*2. - 1. + depthP.x)*scale, topHeight*8.);

	vec3 up = normalize(eyePos);
	float eyeR = length(eyePos);
	float upness = dot(ray, up);
	float sun = max(dot(ray, sunDir), 0.);
	float sunUp = dot(up, sunDir);
	float day = smoothstep(-.18, .25, sunUp);

	vec3 skyHigh = airColor*(.22 + .5*day)*light;
	vec3 skyLow = mix(airColor*.1, airColor*.72, day)*light;
	vec3 sky = mix(skyLow, skyHigh, smoothstep(-.3, .6, upness));
	sky += sunColor*(pow(sun, 7.)*.26 + pow(sun, 220.)*.9)*day;
	sky += vec3(1., .44, .18)*exp(-sunUp*sunUp/.03)*pow(1. - abs(upness), 5.)*.4;

	vec3 scattered = vec3(0.);
	float through = 1.;
	float jitter = fract(52.9829189*fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
	float stride = topHeight*.016*(1. + jitter*.075);
	float t = stride;
	float forward = .55 + .9*pow(sun, 5.);
	for(int i=0; i<52; i++)
	{
		if(t > reach || through < .02)
			break;
		vec3 world = ray*t;
		float h = (length(eyePos + world) - seaRadius)/topHeight;
		vec3 at = eyePos + world;
		float dens = density(at, h, true)*(1. - smoothstep(reach*.55, reach, t));
		if(dens > .01)
		{
			float shade = density(at + sunDir*topHeight*.05, h + dot(sunDir, up)*.05, false);
			shade += density(at + sunDir*topHeight*.14, h + dot(sunDir, up)*.14, false)*.7;
			float sunlit = exp(-shade*2.4)*day;
			float powder = 1. - exp(-dens*3.5);
			vec3 tint = bandColor(normalize(eyePos + world));
			float depthGlow = mix(.45, 1., clamp(h*1.4, 0., 1.));
			vec3 lit = tint*(sunColor*sunlit*forward*powder*1.5 + skyHigh*1.5*depthGlow + vec3(.04));
			float haze = exp(-t/(topHeight*3.2));
			lit = mix(sky*.85, lit, haze);
			float alpha = 1. - exp(-dens*stride/(topHeight*.045));
			scattered += lit*alpha*through;
			through *= 1. - alpha;
		}
		t += stride;
		stride *= 1.075;
	}
	vec3 color = scattered + sky*through;
	float alphaOut = z >= 1. ? 1. : 1. - through*exp(-reach/(topHeight*.5));
	alphaOut *= 1. - smoothstep(.72, 1., (eyeR - seaRadius)/topHeight);
	fragColor = vec4(color + ditherNoise(), alphaOut);
}
