// Copyright (c) 2026 OpenShores

#version 150

uniform mat4							pm;
uniform vec3							wScale;
uniform int								wShape;
uniform float							wTime;
uniform float							wSwirl;
uniform float							wSpin;
uniform float							wArms;
uniform float							wInflow;
uniform float							pxScale;
uniform float							sizeFeet;

out float								vertAlpha;

float hash(float n)
{
	return fract(sin(n*12.9898 + 4.1)*43758.5453);
}

float rf(float z)
{
	return 1.5 + 5.6*exp(-(z + 1.5)/2.2);
}

float discZ(float r)
{
	return -1. + 2.2*exp(-(r - 1.2)/1.6);
}

void main()
{
	float id = float(gl_VertexID);
	const float life = 4.2;
	float ph = fract(hash(id) + wTime/life);
	float u = wInflow > .5 ? ph : 1. - ph;
	float a = hash(id + 7.)*6.2832;
	float j = hash(id + 3.);
	float k = hash(id + 11.);
	vec3 p;
	if(wShape == 1)
	{
		float th = a + wSpin*(u*11.*wSwirl + wTime*.25*wSwirl);
		float r, z;
		if(u < .72)
		{
			r = 8.6 - 7.4*pow(u/.72, .85);
			z = discZ(r) + (j - .5)*.25;
		}
		else
		{
			r = 1.15*(.9 + .2*j);
			z = discZ(1.2) + (u - .72)/.28*5.5;
		}
		p = vec3(cos(th)*r, sin(th)*r, z);
	}
	else
	{
		float z = -1.9 + 9.5*pow(u, .8);
		float R = rf(z)*(.9 + .16*j);
		float a0 = a;
		float flow = u*7.5*wSwirl;
		if(wShape == 2)
		{
			float sect = 6.2832/max(wArms, 1.);
			a0 = floor(a/sect + .5)*sect + 1.9*log(R) + (j - .5)*.25;
			flow = 0.;
		}
		float th = a0 + wSpin*(flow + wTime*.25*wSwirl);
		p = vec3(cos(th)*R, sin(th)*R, z);
	}
	gl_Position = pm*vec4(p*wScale, 1.);
	gl_PointSize = clamp(sizeFeet*pxScale/max(gl_Position.w, 1.), 1., 40.);
	vertAlpha = min(1., ph*5.)*min(1., (1. - ph)*5.)*(.45 + .55*k);
}
