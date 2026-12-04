//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: Globe.f.glsl,v 1.2 2016/08/05 20:09:31 daveh Exp $
// Copyright (c) 2026 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#version 150

uniform sampler2D						texLookup;				// 1D lookup table of terrain tile indices by altitude
uniform sampler2D						texSnow;				// Snow texture.
uniform sampler2D						texTerrain[5];			// Texture palette for terrain.

#LandFrag
#TerrainLook

in vec4									vertTexCoordAltSnow;	// Incoming texture coordinate(xy), altitude(z), snow(w)

out vec4								fragColor;				// Outgoing fragment color.

void main()
{
	// The texLookup texture is only 1 pixel tall. It is created with GL_NEAREST so pixel values are not interpolated.
	// The texTerrain texture is a palette of tiles that is 16 rows by 4 columns.
	// The TERTEX_TYPE is the red value of the lookup texture, at the interpolated altitude.
	// Determine the starting terrain subtile texture coordinate based on the altitude of this fragment.
	float teralt = clamp(vertTexCoordAltSnow.z, 0., 1023./1024.);	// Terrain altitude.

	vec2 terCoord1 = vertTexCoordAltSnow.xy/30.;			// Bigger pattern size.
	vec3 terN;
	fragColor = vec4(terrainLook(vertTexCoordAltSnow.xy, teralt, vec3(0.), vec3(0., 0., 1.), false, terN),
			terAlpha(vertTexCoordAltSnow.xy));
	fragColor.rgb = terShallows(fragColor.rgb, vertTexCoordAltSnow.z, vertTexCoordAltSnow.xy);

	// Snow
	{
		vec4 snowColor = texture(texSnow, terCoord1);

		// Combine snow with terrain color.
		fragColor = mix(fragColor, snowColor, vertTexCoordAltSnow.w);
	}
}
