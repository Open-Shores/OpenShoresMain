//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: AtmosphereRingworld.f.glsl,v 1.3 2015/08/01 00:08:17 daveh Exp $
// Copyright (c) 2026 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#version 150

in vec4									vertColor;				// Incoming fragment color interpolated from the vertex color.

out vec4								fragColor;				// Outgoing fragment color.

#DitherFrag

void main()
{
	fragColor = vertColor;
	fragColor.rgb += ditherNoise()/max(fragColor.a, .1);
	fragColor.a += ditherNoise().r*.5;
}
