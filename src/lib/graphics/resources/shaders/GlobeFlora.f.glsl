//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: GlobeFlora.f.glsl,v 1.4 2016/08/09 21:38:22 build Exp $
// Copyright (c) 2026 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#version 150

uniform sampler2D						texGrass;				// Grass texture.
uniform sampler2D						texLookup;				// 1D lookup table of terrain tile indices by altitude
uniform sampler2D						texSnow;				// Snow texture.
uniform sampler2D						texTerrain[5];			// Texture palette for terrain.

#LandFrag
#TerrainLook

in vec4									vertTexCoordAltVeg;		// Incoming texture coordinate(xy), altitude(z), veg density(w)
in float								vertSnow;				// Snow coverage

out vec4								fragColor;				// Outgoing fragment color.

void main()
{
	// The texLookup texture is only 1 pixel tall. It is created with GL_NEAREST so pixel values are not interpolated.
	// The texTerrain texture is a palette of tiles that is 16 rows by 4 columns.
	// The TERTEX_TYPE is the red value of the lookup texture, at the interpolated altitude.
	// Determine the starting terrain subtile texture coordinate based on the altitude of this fragment.
	float teralt = clamp(vertTexCoordAltVeg.z, 0., 1023./1024.);	// Terrain altitude.

	vec2 terCoord1 = vertTexCoordAltVeg.xy/30.;			// Bigger pattern size.
	vec3 terN;
	fragColor = vec4(terrainLook(vertTexCoordAltVeg.xy, teralt, vec3(0.), vec3(0., 0., 1.), false, terN),
			terAlpha(vertTexCoordAltVeg.xy));
	fragColor.rgb = terShallows(fragColor.rgb, vertTexCoordAltVeg.z, vertTexCoordAltVeg.xy);

	// Vegetation
	// The .125 here matches the 1/8 in DaWorldGlobe::CreateGrass.
	float grassFade = terLook.w > 0. ? smoothstep(.08, .22, vertTexCoordAltVeg.w) : float(vertTexCoordAltVeg.w >= .125f);
	if(grassFade > 0.)
	{
		vec2 grassCoord1 = vertTexCoordAltVeg.xy/(17*30);
		vec2 grassCoord2 = vertTexCoordAltVeg.xy/30;
		vec4 grassColor1 = terGrass(texGrass, grassCoord1, 1.);
		vec4 grassColor2 = terGrass(texGrass, grassCoord2, 2.);
		vec4 grassColor = mix(grassColor1, grassColor2, .5);
		fragColor = vec4(mix(fragColor.rgb, grassColor.rgb, min(grassColor.a*1.5,1)*grassFade), fragColor.a);
	}

	// Snow
	{
		vec4 snowColor = texture(texSnow, terCoord1);

		// Combine snow with terrain color.
		fragColor = mix(fragColor, snowColor, vertSnow);
	}
}
