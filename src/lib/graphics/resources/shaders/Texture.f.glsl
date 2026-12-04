//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: Texture.f.glsl,v 1.3 2015/08/01 00:08:17 daveh Exp $
// Copyright (c) 2026 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#version 150

uniform vec4							color;					// Color used to modulate texture.
uniform sampler2D						tex;					// Texture.

in vec2									vertTexCoord;			// Incoming texture coordinate (xy)

out vec4								fragColor;				// Outgoing fragment color.

#CloakFrag

void main()
{
	float cloakE = cloakCut();
	fragColor = texture(tex, vertTexCoord) * color;
	if(cloak.x > 0. && cloak.w > 0.)
		fragColor.rgb = cloakColor(fragColor.rgb, cloakE);
}
