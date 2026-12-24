// Copyright (c) 2026 OpenShores

#ifndef AuExpParticles_H
#define AuExpParticles_H

#include "auglsl.h"
#include "aumatrix4x4.h"

class AuGLEffects;

class AUGL_DLL AuExpParticles
{
public:
	static bool Usable();
	static void Draw(AuGLEffects& re, const AuMatrix4x4& projection, const AuMatrix4x4& model, int level, GLuint smokeTex,
			bool interior, quintptr frameKey);
};

#endif
