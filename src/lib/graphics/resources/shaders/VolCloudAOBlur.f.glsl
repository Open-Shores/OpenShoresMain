// Copyright (c) 2026 OpenShores

#version 150

uniform sampler2D						texAO;

in vec2									vertUV;

out vec4								fragColor;

uniform ivec2							blurAxis;

void main()
{
	vec2 tex = 1./vec2(textureSize(texAO, 0));
	vec4 c = texture(texAO, vertUV);
	float sum = 0., weight = 0.;
	if(blurAxis != ivec2(0))
	{
		for(int k=-2; k<=2; k++)
		{
			vec4 s = texture(texAO, vertUV + vec2(blurAxis*k)*tex);
			float dz = abs(s.a - c.a)/max(c.a, 1.);
			float w = exp(-float(k*k)/4.)*exp(-dz*dz*2000.);
			sum += s.r*w;
			weight += w;
		}
		fragColor = vec4(vec3(weight > 1e-4 ? sum/weight : 1.), c.a);
		return;
	}
	for(int y=-2; y<=2; y++)
		for(int x=-2; x<=2; x++)
		{
			vec4 s = texture(texAO, vertUV + vec2(x, y)*tex);
			float dz = abs(s.a - c.a)/max(c.a, 1.);
			float w = exp(-float(x*x + y*y)/4.)*exp(-dz*dz*2000.);
			sum += s.r*w;
			weight += w;
		}
	fragColor = vec4(vec3(weight > 1e-4 ? sum/weight : 1.), c.a);
}
