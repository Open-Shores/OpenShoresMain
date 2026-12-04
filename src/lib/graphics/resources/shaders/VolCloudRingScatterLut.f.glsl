// Copyright (c) 2026 OpenShores

#version 150

#VolCloudCommon
#VolCloudRing
#VolCloudAir
#VolCloudRingSide

uniform sampler2D						texDepth;
uniform sampler2D						texScene;
uniform sampler2D						texBlue;
uniform sampler3D						texAirLut;
uniform vec3							eyePos;
uniform float							eyeAlt;
uniform vec3							camF;
uniform vec3							camR;
uniform vec3							camU;
uniform vec2							tanHalf;
uniform vec2							depthP;
uniform float							airTopAlt;
uniform float							airFromOn;
uniform vec3							airFromRel;
uniform float							airFromAlt;
uniform vec3							lutUp;
uniform vec3							lutE;
uniform vec3							lutN;
uniform float							lutHorizon;
uniform vec3							lutSize;

in vec2									vertUV;

out vec4								fragColor;

bool hitCylinderAt(vec3 o, float oAlt, vec3 d, float alt, out float t0, out float t1)
{
	float a = dot(d.xz, d.xz);
	if(a < 1e-8)
		return false;
	float b = o.x*d.x + (o.z - ringR)*d.z;
	float c = (alt - oAlt)*(2.*ringR - oAlt - alt);
	float disc = b*b - a*c;
	if(disc <= 0.)
		return false;
	float s = sqrt(disc);
	float q = -(b + (b >= 0. ? s : -s));
	float r0 = q/a, r1 = c/q;
	t0 = min(r0, r1);
	t1 = max(r0, r1);
	return true;
}

float ringRayEnd(vec3 o, float oAlt, vec3 d, float end)
{
	if(abs(d.y) > 1e-5)
	{
		float wall = ((d.y > 0. ? ringBandY : -ringBandY)*.5 - o.y)/d.y;
		if(wall > 0.)
			end = min(end, wall);
	}
	float f0, f1;
	if(hitCylinderAt(o, oAlt, d, 0., f0, f1))
		end = min(end, f1);
	return end;
}

void main()
{
	const float HALF_PI = 1.5707963;
	vec3 d = normalize(camF + camR*(vertUV.x*2. - 1.)*tanHalf.x + camU*(vertUV.y*2. - 1.)*tanHalf.y);
	float z = texture(texDepth, vertUV).r;
	float end = 1e9;
	if(z < 1.)
		end = depthP.y/(z*2. - 1. + depthP.x)/dot(d, camF);
	if(end > 150000.)
		end = 1e9;
	end = ringRayEnd(eyePos, eyeAlt, d, end);
	vec3 o = eyePos;
	float oAlt = eyeAlt;
	if(airFromOn > .5)
	{
		vec3 rel = d*end - airFromRel;
		end = max(length(rel), 1e-3);
		d = rel/end;
		o = eyePos + airFromRel;
		oAlt = airFromAlt;
	}
	float tEnd = ringRayEnd(o, oAlt, d, 1e9);
	end = min(end, tEnd);
	float first = tEnd, a1 = 1e30, a0, b1;
	if(hitCylinderAt(o, oAlt, d, airTopAlt, a0, b1) && b1 > 0.)
	{
		first = min(max(a0, 0.), tEnd);
		a1 = b1;
	}
	float u = sqrt(clamp(min(end, first)/max(first, 1e-3), 0., 1.));
	float e = asin(clamp(dot(d, lutUp), -1., 1.));
	float v = e < lutHorizon ? .5 - .5*sqrt(max((lutHorizon - e)/(lutHorizon + HALF_PI), 0.)) :
			.5 + .5*sqrt(max((e - lutHorizon)/(HALF_PI - lutHorizon), 0.));
	v = clamp(v, .5/lutSize.y, 1. - .5/lutSize.y);
	vec4 a = texture(texAirLut, vec3(atan(dot(d, lutN), dot(d, lutE))*.15915494, v, (u*(lutSize.z - 1.) + .5)/lutSize.z));
	float od = a.a*airH;
	vec3 sc = a.rgb;
	float blue = texelFetch(texBlue, ivec2(gl_FragCoord.xy) & 63, 0).r;
	if(a1 < end)
		sc += airSpan(o, d, a1, end, 4, fract(blue + .5), od);
	sc += airRest(o, d, od);
	vec3 T = airViewT(od);
	vec3 src = texture(texScene, vertUV).rgb;
	if(z < 1.)
		src = src*(1. + airLift*40.) + airLift*vec3(.024, .027, .034);
	vec3 col = mix(src, airOccluded(src, vertUV)*T + airTone(sc), airStrength);
	fragColor = vec4(col + (blue - .5)/255., 1.);
}
