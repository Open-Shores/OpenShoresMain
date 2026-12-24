// Copyright (c) 2026 OpenShores

#include "auexppost.h"
#include "augleffects.h"
#include <QDebug>
#include <math.h>
#include <string.h>

void AuGLSLHoldSource(bool hold);
extern QHash<QString, QByteArray> s_GLSLProgramSrc;

static const float ExpSceneGain = 1.f;
static const float ExpInMax = 100.f;
static const float ExpEvMin = -16.f;
static const float ExpEvMax = 5.f;
static const float ExpSkyCap = 1.f;
static const float ExpVignette = .45f;
static const float ExpFlareK = .0015f;
static const float ExpFlareThreshold = 8.f;
static const double ExpSunRadiance = 400.;
static const double ExpSunCap = 20000.;
static const float ExpHistTarget = .3f;
static const float ExpHistDark = .8f;
static const float ExpHistFloor = .000012f;
static const float ExpHistHiSurface = .003f;
static const float ExpHistHiSun = .1f;
static const float ExpHistHiLevel = 1.6f;
static const float ExpVeilMax = .03f;
static const float ExpStreakKnee = .3f;
static const float ExpLocalK = .4f;
static const float ExpLocalCap = 2.f;
static const float ExpPsfWeight[8] = { 1.f, .8f, .68f, .6f, .5f, .2f, .06f, .015f };
static const float ExpPsfMix = .1f;
static const float ExpStreakK = .1f;
static const float ExpStreakWidth = 12.f;
static const float ExpStreakThreshold = 3.f;
static const float ExpStreakCap = 50.f;
static const float ExpStreakFalloff = .5f;
static const float ExpStreakPower = 1.7f;

static QByteArray ExpVersionLine()
{
	int v = GLMajorVersion == 3 && GLMinorVersion < 3 ? 130 + GLMinorVersion*10 : GLMajorVersion*100 + GLMinorVersion*10;
	return QByteArray("#version ") + QByteArray::number(v);
}

int AuExpPost::s_BloomPercent = 100;
int AuExpPost::s_AutoExposure = 1;
int AuExpPost::s_Grain = 1;
int AuExpPost::s_ToneMap = 0;
int AuExpPost::s_Flare = 1;
bool AuExpPost::s_SunActive = false;
float AuExpPost::s_ViewH = 0.f;
GLuint AuExpPost::s_AdaptTex = 0;
int AuExpPost::s_FrameNo = 0;
bool AuExpPost::s_Hold = false;
int AuExpPost::s_SunCount = 0;
float AuExpPost::s_Sun[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
bool AuExpPost::s_Nebula = false;
float AuExpPost::s_LitExposure = 1.f;
float AuExpPost::s_ItemGlow = 1.f;
int AuExpPost::s_OccCount = 0;
float AuExpPost::s_Occ[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
bool AuExpPost::s_OccNoted = false;

AuExpPost::AuExpPost(AuGLEffects& re) : m_RE(re)
{
	m_Built = false;
	m_Failed = false;
	m_Active = false;
	m_AdaptValid = false;
	m_BlitChecked = false;
	m_BlitFailed = false;
	Program* programs[ProgramCount] = { &m_Down, &m_PsfA, &m_PsfB, &m_Gather, &m_Up, &m_Hist, &m_HistCand, &m_HistAdapt,
			&m_Tone, &m_Flare, &m_SkyDim, &m_Shafts };
	for(int i=0; i<ProgramCount; i++)
		programs[i]->id = 0;
	m_EmptyVAO = 0;
	m_W = m_H = 0;
	m_SceneFBO = m_SceneTex = m_SceneDepth = 0;
	m_BloomFBO = m_BloomTex = 0;
	m_BloomW = m_BloomH = 0;
	m_AtlasFBO[0] = m_AtlasFBO[1] = m_AtlasTex[0] = m_AtlasTex[1] = 0;
	m_AtlasW = m_AtlasH = 0;
	m_GatherFBO = m_GatherTex = 0;
	m_FlareFBO = m_FlareTex = 0;
	m_ShaftFBO = m_ShaftTex = 0;
	m_ShaftW = m_ShaftH = 0;
	m_HistFBO = m_HistTex = 0;
	m_CandFBO = m_CandTex = 0;
	m_AdaptFBO[0] = m_AdaptFBO[1] = m_AdaptTex[0] = m_AdaptTex[1] = 0;
	m_AdaptCur = 0;
	m_PsfCount = 0;
	for(int k=0; k<8; k++)
		m_PsfW[k] = 0.f;
	m_PsfSum = 1.f;
	m_PsfVeil = 0.f;
	memset(m_ARect, 0, sizeof(m_ARect));
	memset(m_BRect, 0, sizeof(m_BRect));
	m_DestFBO = 0;
	memset(m_Viewport, 0, sizeof(m_Viewport));
	m_Frame = 0;
}

AuExpPost::~AuExpPost()
{
	FreeTargets();
	Program* programs[ProgramCount] = { &m_Down, &m_PsfA, &m_PsfB, &m_Gather, &m_Up, &m_Hist, &m_HistCand, &m_HistAdapt,
			&m_Tone, &m_Flare, &m_SkyDim, &m_Shafts };
	for(int i=0; i<ProgramCount; i++)
		if(programs[i]->id)
			m_RE.glDeleteProgram(programs[i]->id);
	if(m_EmptyVAO)
		m_RE.glDeleteVertexArrays(1, &m_EmptyVAO);
}

void AuExpPost::SetSettings(int bloomPercent, int autoExposure, int grain, int toneMap, int flare)
{
	s_BloomPercent = MAX(MIN(100, bloomPercent), 0);
	s_AutoExposure = autoExposure ? 1 : 0;
	s_Grain = grain ? 1 : 0;
	s_ToneMap = toneMap == 1 ? 1 : 0;
	s_Flare = flare ? 1 : 0;
}

GLuint AuExpPost::AdaptTexture()
{
	return s_SunActive ? s_AdaptTex : 0;
}

float AuExpPost::EvMin()
{
	return ExpEvMin;
}

float AuExpPost::EvMax()
{
	return ExpEvMax;
}

bool AuExpPost::FrameActive()
{
	return s_SunActive;
}

int AuExpPost::FrameNo()
{
	return s_FrameNo;
}

void AuExpPost::SetHold(bool hold)
{
	s_Hold = hold;
}

bool AuExpPost::Held()
{
	return s_Hold;
}

void AuExpPost::SetSun(const AuMatrix4x4& projection, const AuMatrix4x4& model, int tempK)
{
	if(!s_SunActive || s_SunCount >= 2)
		return;
	const AuMatrix4x4 pm = projection*model;
	double w = pm[15];
	if(!(w > 0.))
		return;
	const float x = (float)(pm[12]/w*.5 + .5), y = (float)(pm[13]/w*.5 + .5);
	if(x < -.3f || x > 1.3f || y < -.3f || y > 1.3f)
		return;
	float t = MAX(MIN(60000.f, (float)tempK), 1000.f)/5780.f;
	s_Sun[s_SunCount*4] = x;
	s_Sun[s_SunCount*4 + 1] = y;
	s_Sun[s_SunCount*4 + 2] = MAX(MIN(4.f, t*t*t*t), .05f);
	s_Sun[s_SunCount*4 + 3] = 40.f;
	s_SunCount++;
}

void AuExpPost::SetLitExposure(float exposure)
{
	s_LitExposure = exposure > 0.f ? exposure : 1.f;
}

float AuExpPost::LitExposure()
{
	return s_LitExposure;
}

void AuExpPost::SetItemGlow(float k)
{
	s_ItemGlow = k;
}

float AuExpPost::ItemGlow()
{
	return s_ItemGlow;
}

void AuExpPost::SetNebula()
{
	if(s_SunActive)
		s_Nebula = true;
}

void AuExpPost::SetOccluders(const AuMatrix4x4& projection, const float* bodies, int count)
{
	if(!s_SunActive || s_OccNoted || !bodies)
		return;
	s_OccNoted = true;
	for(int b=0; b<count; b++)
	{
		double x = bodies[4*b], y = bodies[4*b + 1], z = bodies[4*b + 2], r = bodies[4*b + 3];
		double depth = -z;
		if(!(r > 0.) || depth <= r*1.01)
			continue;
		double cw = projection[3]*x + projection[7]*y + projection[11]*z + projection[15];
		if(!(cw > 0.))
			continue;
		double cx = projection[0]*x + projection[4]*y + projection[8]*z + projection[12];
		double cy = projection[1]*x + projection[5]*y + projection[9]*z + projection[13];
		float ry = (float)(.5*fabs(projection[5])*r/sqrt(depth*depth - r*r));
		if(ry*s_ViewH < 1.f)
			continue;
		int at = s_OccCount < 4 ? s_OccCount : 4;
		while(at > 0 && s_Occ[(at - 1)*4 + 2] < ry)
			at--;
		if(at >= 4)
			continue;
		int last = s_OccCount < 4 ? s_OccCount : 3;
		for(int i=last; i>at; i--)
			for(int k=0; k<4; k++)
				s_Occ[i*4 + k] = s_Occ[(i - 1)*4 + k];
		s_Occ[at*4] = (float)(cx/cw*.5 + .5);
		s_Occ[at*4 + 1] = (float)(cy/cw*.5 + .5);
		s_Occ[at*4 + 2] = ry;
		s_Occ[at*4 + 3] = ry*1.06f*ry*1.06f;
		if(s_OccCount < 4)
			s_OccCount++;
	}
}

float AuExpPost::SunDiscGain(double radius, double distance, double projectionY, int tempK)
{
	if(!s_SunActive || !(distance > 0.) || !(radius > 0.))
		return 1.f;
	double t = MAX(MIN(60000., (double)tempK), 1000.)/5780.;
	double radiance = MAX(MIN(ExpSunCap, ExpSunRadiance*t*t*t*t), 1.);
	double pixR = radius/distance*fabs(projectionY)*s_ViewH*.5;
	double x = MAX(MIN(1., (pixR - .75)/1.25), 0.);
	double f = x*x*(3. - 2.*x);
	return (float)(1. + (pow(radiance, 1./2.2) - 1.)*f);
}

void AuExpPost::Fail(const QString& why)
{
	if(!m_Failed)
		qWarning() << "AuExpPost::Fail" << why;
	m_Failed = true;
}

GLuint AuExpPost::CompileShader(GLenum type, const char* name)
{
	QHash<QString, QByteArray>::const_iterator it = s_GLSLProgramSrc.constFind(QString("%1.glsl").arg(name));
	if(it == s_GLSLProgramSrc.constEnd() || it->isEmpty())
	{
		Fail(QString("%1 missing").arg(name));
		return 0;
	}
	QByteArray src = qUncompress(*it);
	if(src.isEmpty())
	{
		Fail(QString("%1 unreadable").arg(name));
		return 0;
	}
	src.replace(QByteArray("#version 150"), ExpVersionLine());
	GLuint shader = m_RE.glCreateShader(type);
	const char* text = src.constData();
	m_RE.glShaderSource(shader, 1, &text, 0);
	m_RE.glCompileShader(shader);
	GLint compiled = 0;
	m_RE.glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
	if(!compiled)
	{
		GLint length = 0;
		m_RE.glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
		QByteArray log(MAX(1, length), '\0');
		m_RE.glGetShaderInfoLog(shader, log.size(), 0, log.data());
		Fail(QString("%1 compile %2").arg(name).arg(QString::fromLatin1(log.constData()).trimmed()));
		m_RE.glDeleteShader(shader);
		return 0;
	}
	return shader;
}

bool AuExpPost::BuildProgram(Program& prog, const char* vertexName, const char* fragmentName)
{
	GLuint vs = CompileShader(GL_VERTEX_SHADER, vertexName);
	GLuint fs = vs ? CompileShader(GL_FRAGMENT_SHADER, fragmentName) : 0;
	if(!vs || !fs)
	{
		if(vs)
			m_RE.glDeleteShader(vs);
		return false;
	}
	prog.id = m_RE.glCreateProgram();
	m_RE.glAttachShader(prog.id, vs);
	m_RE.glAttachShader(prog.id, fs);
	m_RE.glBindFragDataLocation(prog.id, 0, "fragColor");
	m_RE.glLinkProgram(prog.id);
	GLint linked = 0;
	m_RE.glGetProgramiv(prog.id, GL_LINK_STATUS, &linked);
	m_RE.glDetachShader(prog.id, vs);
	m_RE.glDetachShader(prog.id, fs);
	m_RE.glDeleteShader(vs);
	m_RE.glDeleteShader(fs);
	if(!linked)
	{
		Fail(QString("%1 %2 link").arg(vertexName).arg(fragmentName));
		return false;
	}
	return true;
}

bool AuExpPost::Ready()
{
	if(m_Failed)
		return false;
	if(m_Built)
		return true;
	m_Built = true;
	while(m_RE.glGetError() != GL_NO_ERROR)
		;
	GLint program = 0;
	m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	AuGLSLHoldSource(true);
	bool ok = BuildProgram(m_Down, "VolCloudQuad.v", "ExpPsfDown.f")
			&& BuildProgram(m_PsfA, "VolCloudQuad.v", "ExpPsfA.f")
			&& BuildProgram(m_PsfB, "VolCloudQuad.v", "ExpPsfB.f")
			&& BuildProgram(m_Gather, "VolCloudQuad.v", "ExpPsfGather.f")
			&& BuildProgram(m_Up, "VolCloudQuad.v", "ExpPsfUp.f")
			&& BuildProgram(m_Hist, "ExpHist.v", "ExpHist.f")
			&& BuildProgram(m_HistCand, "VolCloudQuad.v", "ExpHistCand.f")
			&& BuildProgram(m_HistAdapt, "VolCloudQuad.v", "ExpHistAdapt.f")
			&& BuildProgram(m_Tone, "ExpTone.v", "ExpTone.f")
			&& BuildProgram(m_Flare, "VolCloudQuad.v", "ExpFlare.f")
			&& BuildProgram(m_SkyDim, "ExpSkyDim.v", "ExpSkyDim.f")
			&& BuildProgram(m_Shafts, "VolCloudQuad.v", "ExpShafts.f");
	AuGLSLHoldSource(false);
	if(ok)
		m_RE.glGenVertexArrays(1, &m_EmptyVAO);
	if(ok && (!m_EmptyVAO || m_RE.glGetError() != GL_NO_ERROR))
	{
		Fail("programs");
		ok = false;
	}
	m_RE.glUseProgram(program);
	return ok && !m_Failed;
}

GLuint AuExpPost::NewTexture(int w, int h, GLenum internalFormat, GLenum filter)
{
	GLuint tex = 0;
	m_RE.glGenTextures(1, &tex);
	m_RE.glBindTexture(GL_TEXTURE_2D, tex);
	m_RE.glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, GL_RGBA, GL_FLOAT, 0);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return tex;
}

GLuint AuExpPost::NewFramebuffer(GLuint texture)
{
	GLuint fbo = 0;
	m_RE.glGenFramebuffers(1, &fbo);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
	return fbo;
}

void AuExpPost::FreeTargets()
{
	GLuint fbos[11] = { m_SceneFBO, m_BloomFBO, m_AtlasFBO[0], m_AtlasFBO[1], m_GatherFBO, m_HistFBO, m_CandFBO,
			m_AdaptFBO[0], m_AdaptFBO[1], m_FlareFBO, m_ShaftFBO };
	GLuint texs[11] = { m_SceneTex, m_BloomTex, m_AtlasTex[0], m_AtlasTex[1], m_GatherTex, m_HistTex, m_CandTex,
			m_AdaptTex[0], m_AdaptTex[1], m_FlareTex, m_ShaftTex };
	for(int i=0; i<11; i++)
	{
		if(fbos[i])
			m_RE.glDeleteFramebuffers(1, &fbos[i]);
		if(texs[i])
			m_RE.glDeleteTextures(1, &texs[i]);
	}
	if(m_SceneDepth)
		m_RE.glDeleteRenderbuffers(1, &m_SceneDepth);
	m_SceneFBO = m_SceneTex = m_SceneDepth = 0;
	m_BloomFBO = m_BloomTex = 0;
	m_AtlasFBO[0] = m_AtlasFBO[1] = m_AtlasTex[0] = m_AtlasTex[1] = 0;
	m_GatherFBO = m_GatherTex = 0;
	m_FlareFBO = m_FlareTex = 0;
	m_ShaftFBO = m_ShaftTex = 0;
	m_HistFBO = m_HistTex = 0;
	m_CandFBO = m_CandTex = 0;
	m_AdaptFBO[0] = m_AdaptFBO[1] = m_AdaptTex[0] = m_AdaptTex[1] = 0;
	m_W = m_H = 0;
	m_PsfCount = 0;
}

bool AuExpPost::Size(int w, int h)
{
	if(w == m_W && h == m_H && m_SceneFBO)
		return true;
	FreeTargets();
	GLint savedTex = 0;
	m_RE.glGetIntegerv(GL_TEXTURE_BINDING_2D, &savedTex);
	while(m_RE.glGetError() != GL_NO_ERROR)
		;

	m_PsfCount = 0;
	for(int k=0; k<6 && (w >> (k + 3)) > 2 && (h >> (k + 3)) > 2; k++)
		m_PsfCount = k + 1;
	if(m_PsfCount < 4)
	{
		m_RE.glBindTexture(GL_TEXTURE_2D, savedTex);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_DestFBO);
		return false;
	}

	m_SceneTex = NewTexture(w, h, GL_RGBA16F, GL_LINEAR);
	m_RE.glGenRenderbuffers(1, &m_SceneDepth);
	m_RE.glBindRenderbuffer(GL_RENDERBUFFER, m_SceneDepth);
	m_RE.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
	m_SceneFBO = NewFramebuffer(m_SceneTex);
	m_RE.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_SceneDepth);
	bool ok = m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

	m_BloomW = MAX(w/2, 1);
	m_BloomH = MAX(h/2, 1);
	m_BloomTex = NewTexture(m_BloomW, m_BloomH, GL_R11F_G11F_B10F, GL_LINEAR);
	m_BloomFBO = NewFramebuffer(m_BloomTex);
	ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

	Rect lv[9];
	for(int k=0; k<9; k++)
	{
		lv[k].x = lv[k].y = 0;
		lv[k].w = MAX(w >> k, 1);
		lv[k].h = MAX(h >> k, 1);
	}
	m_GatherTex = NewTexture(lv[3].w, lv[3].h, GL_RGBA16F, GL_LINEAR);
	m_GatherFBO = NewFramebuffer(m_GatherTex);
	ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	m_FlareTex = NewTexture(lv[3].w, lv[3].h, GL_RGBA16F, GL_LINEAR);
	m_FlareFBO = NewFramebuffer(m_FlareTex);
	ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	if(ok)
	{
		float black[4] = { 0, 0, 0, 0 };
		m_RE.glClearBufferfv(GL_COLOR, 0, black);
	}
	m_ShaftW = lv[2].w;
	m_ShaftH = lv[2].h;
	m_ShaftTex = NewTexture(m_ShaftW, m_ShaftH, GL_RGBA16F, GL_LINEAR);
	m_ShaftFBO = NewFramebuffer(m_ShaftTex);
	ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

	Rect sh = { 0, 0, lv[5].w, lv[1].h };
	Rect sv = { sh.w + 2, 0, lv[1].w, lv[5].h };
	int py = sv.h + 2;
	m_ARect[0] = m_BRect[0] = sh;
	m_ARect[1] = m_BRect[1] = sv;
	Rect a2 = { sv.x, py, lv[2].w, lv[2].h };
	m_ARect[2] = a2;
	Rect a3 = { a2.Right() + 3, py, lv[3].w, lv[3].h };
	m_ARect[3] = a3;
	Rect a4 = { a3.x, a3.Bottom() + 3, lv[7].w, lv[7].h };
	m_ARect[4] = a4;
	Rect a5 = { a4.Right() + 3, a4.y, lv[8].w, lv[8].h };
	m_ARect[5] = a5;
	Rect b2 = { sv.x, py, lv[4].w, lv[4].h };
	m_BRect[2] = b2;
	Rect b3 = { b2.Right() + 3, py, lv[5].w, lv[5].h };
	m_BRect[3] = b3;
	Rect b4 = { b3.Right() + 3, py, lv[6].w, lv[6].h };
	m_BRect[4] = b4;
	m_AtlasW = MAX(a3.Right(), sv.Right()) + 1;
	m_AtlasH = MAX(a2.Bottom(), sh.Bottom()) + 1;
	float zero[4] = { 0, 0, 0, 0 };
	for(int i=0; i<2; i++)
	{
		m_AtlasTex[i] = NewTexture(m_AtlasW, m_AtlasH, GL_R11F_G11F_B10F, GL_LINEAR);
		m_AtlasFBO[i] = NewFramebuffer(m_AtlasTex[i]);
		ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
		if(ok)
			m_RE.glClearBufferfv(GL_COLOR, 0, zero);
	}

	m_HistTex = NewTexture(64, 1, GL_R32F, GL_NEAREST);
	m_HistFBO = NewFramebuffer(m_HistTex);
	ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	m_CandTex = NewTexture(64, 1, GL_RGBA32F, GL_NEAREST);
	m_CandFBO = NewFramebuffer(m_CandTex);
	ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	for(int i=0; i<2; i++)
	{
		m_AdaptTex[i] = NewTexture(1, 1, GL_R32F, GL_NEAREST);
		m_AdaptFBO[i] = NewFramebuffer(m_AdaptTex[i]);
		ok = ok && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	}
	ok = ok && m_RE.glGetError() == GL_NO_ERROR;
	m_RE.glBindTexture(GL_TEXTURE_2D, savedTex);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_DestFBO);
	if(!ok)
	{
		FreeTargets();
		Fail("targets");
		return false;
	}
	m_W = w;
	m_H = h;
	m_AdaptValid = false;
	m_BlitChecked = false;
	SetupUniforms();
	return true;
}

GLint AuExpPost::Loc(Program& prog, const char* name)
{
	QHash<QByteArray, GLint>::const_iterator it = prog.loc.constFind(QByteArray::fromRawData(name, (int)strlen(name)));
	if(it != prog.loc.constEnd())
		return *it;
	GLint loc = m_RE.glGetUniformLocation(prog.id, name);
	prog.loc.insert(QByteArray(name), loc);
	return loc;
}

void AuExpPost::Use(Program& prog)
{
	m_RE.glUseProgram(prog.id);
}

void AuExpPost::U1i(Program& prog, const char* name, int v)
{
	m_RE.glUniform1i(Loc(prog, name), v);
}

void AuExpPost::U2i(Program& prog, const char* name, int a, int b)
{
	m_RE.glUniform2i(Loc(prog, name), a, b);
}

void AuExpPost::U1f(Program& prog, const char* name, float v)
{
	m_RE.glUniform1f(Loc(prog, name), v);
}

void AuExpPost::U2f(Program& prog, const char* name, float a, float b)
{
	m_RE.glUniform2f(Loc(prog, name), a, b);
}

void AuExpPost::U4f(Program& prog, const char* name, float a, float b, float c, float d)
{
	m_RE.glUniform4f(Loc(prog, name), a, b, c, d);
}

void AuExpPost::U4r(Program& prog, const char* name, const Rect& r)
{
	m_RE.glUniform4f(Loc(prog, name), (float)r.x, (float)r.y, (float)(r.x + r.w), (float)(r.y + r.h));
}

void AuExpPost::U1fv(Program& prog, const char* name, int count, const float* v)
{
	m_RE.glUniform1fv(Loc(prog, name), count, v);
}

void AuExpPost::U4fv(Program& prog, const char* name, int count, const float* v)
{
	m_RE.glUniform4fv(Loc(prog, name), count, v);
}

void AuExpPost::SetupUniforms()
{
	float aw = (float)m_AtlasW, ah = (float)m_AtlasH;
	float h = (float)m_H;
	float taps[15], gain[6] = { 0, 0, 0, 0, 0, 0 }, rects[24];
	float lowSum = 0.f;
	for(int k=0; k<15; k++)
	{
		float win = 1.f - k*k/225.f;
		taps[k] = powf(1.f + k*ExpStreakFalloff, -ExpStreakPower)*win*win;
	}
	m_PsfSum = m_PsfVeil = 0.f;
	for(int k=0; k<8; k++)
	{
		float x = MAX(MIN(7.f, k + log2f(900.f/h)), 0.f);
		int i = MIN((int)x, 6);
		m_PsfW[k] = k < 2 + m_PsfCount ? ExpPsfWeight[i] + (ExpPsfWeight[i + 1] - ExpPsfWeight[i])*(x - i) : 0.f;
		float r = MAX(MIN(1.f, (1.2f*(2 << k)/h - .1f)/.5f), 0.f);
		m_PsfSum += m_PsfW[k];
		m_PsfVeil += m_PsfW[k]*5.6f*r*r*(3.f - 2.f*r);
	}
	m_PsfVeil /= MAX(.000001f, m_PsfSum);
	for(int k=0; k<m_PsfCount; k++)
	{
		gain[k] = m_PsfW[2 + k]/m_PsfW[2];
		lowSum += gain[k];
	}
	const Rect* ru[6] = { &m_ARect[3], &m_BRect[2], &m_BRect[3], &m_BRect[4], &m_ARect[4], &m_ARect[5] };
	for(int k=0; k<6; k++)
	{
		rects[k*4] = (float)ru[k]->x;
		rects[k*4 + 1] = (float)ru[k]->y;
		rects[k*4 + 2] = (float)(ru[k]->x + ru[k]->w);
		rects[k*4 + 3] = (float)(ru[k]->y + ru[k]->h);
	}

	Use(m_Down);
	U1i(m_Down, "src", 0);
	U2f(m_Down, "texel", 1.f/m_W, 1.f/m_H);
	U1f(m_Down, "inMax", ExpInMax);

	Use(m_PsfA);
	U1i(m_PsfA, "src", 0);
	U1i(m_PsfA, "adapt", 1);
	U1i(m_PsfA, "prev", 2);
	U4r(m_PsfA, "from", m_BRect[4]);
	U1f(m_PsfA, "threshold", ExpStreakThreshold);
	U1f(m_PsfA, "cap", ExpStreakCap);
	U1f(m_PsfA, "exposure", ExpSceneGain);
	U2f(m_PsfA, "evRange", ExpEvMin, ExpEvMax);

	Use(m_PsfB);
	U1i(m_PsfB, "src", 0);
	U1i(m_PsfB, "adapt", 1);
	U4r(m_PsfB, "from", m_ARect[3]);
	U1fv(m_PsfB, "weight", 15, taps);
	U1f(m_PsfB, "exposure", ExpSceneGain);
	U2f(m_PsfB, "evRange", ExpEvMin, ExpEvMax);

	Use(m_Gather);
	U1i(m_Gather, "atlasA", 0);
	U1i(m_Gather, "adapt", 1);
	U1i(m_Gather, "atlasB", 2);
	U4fv(m_Gather, "rect", 6, rects);
	U1fv(m_Gather, "gain", 6, gain);
	U1i(m_Gather, "count", m_PsfCount);
	U1f(m_Gather, "localNorm", 1.f/MAX(.000001f, lowSum));
	U4f(m_Gather, "localLaw", ExpHistTarget, ExpHistDark, ExpHistFloor, ExpLocalCap);
	U2f(m_Gather, "localEv", ExpEvMin, ExpEvMax);
	U2f(m_Gather, "localGain", exp2f(ExpEvMin), exp2f(ExpEvMax));

	const Rect& l = m_ARect[2];
	const Rect& sh = m_BRect[0];
	const Rect& sv = m_BRect[1];
	Use(m_Up);
	U1i(m_Up, "src", 0);
	U1i(m_Up, "atlasB", 2);
	U1i(m_Up, "atlasA", 3);
	U4f(m_Up, "regionL", l.x/aw, l.y/ah, l.w/aw, l.h/ah);
	U4f(m_Up, "boundL", (l.x + .5f)/aw, (l.y + .5f)/ah, (l.x + l.w - .5f)/aw, (l.y + l.h - .5f)/ah);
	U4f(m_Up, "regionH", sh.x/aw, sh.y/ah, sh.w/aw, sh.h/ah);
	U4f(m_Up, "boundH", (sh.x + .5f)/aw, (sh.y + .5f)/ah, (sh.x + sh.w - .5f)/aw, (sh.y + sh.h - .5f)/ah);
	U4f(m_Up, "regionV", sv.x/aw, sv.y/ah, sv.w/aw, sv.h/ah);
	U4f(m_Up, "boundV", (sv.x + .5f)/aw, (sv.y + .5f)/ah, (sv.x + sv.w - .5f)/aw, (sv.y + sv.h - .5f)/ah);
	U2f(m_Up, "texelL", 1.f/aw, 1.f/ah);
	U2f(m_Up, "ridgeD", ExpStreakWidth*h/900.f/m_W, ExpStreakWidth/900.f);
	U2f(m_Up, "gain", m_PsfW[1]/m_PsfW[0], m_PsfW[2]/m_PsfW[0]);

	Use(m_Hist);
	U1i(m_Hist, "src", 0);
	U2i(m_Hist, "origin", m_BRect[3].x, m_BRect[3].y);
	U2i(m_Hist, "grid", m_BRect[3].w, m_BRect[3].h);

	Use(m_HistCand);
	U1i(m_HistCand, "hist", 0);
	U2f(m_HistCand, "evRange", ExpEvMin, ExpEvMax);
	U2f(m_HistCand, "hiFrac", ExpHistHiSurface, ExpHistHiSun);
	U1f(m_HistCand, "hiLevel", ExpHistHiLevel);
	U2f(m_HistCand, "band", .5f, .9f);
	U1f(m_HistCand, "floorLum", ExpHistFloor);

	Use(m_HistAdapt);
	U1i(m_HistAdapt, "prev", 1);
	U1i(m_HistAdapt, "cand", 2);
	U1f(m_HistAdapt, "rateUp", 3.f);
	U1f(m_HistAdapt, "rateDown", 1.f);
	U1f(m_HistAdapt, "target", ExpHistTarget);
	U1f(m_HistAdapt, "darkPow", ExpHistDark);
	U2f(m_HistAdapt, "evRange", ExpEvMin, ExpEvMax);
	U1f(m_HistAdapt, "veilMax", ExpVeilMax);
	U1f(m_HistAdapt, "meanFloor", 0.f);

	Use(m_Tone);
	U1i(m_Tone, "scene", 0);
	U1i(m_Tone, "bloom", 1);
	U1i(m_Tone, "local", 2);
	U1i(m_Tone, "adapt", 3);
	U1f(m_Tone, "key", .025f);
	U1f(m_Tone, "adaptStrength", .6f);
	U2f(m_Tone, "evRange", ExpEvMin, ExpEvMax);
	U1f(m_Tone, "exposure", ExpSceneGain);
	U1f(m_Tone, "inMax", ExpInMax);
	U1f(m_Tone, "lookSat", 1.2f);
	U1f(m_Tone, "lookPow", 1.12f);
	U1f(m_Tone, "hueKeep", .85f);
	U1i(m_Tone, "hotTone", 1);
	U1f(m_Tone, "vignette", ExpVignette);
	U1i(m_Tone, "flare", 4);
	U1i(m_Tone, "shafts", 5);

	Use(m_Flare);
	U1i(m_Flare, "src", 0);
	U4f(m_Flare, "srcRegion", (l.x + .5f)/aw, (l.y + .5f)/ah, (l.w - 1.f)/aw, (l.h - 1.f)/ah);
	U1f(m_Flare, "burstAngle", 0.f);
	U1f(m_Flare, "threshold", ExpFlareThreshold);
	U1f(m_Flare, "aspect", (float)m_W/m_H);

	Use(m_Shafts);
	U1i(m_Shafts, "src", 0);
	U4f(m_Shafts, "srcRegion", (l.x + .5f)/aw, (l.y + .5f)/ah, (l.w - 1.f)/aw, (l.h - 1.f)/ah);
	U1f(m_Shafts, "aspect", (float)m_W/m_H);
	U1f(m_Shafts, "clampL", 2.f);
	U2f(m_Shafts, "visLevel", 2.f, 8.f);

	Use(m_SkyDim);
	U1i(m_SkyDim, "adapt", 0);
	U2f(m_SkyDim, "evRange", ExpEvMin, ExpEvMax);
	U1f(m_SkyDim, "exposure", ExpSceneGain);
	U1f(m_SkyDim, "skyCap", ExpSkyCap);
}

bool AuExpPost::Begin()
{
	m_Active = false;
	if(m_Failed || s_Hold)
		return false;
	GLint vp[4] = { 0, 0, 0, 0 };
	m_RE.glGetIntegerv(GL_VIEWPORT, vp);
	m_RE.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_DestFBO);
	if(vp[2] < MinSize || vp[3] < MinSize)
		return false;
	if(!Ready() || !Size(vp[0] + vp[2], vp[1] + vp[3]))
		return false;
	memcpy(m_Viewport, vp, sizeof(m_Viewport));
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFBO);
	m_RE.glViewport(vp[0], vp[1], vp[2], vp[3]);
	m_Active = true;
	s_SunActive = true;
	s_ViewH = (float)vp[3];
	s_AdaptTex = s_AutoExposure == 1 && m_AdaptValid ? m_AdaptTex[m_AdaptCur] : 0;
	s_SunCount = 0;
	s_Nebula = false;
	s_OccCount = 0;
	s_OccNoted = false;
	s_FrameNo++;
	return true;
}

void AuExpPost::DimSky()
{
	if(!m_Active || s_AutoExposure != 1 || !m_AdaptValid)
		return;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpSky);
	GLint program = 0, vao = 0, activeTex = 0, tex0 = 0, fbo = 0;
	GLint blendSrcRGB = 0, blendDstRGB = 0, blendSrcA = 0, blendDstA = 0, blendEqRGB = 0, blendEqA = 0;
	GLboolean depthMask = GL_TRUE;
	m_RE.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
	if(fbo != (GLint)m_SceneFBO)
		return;
	m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	m_RE.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	m_RE.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
	m_RE.glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRGB);
	m_RE.glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRGB);
	m_RE.glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
	m_RE.glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
	m_RE.glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEqRGB);
	m_RE.glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blendEqA);
	m_RE.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	GLboolean blend = m_RE.glIsEnabled(GL_BLEND);
	GLboolean depthTest = m_RE.glIsEnabled(GL_DEPTH_TEST);
	GLboolean cull = m_RE.glIsEnabled(GL_CULL_FACE);
	GLboolean stencil = m_RE.glIsEnabled(GL_STENCIL_TEST);

	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendEquation(GL_FUNC_ADD);
	m_RE.glBlendFuncSeparate(GL_ZERO, GL_SRC_COLOR, GL_ZERO, GL_ONE);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_STENCIL_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AdaptTex[m_AdaptCur]);
	Use(m_SkyDim);
	U1i(m_SkyDim, "autoExp", 1);
	Draw();

	m_RE.glBindTexture(GL_TEXTURE_2D, tex0);
	m_RE.glActiveTexture(activeTex);
	m_RE.glBindVertexArray(vao);
	m_RE.glUseProgram(program);
	m_RE.glBlendFuncSeparate(blendSrcRGB, blendDstRGB, blendSrcA, blendDstA);
	m_RE.glBlendEquationSeparate(blendEqRGB, blendEqA);
	m_RE.glDepthMask(depthMask);
	if(!blend)
		m_RE.glDisable(GL_BLEND);
	if(depthTest)
		m_RE.glEnable(GL_DEPTH_TEST);
	if(cull)
		m_RE.glEnable(GL_CULL_FACE);
	if(stencil)
		m_RE.glEnable(GL_STENCIL_TEST);
}

void AuExpPost::Draw()
{
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
}

void AuGLSLExpLightHud(AuOpenGLFunctions& GLf);

void AuExpPost::End()
{
	if(!m_Active)
		return;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpPost);
	m_Active = false;
	s_SunActive = false;
	AuGLSLExpLightHud(m_RE);

	GLint program = 0, vao = 0, activeTex = 0, tex[6] = { 0, 0, 0, 0, 0, 0 };
	GLint blendSrcRGB = 0, blendDstRGB = 0, blendSrcA = 0, blendDstA = 0, blendEqRGB = 0, blendEqA = 0;
	GLboolean depthMask = GL_TRUE, colorMask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
	m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	m_RE.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	m_RE.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	for(int i=0; i<6; i++)
	{
		m_RE.glActiveTexture(GL_TEXTURE0 + i);
		m_RE.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
	}
	m_RE.glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRGB);
	m_RE.glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRGB);
	m_RE.glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
	m_RE.glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
	m_RE.glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEqRGB);
	m_RE.glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blendEqA);
	m_RE.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	m_RE.glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
	GLboolean blend = m_RE.glIsEnabled(GL_BLEND);
	GLboolean depthTest = m_RE.glIsEnabled(GL_DEPTH_TEST);
	GLboolean cull = m_RE.glIsEnabled(GL_CULL_FACE);
	GLboolean scissor = m_RE.glIsEnabled(GL_SCISSOR_TEST);
	GLboolean stencil = m_RE.glIsEnabled(GL_STENCIL_TEST);
	GLboolean pointSize = m_RE.glIsEnabled(GL_PROGRAM_POINT_SIZE);

	m_RE.glDisable(GL_BLEND);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_SCISSOR_TEST);
	m_RE.glDisable(GL_STENCIL_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	m_RE.glBlendEquation(GL_FUNC_ADD);
	m_RE.glBindVertexArray(m_EmptyVAO);

	float dt = m_Clock.isValid() ? m_Clock.restart()/1000.f : 0.f;
	if(!m_Clock.isValid())
		m_Clock.start();
	dt = MAX(MIN(.25f, dt), 0.f);

	bool bloom = s_BloomPercent > 0;
	bool streak = bloom;
	bool autoExp = s_AutoExposure == 1;
	float bloomK = ExpPsfMix*s_BloomPercent/100.f;
	int wtsCount = 2 + m_PsfCount;
	float wsum = 0.f;
	for(int i=0; i<wtsCount; i++)
		wsum += m_PsfW[MIN(i, 7)];

	m_RE.glActiveTexture(GL_TEXTURE1);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AdaptTex[m_AdaptCur]);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BloomFBO);
	m_RE.glViewport(0, 0, m_BloomW, m_BloomH);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_SceneTex);
	Use(m_Down);
	Draw();

	int ae = autoExp && m_AdaptValid ? 1 : 0;
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AtlasFBO[0]);
	m_RE.glActiveTexture(GL_TEXTURE2);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[1]);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_BloomTex);
	Use(m_PsfA);
	U1i(m_PsfA, "autoExp", ae);
	GLint modeA = Loc(m_PsfA, "mode");
	for(int k=streak ? 0 : 2; k<MIN(6, m_PsfCount); k++)
	{
		const Rect& r = m_ARect[k];
		m_RE.glViewport(r.x, r.y, r.w, r.h);
		m_RE.glUniform1i(modeA, k);
		Draw();
	}
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AtlasFBO[1]);
	m_RE.glActiveTexture(GL_TEXTURE2);
	m_RE.glBindTexture(GL_TEXTURE_2D, 0);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[0]);
	Use(m_PsfB);
	U1i(m_PsfB, "autoExp", ae);
	U1f(m_PsfB, "knee", ExpStreakKnee/ExpStreakK);
	GLint modeB = Loc(m_PsfB, "mode"), rectB = Loc(m_PsfB, "rect");
	for(int k=streak ? 0 : 2; k<MIN(5, 1 + m_PsfCount); k++)
	{
		const Rect& r = m_BRect[k];
		m_RE.glViewport(r.x, r.y, r.w, r.h);
		m_RE.glUniform1i(modeB, k);
		if(k < 2)
			m_RE.glUniform4f(rectB, (float)r.x, (float)r.y, (float)(r.x + r.w), (float)(r.y + r.h));
		Draw();
	}

	bool flare = s_Flare == 1;
	if(flare)
	{
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_FlareFBO);
		m_RE.glViewport(0, 0, m_ARect[3].w, m_ARect[3].h);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[0]);
		Use(m_Flare);
		Draw();
	}

	bool shafts = bloom && s_Nebula && s_SunCount > 0;
	if(shafts)
	{
		float sun[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
		for(int i=0; i<s_SunCount*4; i++)
			sun[i] = s_Sun[i];
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_ShaftFBO);
		m_RE.glViewport(0, 0, m_ShaftW, m_ShaftH);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[0]);
		Use(m_Shafts);
		U4fv(m_Shafts, "sun", 2, sun);
		U4fv(m_Shafts, "occ", 4, s_Occ);
		U1i(m_Shafts, "occCount", s_OccCount);
		Draw();
	}

	if(autoExp)
	{
		float zero[4] = { 0, 0, 0, 0 };
		const Rect& g = m_BRect[3];
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_HistFBO);
		m_RE.glViewport(0, 0, 64, 1);
		m_RE.glClearBufferfv(GL_COLOR, 0, zero);
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_ONE, GL_ONE);
		m_RE.glEnable(GL_PROGRAM_POINT_SIZE);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[1]);
		Use(m_Hist);
		m_RE.glDrawArrays(GL_POINTS, 0, g.w*g.h*2);
		m_RE.glDisable(GL_BLEND);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_CandFBO);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_HistTex);
		Use(m_HistCand);
		U1f(m_HistCand, "veilK", bloom ? bloomK*m_PsfVeil : 0.f);
		Draw();
		int next = 1 - m_AdaptCur;
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AdaptFBO[next]);
		m_RE.glViewport(0, 0, 1, 1);
		m_RE.glActiveTexture(GL_TEXTURE1);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_AdaptTex[m_AdaptCur]);
		m_RE.glActiveTexture(GL_TEXTURE2);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_CandTex);
		m_RE.glActiveTexture(GL_TEXTURE0);
		Use(m_HistAdapt);
		U1f(m_HistAdapt, "dt", dt);
		U1i(m_HistAdapt, "reset", m_AdaptValid ? 0 : 1);
		Draw();
		m_AdaptCur = next;
		m_AdaptValid = true;
	}

	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_GatherFBO);
	m_RE.glViewport(0, 0, m_ARect[3].w, m_ARect[3].h);
	m_RE.glActiveTexture(GL_TEXTURE1);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AdaptTex[m_AdaptCur]);
	m_RE.glActiveTexture(GL_TEXTURE2);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[1]);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[0]);
	Use(m_Gather);
	U1f(m_Gather, "localK", ExpLocalK);
	U1i(m_Gather, "autoExp", autoExp && m_AdaptValid ? 1 : 0);
	Draw();
	if(bloom)
	{
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_ONE, GL_ONE);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BloomFBO);
		m_RE.glViewport(0, 0, m_BloomW, m_BloomH);
		m_RE.glActiveTexture(GL_TEXTURE3);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_AtlasTex[0]);
		m_RE.glActiveTexture(GL_TEXTURE0);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_GatherTex);
		Use(m_Up);
		U1f(m_Up, "streakGain", streak ? ExpStreakK*wsum/(m_PsfW[0]*bloomK) : 0.f);
		Draw();
		m_RE.glDisable(GL_BLEND);
	}

	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_DestFBO);
	m_RE.glViewport(m_Viewport[0], m_Viewport[1], m_Viewport[2], m_Viewport[3]);
	m_RE.glActiveTexture(GL_TEXTURE5);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_ShaftTex);
	m_RE.glActiveTexture(GL_TEXTURE4);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_FlareTex);
	m_RE.glActiveTexture(GL_TEXTURE3);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_AdaptTex[m_AdaptCur]);
	m_RE.glActiveTexture(GL_TEXTURE2);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_GatherTex);
	m_RE.glActiveTexture(GL_TEXTURE1);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_BloomTex);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_SceneTex);
	Use(m_Tone);
	U1i(m_Tone, "autoExp", autoExp && m_AdaptValid ? 1 : 0);
	U1i(m_Tone, "useBloom", bloom ? 1 : 0);
	U1f(m_Tone, "bloomStrength", bloomK);
	U1f(m_Tone, "bloomNorm", m_PsfW[0]/MAX(.000001f, wsum));
	U1i(m_Tone, "useAgx", s_ToneMap == 0 ? 1 : 0);
	U1f(m_Tone, "localK", ExpLocalK);
	U1f(m_Tone, "grainK", s_Grain ? .009f : 0.f);
	U1f(m_Tone, "flareGain", flare ? ExpFlareK : 0.f);
	U1f(m_Tone, "shaftGain", shafts ? .6f : 0.f);
	U1f(m_Tone, "time", (float)(m_Frame++ % 997));
	Draw();

	if(!m_BlitFailed)
	{
		if(!m_BlitChecked)
			while(m_RE.glGetError() != GL_NO_ERROR)
				;
		m_RE.glBindFramebuffer(GL_READ_FRAMEBUFFER, m_SceneFBO);
		m_RE.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_DestFBO);
		m_RE.glBlitFramebuffer(0, 0, m_W, m_H, 0, 0, m_W, m_H, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_DestFBO);
		if(!m_BlitChecked)
		{
			m_BlitChecked = true;
			if(m_RE.glGetError() != GL_NO_ERROR)
			{
				m_BlitFailed = true;
				qWarning() << "AuExpPost::End depth copy FAILED";
			}
		}
	}
	if(m_BlitFailed)
	{
		m_RE.glDepthMask(GL_TRUE);
		m_RE.glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	}

	m_RE.glBindVertexArray(vao);
	m_RE.glUseProgram(program);
	for(int i=5; i>=0; i--)
	{
		m_RE.glActiveTexture(GL_TEXTURE0 + i);
		m_RE.glBindTexture(GL_TEXTURE_2D, tex[i]);
	}
	m_RE.glActiveTexture(activeTex);
	m_RE.glBlendFuncSeparate(blendSrcRGB, blendDstRGB, blendSrcA, blendDstA);
	m_RE.glBlendEquationSeparate(blendEqRGB, blendEqA);
	m_RE.glDepthMask(depthMask);
	m_RE.glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
	if(blend)
		m_RE.glEnable(GL_BLEND);
	if(depthTest)
		m_RE.glEnable(GL_DEPTH_TEST);
	if(cull)
		m_RE.glEnable(GL_CULL_FACE);
	if(scissor)
		m_RE.glEnable(GL_SCISSOR_TEST);
	if(stencil)
		m_RE.glEnable(GL_STENCIL_TEST);
	if(!pointSize)
		m_RE.glDisable(GL_PROGRAM_POINT_SIZE);
}
