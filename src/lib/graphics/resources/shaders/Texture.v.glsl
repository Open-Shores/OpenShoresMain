//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: Texture.v.glsl,v 1.4 2016/09/09 00:16:59 daveh Exp $
// Copyright (c) 2026 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#version 150

uniform mat4							pmv;					// Projection model view matrix.

in vec3									position;				// Incoming vertex location.
in vec2									texCoord;				// Incoming texture coordinate(xy)

out vec2								vertTexCoord;			// Outgoing texture coordinate(xy)

uniform mat4							cloakObj;
out vec4								vertCloakP;

void main()
{
	gl_Position = pmv * vec4(position,1);	// Calculate homogeneous vertex position using projection and model view matrices.
	vertCloakP = vec4((cloakObj * vec4(position, 1)).xyz, 0.);
	vertTexCoord = texCoord;			// Pass unmodified texture coordinate to the fragment shader.
}
