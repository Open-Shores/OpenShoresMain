// Copyright (c) 2026 OpenShores

#version 150

#VolCloudCommon

uniform int								face;
uniform float							size;
uniform float							texelFeet;

out vec4								fragColor;

void main()
{
	vec2 st = gl_FragCoord.xy/size*2. - 1.;
	float sc = st.x, tc = st.y;
	vec3 d;
	if(face == 0)
		d = vec3(1., -tc, -sc);
	else if(face == 1)
		d = vec3(-1., -tc, sc);
	else if(face == 2)
		d = vec3(sc, 1., tc);
	else if(face == 3)
		d = vec3(sc, -1., -tc);
	else if(face == 4)
		d = vec3(sc, -tc, 1.);
	else
		d = vec3(-sc, -tc, -1.);
	vec3 unit = normalize(d);
	wxFootFeet = texelFeet;
	wxNoiseLift = 0.;
	Column c = cloudColumn(unit, .7, -9.);
	fragColor = vec4(clamp(c.top/2.5, 0., 1.), clamp(c.base/.04, 0., 1.), 0., 1.);
}
