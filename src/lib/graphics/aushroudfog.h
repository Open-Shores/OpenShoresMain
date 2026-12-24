// Copyright (c) 2026 OpenShores

#ifndef AuShroudFog_H
#define AuShroudFog_H

#include "auglsl.h"
#include "aumatrix4x4.h"

class AuGLEffects;

class AUGL_DLL AuShroudFog
{
public:
	static void SetFrame(int level, float fade);
	static void DrawSky(AuGLEffects& re);
	static void DrawLayers(AuGLEffects& re, const AuMatrix4x4& projection);
	static void DrawGrade(AuGLEffects& re, bool exp);
};

#endif
