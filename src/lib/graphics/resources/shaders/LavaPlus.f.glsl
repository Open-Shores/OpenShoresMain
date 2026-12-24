// Copyright (c) 2026 OpenShores

#version 150
#ExpLight

uniform sampler2D						tex;
uniform sampler2D						texDepth;
uniform vec4							viewRect;
uniform vec2							depthP;
uniform vec3							eyeLocal;
uniform vec3							sunPos[3];
uniform vec3							sunCol[3];
uniform float							sunAtten[3];
uniform float							ambient;
uniform float							fogDensity;
uniform vec3							fogColor;
uniform float							waveTime;
uniform vec3							flowOffset;

in vec3									vertPos;
in vec3									vertView;

out vec4								fragColor;

#ValueNoise

float layeredNoise(vec3 q)
{
	return valueNoise(q)*.55 + valueNoise(q*2.03 + 3.1)*.3 + valueNoise(q*4.1 + 7.7)*.15;
}

void main()
{
	vec3 P = vertPos;
	vec3 up = normalize(P);
	float zLava = -vertView.z;
	vec2 uv = (gl_FragCoord.xy - viewRect.xy)/viewRect.zw;
	float zScene = depthP.y/(texture(texDepth, uv).r*2. - 1. + depthP.x);
	float depth = max(zScene - zLava, 0.)*length(vertView)/max(zLava, .001)*max(dot(up, normalize(eyeLocal - P)), .05);
	float detail = 1. - smoothstep(2500., 14000., zLava);

	vec3 q = P - flowOffset*.35;
	float large = layeredNoise(q*.011);
	float small = layeredNoise(q*.06);
	float veins = 1. - smoothstep(.015, .075, abs(large - .5) + (small - .5)*.09);
	float fine = 1. - smoothstep(.01, .05, abs(small - .5));
	float shore = 1. - smoothstep(0., 7. + small*7., depth);
	float hot = clamp(max(veins, fine*.55) + shore*.8, 0., 1.);
	hot *= .82 + .18*sin(waveTime*.7 + large*24.);

	vec3 lit = vec3(ambient);
	for(int i=0; i<3; i++)
	{
		vec3 toSun = sunPos[i] - P;
		float d = length(toSun);
		if(sunAtten[i] > 0.)
			lit += sunCol[i]*max(dot(toSun/d, up), 0.)/(sunAtten[i]*d*d);
	}
#ifdef EXP_LIGHT
	vec3 expFillL = expGroundA.rgb + expSkySH[0].rgb*.282095 + vec3(expGroundB.w);
	lit = mix(lit, expEncode(max(lit - vec3(ambient), vec3(0.)) + expFillL), expGroundA.w);
#endif
	vec3 crust = vec3(.075, .058, .052)*(.55 + small)*min(lit, vec3(1.));
	vec3 glow = mix(vec3(.95, .2, .03), vec3(1., .78, .24), hot*hot)*(.45 + hot*.85);
#ifdef EXP_LIGHT
	glow = expGlowLocked(glow);
#endif
	vec3 close = mix(crust, glow, smoothstep(.08, .5, hot));
	vec3 molten = texture(tex, fract(P.xy/900.)).rgb;
#ifdef EXP_LIGHT
	vec3 color = mix(expGlowLocked(molten*molten*vec3(2.2, 1.6, 1.2)), close, detail);
#else
	vec3 color = mix(molten*molten*vec3(2.2, 1.6, 1.2), close, detail);
#endif

	float fog = zLava*fogDensity;
	color = mix(color, fogColor, (1. - clamp(1./exp(fog*fog), 0., 1.))*.75);
	fragColor = vec4(min(color, vec3(1.)), 1.);
}
