// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texProfile;
uniform float							inner;
uniform float							outer;
uniform float							planetRadius;
uniform float							seed;
uniform float							ringTime;
uniform int								ringKind;
uniform int								ringEvent;
uniform vec3							eyeLocal;
uniform vec3							sunDir;
uniform vec3							sunColor;
uniform vec3							airColor;
uniform float							ambient;

in vec3									vertPos;

out vec4								fragColor;

#ValueNoise

void main()
{
	vec3 ray = normalize(vertPos - eyeLocal);
	if(abs(ray.z) < 1e-6)
		discard;
	float t = -eyeLocal.z/ray.z;
	if(t < 0.)
		discard;
	vec3 P = eyeLocal + ray*t;
	float radius = length(P.xy);
	float angle = atan(P.y, P.x);
	float width = outer - inner;
	float x = (radius - inner)/width;
	x += sin(angle*38. + ringTime*.002 + seed*40.)*.0016 + sin(angle*11. - ringTime*.0013)*.0011;
	if(x <= 0. || x >= 1.)
		discard;

	vec4 profile = texture(texProfile, vec2(x, .5));
	float density = profile.a;

	float wide = valueNoise(vec3(cos(angle)*6., sin(angle)*6., x*40.) + seed*23.);
	density *= .88 + .24*wide;

	float step_x = fwidth(x);
	float lines = 0.;
	float tone = 0.;
	float frequency = 1400.;
	float weight = .34;
	for(int i=0; i<5; i++)
	{
		float show = 1. - smoothstep(.2, .8, step_x*frequency);
		if(show > 0.)
		{
			float n = valueNoise(vec3(x*frequency, seed*37. + float(i)*3.1, 2.)) - .5;
			lines += n*weight*show;
			tone += n*weight*.6*show;
		}
		frequency *= 3.1;
		weight *= .82;
	}
	density *= clamp(1. + lines*1.5, .15, 1.6);
	float streaks = valueNoise(vec3(x*420., cos(angle)*26. + seed*9., sin(angle)*26. - seed*5.)) - .5;
	density *= 1. + streaks*.22*(1. - smoothstep(.2, .8, step_x*420.));

	float lod = log2(max(t, 2000.)/2000.);
	float tier = floor(lod);
	float blend = lod - tier;
	float s0 = 900.*pow(2., tier);
	float fine = mix(valueNoise(P/s0), valueNoise(P/(s0*2.) + 5.), blend);
	float grain = 1. - smoothstep(width*.015, width*.09, t);
	density *= mix(1., .55 + .9*fine, grain);
	density *= mix(.3, 1., smoothstep(14000., 300000., t));

	vec3 base = ringKind == 1 ? vec3(.82, .88, .96) : ringKind == 2 ? vec3(.56, .34, .21) : vec3(.46, .41, .36);
	base *= profile.rgb*2.*(1. + tone*.8);

	float toPlanet = dot(P, sunDir);
	float shade = 1.;
	if(toPlanet < 0.)
		shade = smoothstep(planetRadius*.965, planetRadius*1.035, length(cross(P, sunDir)));

	float back = pow(max(dot(ray, sunDir), 0.), 7.);
	float lit = (.3 + .55*abs(sunDir.z) + 1.1*back*(1. - density*.6))*shade;
	vec3 color = base*(sunColor*lit + vec3(ambient)*.5);

	if(ringKind == 1 && t < 800000.)
	{
		float spark = hash3(floor(P/(t*.0014 + 40.)) + floor(ringTime*.7));
		color += sunColor*smoothstep(.985, 1., spark)*shade*(1. - smoothstep(200000., 800000., t));
	}

	if(ringEvent == 1)
	{
		float a = angle - (seed*6.2831853 + ringTime*.0004);
		a -= 6.2831853*floor(a/6.2831853 + .5);
		float cloud = exp(-a*a/.03)*exp(-(x - .5)*(x - .5)/.02);
		density = max(density, cloud*.8*(.6 + .6*wide));
		color = mix(color, vec3(.95, .82, .62)*(sunColor*.7 + vec3(ambient))*shade, cloud);
	}
	else if(ringEvent == 2)
	{
		float a = angle - (seed*6.2831853 + ringTime*.0011);
		a -= 6.2831853*floor(a/6.2831853 + .5);
		float along = a > 0. ? exp(-a*2.1) : exp(a*70.);
		float spreadOut = .004 + max(a, 0.)*.03;
		float offset = (x - .62)/spreadOut;
		float tail = along*(exp(-offset*offset)*.75 + exp(-offset*offset*.08)*.25)*(.004/spreadOut + .35);
		color += vec3(.72, .9, 1.)*tail*(1.1 + .5*wide);
		density = max(density, tail*.8);
	}
	else if(ringEvent == 3)
	{
		float glow = pow(wide, 3.)*(.6 + .4*sin(x*90. + ringTime*.01));
		color += airColor*glow*.5*density;
	}

	fragColor = vec4(color, clamp(density*1.35, 0., .985));
}
