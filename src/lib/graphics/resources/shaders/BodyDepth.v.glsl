// Copyright (c) 2026 OpenShores

#version 150

#define MaxBones 61

uniform mat4							mv;
uniform mat4							p;
uniform mat4							bM[MaxBones];

in vec3									position;
in vec4									boneIndex;
in vec4									boneWeight;

uniform mat4							cloakEye;
out vec4								vertCloakP;

void main()
{
	vec4 netPosition = vec4(0,0,0,0);
	for(int ib=0; ib<4; ib++)
	{
		if(boneWeight[ib] != 0)
		{
			int index = int(boneIndex[ib]);
			netPosition += boneWeight[ib] * (bM[index] * vec4(position,1));
		}
	}

	vec4 eyeP = mv * netPosition;
	vertCloakP = vec4((cloakEye * eyeP).xyz, 0.);
	gl_Position = p * eyeP;
}
