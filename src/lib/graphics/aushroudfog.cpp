// Copyright (c) 2026 OpenShores

#include "aushroudfog.h"
#include "auexpprogram.h"
#include "augleffects.h"
#include <QOpenGLContext>

void AuGLSLHoldSource(bool hold);

namespace
{
const float ShroudFogColor[3] = { .055f, .02f, .1f };
const float ShroudSkyAlpha[6] = { 0.f, .3f, .5f, .72f, .84f, .92f };
const float ShroudLayerAlpha[6] = { 0.f, .06f, .12f, .2f, .27f, .34f };
const int ShroudLayerCount = 3;
const double ShroudLayerFeet[ShroudLayerCount] = { 3000., 60000., 1200000. };
const float ShroudGrade[6] = { 1.f, .96f, .9f, .82f, .74f, .66f };
const float ShroudGradeExp[6] = { 1.f, .9f, .8f, .66f, .54f, .44f };
const float ShroudGradeTint[3] = { .9f, .82f, 1.f };

struct ShroudFogState
{
	ShroudFogState()
	{
		built = false;
		failed = false;
		vao = 0;
		context = 0;
		level = 0;
		fade = 0.f;
	}

	bool								built;
	bool								failed;
	AuExpProgram						program;
	GLuint								vao;
	QOpenGLContext*						context;
	int									level;
	float								fade;
};

ShroudFogState& ShroudFog()
{
	static ShroudFogState s;
	return s;
}

class ShroudFogKeep
{
	AuGLEffects&						m_RE;
	GLint								m_Program;
	GLint								m_VAO;
	GLint								m_SrcRGB;
	GLint								m_DstRGB;
	GLint								m_SrcA;
	GLint								m_DstA;
	GLint								m_EqRGB;
	GLint								m_EqA;
	GLint								m_DepthFunc;
	GLfloat								m_BlendColor[4];
	GLboolean							m_DepthMask;
	GLboolean							m_Blend;
	GLboolean							m_DepthTest;
	GLboolean							m_Cull;
	GLboolean							m_Stencil;

public:
	ShroudFogKeep(AuGLEffects& re) : m_RE(re)
	{
		re.glGetIntegerv(GL_CURRENT_PROGRAM, &m_Program);
		re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_VAO);
		re.glGetIntegerv(GL_BLEND_SRC_RGB, &m_SrcRGB);
		re.glGetIntegerv(GL_BLEND_DST_RGB, &m_DstRGB);
		re.glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_SrcA);
		re.glGetIntegerv(GL_BLEND_DST_ALPHA, &m_DstA);
		re.glGetIntegerv(GL_BLEND_EQUATION_RGB, &m_EqRGB);
		re.glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &m_EqA);
		re.glGetIntegerv(GL_DEPTH_FUNC, &m_DepthFunc);
		re.glGetFloatv(GL_BLEND_COLOR, m_BlendColor);
		re.glGetBooleanv(GL_DEPTH_WRITEMASK, &m_DepthMask);
		m_Blend = re.glIsEnabled(GL_BLEND);
		m_DepthTest = re.glIsEnabled(GL_DEPTH_TEST);
		m_Cull = re.glIsEnabled(GL_CULL_FACE);
		m_Stencil = re.glIsEnabled(GL_STENCIL_TEST);
		re.glEnable(GL_BLEND);
		re.glBlendEquation(GL_FUNC_ADD);
		re.glDisable(GL_CULL_FACE);
		re.glDisable(GL_STENCIL_TEST);
		re.glDepthMask(GL_FALSE);
	}

	~ShroudFogKeep()
	{
		m_RE.glUseProgram(m_Program);
		m_RE.glBindVertexArray(m_VAO);
		m_RE.glBlendFuncSeparate(m_SrcRGB, m_DstRGB, m_SrcA, m_DstA);
		m_RE.glBlendEquationSeparate(m_EqRGB, m_EqA);
		m_RE.glBlendColor(m_BlendColor[0], m_BlendColor[1], m_BlendColor[2], m_BlendColor[3]);
		m_RE.glDepthFunc(m_DepthFunc);
		m_RE.glDepthMask(m_DepthMask);
		if(m_Blend)
			m_RE.glEnable(GL_BLEND);
		else
			m_RE.glDisable(GL_BLEND);
		if(m_DepthTest)
			m_RE.glEnable(GL_DEPTH_TEST);
		else
			m_RE.glDisable(GL_DEPTH_TEST);
		if(m_Cull)
			m_RE.glEnable(GL_CULL_FACE);
		else
			m_RE.glDisable(GL_CULL_FACE);
		if(m_Stencil)
			m_RE.glEnable(GL_STENCIL_TEST);
		else
			m_RE.glDisable(GL_STENCIL_TEST);
	}
};

bool ShroudFogReady(AuGLEffects& re)
{
	ShroudFogState& s = ShroudFog();
	QOpenGLContext* context = QOpenGLContext::currentContext();
	if(!context)
		return false;
	if(s.context != context)
	{
		s.context = context;
		s.built = false;
		s.failed = false;
		s.vao = 0;
		s.program = AuExpProgram();
	}
	if(s.failed)
		return false;
	if(s.built)
		return true;
	s.built = true;
	GLint program = 0, vao = 0;
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	QString why;
	AuGLSLHoldSource(true);
	bool ok = s.program.Build(re, "ShroudFog.v", "ShroudFog.f", 0, 0, why);
	AuGLSLHoldSource(false);
	if(ok)
		re.glGenVertexArrays(1, &s.vao);
	re.glUseProgram(program);
	re.glBindVertexArray(vao);
	if(!ok || !s.vao)
	{
		s.failed = true;
		qWarning("AuShroudFog::Build failed, no Shroud fog: %s", qPrintable(why));
	}
	return !s.failed;
}

void ShroudFogDraw(AuGLEffects& re, float depth, float r, float g, float b, float a)
{
	ShroudFogState& s = ShroudFog();
	s.program.Use();
	s.program.U1f("fogDepth", depth);
	s.program.U4f("fogColor", r, g, b, a);
	re.glBindVertexArray(s.vao);
	re.glDrawArrays(GL_TRIANGLES, 0, 3);
}
}

void AuShroudFog::SetFrame(int level, float fade)
{
	ShroudFogState& s = ShroudFog();
	s.level = level < 0 ? 0 : level > 5 ? 5 : level;
	s.fade = fade < 0.f ? 0.f : fade > 1.f ? 1.f : fade;
}

void AuShroudFog::DrawSky(AuGLEffects& re)
{
	ShroudFogState& s = ShroudFog();
	if(s.level <= 0 || s.fade <= 0.f || !ShroudFogReady(re))
		return;
	ShroudFogKeep keep(re);
	re.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	re.glDisable(GL_DEPTH_TEST);
	ShroudFogDraw(re, 0.f, ShroudFogColor[0], ShroudFogColor[1], ShroudFogColor[2], ShroudSkyAlpha[s.level]*s.fade);
}

void AuShroudFog::DrawLayers(AuGLEffects& re, const AuMatrix4x4& projection)
{
	ShroudFogState& s = ShroudFog();
	if(s.level <= 0 || s.fade <= 0.f || projection[11] > -.5 || !ShroudFogReady(re))
		return;
	ShroudFogKeep keep(re);
	re.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	re.glEnable(GL_DEPTH_TEST);
	re.glDepthFunc(GL_LESS);
	float a = ShroudLayerAlpha[s.level]*s.fade;
	for(int i=0; i<ShroudLayerCount; i++)
	{
		double ndc = projection[14]/ShroudLayerFeet[i] - projection[10];
		if(ndc <= -1. || ndc >= .99998)
			continue;
		ShroudFogDraw(re, (float)ndc, ShroudFogColor[0], ShroudFogColor[1], ShroudFogColor[2], a);
	}
}

void AuShroudFog::DrawGrade(AuGLEffects& re, bool exp)
{
	ShroudFogState& s = ShroudFog();
	int level = s.level;
	float fade = s.fade;
	s.level = 0;
	s.fade = 0.f;
	if(level <= 0 || fade <= 0.f || !ShroudFogReady(re))
		return;
	float k = 1.f - (1.f - (exp ? ShroudGradeExp : ShroudGrade)[level])*fade;
	float t = fade*level/5.f;
	ShroudFogKeep keep(re);
	re.glDisable(GL_DEPTH_TEST);
	re.glBlendColor(k*(1.f - (1.f - ShroudGradeTint[0])*t), k*(1.f - (1.f - ShroudGradeTint[1])*t),
			k*(1.f - (1.f - ShroudGradeTint[2])*t), 1.f);
	re.glBlendFuncSeparate(GL_ONE, GL_CONSTANT_COLOR, GL_ZERO, GL_ONE);
	float add = (1.f - k)*.5f;
	ShroudFogDraw(re, 0.f, ShroudFogColor[0]*add, ShroudFogColor[1]*add, ShroudFogColor[2]*add, 1.f);
}
