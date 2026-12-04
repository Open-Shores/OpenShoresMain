// Copyright (c) 2026 OpenShores

#version 150

uniform sampler3D						texVolume;
uniform mat4							faceModel;
uniform vec3							boxMin;
uniform vec3							boxMax;
uniform vec3							emitGain;
uniform float							absorbGain;
uniform int								volSteps;

in vec2									vertUV;

out vec4								fragColor;

void main()
{
	vec3 dir = normalize((transpose(faceModel)*vec4(vertUV*2. - 1., -1., 0.)).xyz);
	vec3 inv = 1./dir;
	vec3 t0 = boxMin*inv;
	vec3 t1 = boxMax*inv;
	vec3 tmin = min(t0, t1);
	vec3 tmax = max(t0, t1);
	float tn = max(max(tmin.x, tmin.y), max(tmin.z, 0.));
	float tf = min(min(tmax.x, tmax.y), tmax.z);
	if(tf <= tn)
	{
		fragColor = vec4(0., 0., 0., 1.);
		return;
	}
	int steps = max(volSteps, 16);
	float dt = (tf - tn)/float(steps);
	float jitter = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233)))*43758.5453);
	vec3 size = boxMax - boxMin;
	vec3 light = vec3(0.);
	float trans = 1.;
	for(int i=0; i<steps; i++)
	{
		vec3 p = (tn + (float(i) + jitter)*dt)*dir;
		vec4 v = texture(texVolume, (p - boxMin)/size);
		light += trans*v.rgb*emitGain*dt;
		trans *= exp(-v.a*absorbGain*dt);
		if(trans < .005)
			break;
	}
	float n = fract(52.9829189*fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
	fragColor = vec4(max(light + vec3((n - .5)/255.), 0.), trans);
}
