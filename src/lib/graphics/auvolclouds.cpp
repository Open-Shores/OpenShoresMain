// Copyright (c) 2026 OpenShores

#include "auvolclouds.h"
#include "augleffects.h"
#include "auexpatmo.h"
#include "auexppost.h"
#include "auexpprogram.h"
#include "auexpsky.h"
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QOpenGLContext>
#include <QVector>
#include <math.h>
#include <string.h>

void AuGLSLHoldSource(bool hold);

static const int VOL_STEPS = 72;
static const int VOL_FLAGS = 11;
static const int NOISE_SIZE = 96;

class StateKeeper
{
	AuGLEffects&						m_RE;
	GLint								m_Framebuffer;
	GLint								m_Program;
	GLint								m_VAO;
	GLint								m_Viewport[4];
	GLint								m_ActiveTexture;
	GLint								m_BlendSrc;
	GLint								m_BlendDst;
	GLint								m_DepthFunc;
	GLint								m_FrontFace;
	GLboolean							m_DepthMask;
	GLboolean							m_Blend;
	GLboolean							m_DepthTest;
	GLboolean							m_Cull;

public:
	StateKeeper(AuGLEffects& re) : m_RE(re)
	{
		re.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_Framebuffer);
		re.glGetIntegerv(GL_CURRENT_PROGRAM, &m_Program);
		re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_VAO);
		re.glGetIntegerv(GL_VIEWPORT, m_Viewport);
		re.glGetIntegerv(GL_ACTIVE_TEXTURE, &m_ActiveTexture);
		re.glGetIntegerv(GL_BLEND_SRC_RGB, &m_BlendSrc);
		re.glGetIntegerv(GL_BLEND_DST_RGB, &m_BlendDst);
		re.glGetIntegerv(GL_DEPTH_FUNC, &m_DepthFunc);
		re.glGetIntegerv(GL_FRONT_FACE, &m_FrontFace);
		re.glGetBooleanv(GL_DEPTH_WRITEMASK, &m_DepthMask);
		m_Blend = re.glIsEnabled(GL_BLEND);
		m_DepthTest = re.glIsEnabled(GL_DEPTH_TEST);
		m_Cull = re.glIsEnabled(GL_CULL_FACE);
	}

	~StateKeeper()
	{
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_Framebuffer);
		m_RE.glUseProgram(m_Program);
		m_RE.glBindVertexArray(m_VAO);
		m_RE.glViewport(m_Viewport[0], m_Viewport[1], m_Viewport[2], m_Viewport[3]);
		m_RE.glBlendFunc(m_BlendSrc, m_BlendDst);
		m_RE.glDepthFunc(m_DepthFunc);
		m_RE.glFrontFace(m_FrontFace);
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
		for(int unit=0; unit<16; unit++)
		{
			m_RE.glActiveTexture(GL_TEXTURE0 + unit);
			m_RE.glBindTexture(GL_TEXTURE_2D, 0);
		}
		m_RE.glActiveTexture(GL_TEXTURE0 + 12);
		m_RE.glBindTexture(GL_TEXTURE_3D, 0);
		m_RE.glActiveTexture(m_ActiveTexture);
	}

	inline GLint Framebuffer() const
	{
		return m_Framebuffer;
	}
};

static float NoiseHash(int x, int y, int z, int k)
{
	quint32 h = (quint32)(x*73856093) ^ (quint32)(y*19349663) ^ (quint32)(z*83492791) ^ (quint32)(k*2654435761u);
	h ^= h >> 13;
	h *= 0x5bd1e995u;
	h ^= h >> 15;
	h *= 0x2c1b3c6du;
	h ^= h >> 12;
	return (h & 0xffffff)/16777216.f;
}

static float NoiseWorley(float x, float y, float z, int freq, int seed)
{
	x *= freq;
	y *= freq;
	z *= freq;
	int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
	float best = 9.f;
	for(int dz=-1; dz<=1; dz++)
		for(int dy=-1; dy<=1; dy++)
			for(int dx=-1; dx<=1; dx++)
			{
				int cx = ix + dx, cy = iy + dy, cz = iz + dz;
				int wx = (cx%freq + freq)%freq, wy = (cy%freq + freq)%freq, wz = (cz%freq + freq)%freq;
				float px = cx + NoiseHash(wx, wy, wz, seed), py = cy + NoiseHash(wx, wy, wz, seed + 1),
						pz = cz + NoiseHash(wx, wy, wz, seed + 2);
				float d = (px - x)*(px - x) + (py - y)*(py - y) + (pz - z)*(pz - z);
				if(d < best)
					best = d;
			}
	float root = sqrtf(best);
	return 1.f - (root < 1.f ? root : 1.f);
}

static float NoiseValue(float x, float y, float z, int freq, int seed)
{
	x *= freq;
	y *= freq;
	z *= freq;
	int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
	float fx = x - ix, fy = y - iy, fz = z - iz;
	fx = fx*fx*(3 - 2*fx);
	fy = fy*fy*(3 - 2*fy);
	fz = fz*fz*(3 - 2*fz);
	float c[2][2][2];
	for(int a=0; a<2; a++)
		for(int b=0; b<2; b++)
			for(int d=0; d<2; d++)
				c[a][b][d] = NoiseHash(((ix + d)%freq + freq)%freq, ((iy + b)%freq + freq)%freq, ((iz + a)%freq + freq)%freq,
						seed);
	float c00 = c[0][0][0] + (c[0][0][1] - c[0][0][0])*fx;
	float c10 = c[0][1][0] + (c[0][1][1] - c[0][1][0])*fx;
	float c01 = c[1][0][0] + (c[1][0][1] - c[1][0][0])*fx;
	float c11 = c[1][1][0] + (c[1][1][1] - c[1][1][0])*fx;
	float a = c00 + (c10 - c00)*fy, b = c01 + (c11 - c01)*fy;
	return a + (b - a)*fz;
}

AuVolCloudWorld::AuVolCloudWorld()
{
	memset((void*)cells, 0, sizeof(cells));
	texLogWx = 0;
	texWind = 0;
	offSP = 0;
	offVP = 0;
	layerRadius = 1;
	surfRadius = 1;
	liftFeet = 1;
	for(int i=0; i<4; i++)
	{
		profA[i] = 0;
		profB[i] = 0;
	}
	for(int i=0; i<3; i++)
	{
		dustColor[i] = 0;
		cloudColor[i] = 1;
		sunColor[i] = 0;
	}
	cloudScale = 0;
	logRh = 1;
	windLo = 0;
	windHi = 1;
	stormCount = 0;
	memset(stormC, 0, sizeof(stormC));
	memset(stormP, 0, sizeof(stormP));
	flashCount = 0;
	memset(flash, 0, sizeof(flash));
	sunAtten = 1;
	sunRadius = 0;
	for(int i=0; i<3; i++)
	{
		airBeta[i] = 0;
		airTint[i] = 0;
		ringPanelX[i] = 0;
		ringPanelY[i] = 0;
	}
	airGlow = 0;
	airGain = 1;
	airPeak = 1;
	airMie = 0;
	airH = 1;
	airTop = 1;
	airStrength = 0;
	lightCount = 0;
	memset(lightPos, 0, sizeof(lightPos));
	memset(lightCol, 0, sizeof(lightCol));
	memset(lightAir, 0, sizeof(lightAir));
	ambientDay = .5f;
	ambientDark = .015f;
	ambientSun[0] = ambientSun[1] = ambientSun[2] = 0;
	airLift = 0;
	ring = false;
	ringR = 1;
	ringAngle = 1;
	ringBandY = 1;
	ringNoiseLen = 1;
	ringLayerAlt = 0;
	ringLift = 1;
	ringPanelAngle = 0;
	ringPanelCount = 0;
	eyeAlt = 0;
}

AuGLSLVolCloud::AuGLSLVolCloud(const QString& vertexName, const QString& fragmentName)
{
	m_VertexName = vertexName;
	m_FragmentName = fragmentName;
	m_Linked = false;
}

void AuGLSLVolCloud::Build(AuOpenGLFunctions& GLf, const AuGLSLProgramOpt& opt)
{
	AuGLSLProgram::Build(GLf, opt);
	m_Program = m_GLf->glCreateProgram();

	AuGLSLShader vs(*m_GLf, GL_VERTEX_SHADER, m_VertexName, opt.MaxLights());
	m_GLf->glAttachShader(m_Program, vs.Id());

	AuGLSLShader fs(*m_GLf, GL_FRAGMENT_SHADER, m_FragmentName, opt.MaxLights());
	m_GLf->glAttachShader(m_Program, fs.Id());

	m_GLf->glBindAttribLocation(m_Program, 0, "position");
	m_GLf->glBindAttribLocation(m_Program, 1, "texCoord");
	m_GLf->glBindFragDataLocation(m_Program, 0, "fragColor");
	m_GLf->glBindFragDataLocation(m_Program, 1, "fragDist");
	static const char* const lutOut[8] = { "lut0", "lut1", "lut2", "lut3", "lut4", "lut5", "lut6", "lut7" };
	for(int i=0; i<8; i++)
		m_GLf->glBindFragDataLocation(m_Program, i, lutOut[i]);

	m_GLf->glLinkProgram(m_Program);
	GLint linked = 0;
	m_GLf->glGetProgramiv(m_Program, GL_LINK_STATUS, &linked);
	m_Linked = linked != 0;
	if(m_Linked && AuGLSLShader::ExpGraphics())
	{
		GLuint expBlock = m_GLf->glGetUniformBlockIndex(m_Program, "ExpLightBlock");
		if(expBlock != GL_INVALID_INDEX)
			m_GLf->glUniformBlockBinding(m_Program, expBlock, 8);
	}

	m_GLf->glDetachShader(m_Program, vs.Id());
	m_GLf->glDeleteShader(vs.Id());

	m_GLf->glDetachShader(m_Program, fs.Id());
	m_GLf->glDeleteShader(fs.Id());
}

GLint AuGLSLVolCloud::Location(const char* name)
{
	QHash<QByteArray, GLint>::const_iterator it = m_Locations.constFind(QByteArray::fromRawData(name, (int)strlen(name)));
	if(it != m_Locations.constEnd())
		return *it;
	GLint loc = m_GLf->glGetUniformLocation(m_Program, name);
	m_Locations.insert(QByteArray(name), loc);
	return loc;
}

void AuGLSLVolCloud::Use()
{
	m_GLf->glUseProgram(m_Program);
}

void AuGLSLVolCloud::Set1i(const char* name, int v)
{
	m_GLf->glUniform1i(Location(name), v);
}

void AuGLSLVolCloud::Set1f(const char* name, float v)
{
	m_GLf->glUniform1f(Location(name), v);
}

void AuGLSLVolCloud::Set2f(const char* name, float a, float b)
{
	m_GLf->glUniform2f(Location(name), a, b);
}

void AuGLSLVolCloud::Set3f(const char* name, float a, float b, float c)
{
	m_GLf->glUniform3f(Location(name), a, b, c);
}

void AuGLSLVolCloud::Set3p(const char* name, const AuPoint& p)
{
	m_GLf->glUniform3f(Location(name), (float)p.x, (float)p.y, (float)p.z);
}

void AuGLSLVolCloud::Set4f(const char* name, float a, float b, float c, float d)
{
	m_GLf->glUniform4f(Location(name), a, b, c, d);
}

void AuGLSLVolCloud::SetMatrix(const char* name, const AuMatrix4x4& m)
{
	SetUniformMatrix(m_GLf, Location(name), m);
}

AuVolClouds::AuVolClouds(AuGLEffects& re) : m_RE(re)
{
	m_March = 0;
	m_Blur = 0;
	m_Up = 0;
	m_Haze = 0;
	m_Globe = 0;
	m_Shadow = 0;
	m_Scatter = 0;
	m_RingMarch = 0;
	m_RingShadow = 0;
	m_RingScatter = 0;
	m_AO = 0;
	m_AOBlur = 0;
	m_Sea = 0;
	m_Glare = 0;
	m_Lava = 0;
	m_Giant = 0;
	m_GiantHalo = 0;
	m_GiantSky = 0;
	m_GiantSkyUp = 0;
	m_Atm = 0;
	m_RingAtm = 0;
	m_FarFade = 0;
	m_Ring = 0;
	m_Rock = 0;
	m_Dust = 0;
	m_NebFog = 0;
	m_NebFogTried = false;
	m_WormVol = 0;
	m_WormLens = 0;
	m_WormSpark = 0;
	m_WormTried = false;
	m_RockVAO = 0;
	m_RockVBO = 0;
	m_RockIds = 0;
	m_RockDivisor = false;
	m_WindLevel = -1.f;
	m_SeaClock = 0;
	m_AOFBO[0] = m_AOFBO[1] = 0;
	m_TexAO[0] = m_TexAO[1] = 0;
	m_AOW = 0;
	m_AOH = 0;
	m_CopyFBO = 0;
	m_TexCopy = 0;
	m_CopyW = 0;
	m_CopyH = 0;
	m_ScatterFailed = false;
	m_BodyCount = 0;
	m_TexNoise = 0;
	m_TexBlue = 0;
	m_EmptyVAO = 0;
	m_DepthFBO = 0;
	m_TexDepth = 0;
	m_MarchFBO = 0;
	m_BlurFBO = 0;
	m_TexColor = 0;
	m_TexDist = 0;
	m_TexBlur = 0;
	m_DepthW = 0;
	m_DepthH = 0;
	m_DepthFormat = 0;
	m_LowW = 0;
	m_LowH = 0;
	m_ViewX = 0;
	m_ViewY = 0;
	m_ViewW = 0;
	m_ViewH = 0;
	m_Failed = false;
	m_Built = false;
	m_TanHalf[0] = m_TanHalf[1] = 1;
	m_DepthP[0] = m_DepthP[1] = 0;
	m_Temporal = 0;
	m_BlurHFBO = 0;
	m_TexBlurH = 0;
	m_QuarterFBO = 0;
	m_TexQColor = 0;
	m_TexQDist = 0;
	m_HistFBO[0] = m_HistFBO[1] = 0;
	m_TexHist[0] = m_TexHist[1] = 0;
	m_TexHistDist[0] = m_TexHistDist[1] = 0;
	m_HistW = 0;
	m_HistH = 0;
	m_HistOk = false;
	m_HistIdx = 0;
	m_HistValid = false;
	m_HistMs = 0;
	m_VolFrame = 0;
	m_HistTan[0] = m_HistTan[1] = 1;
	m_HistLayer = 0;
	m_HistSurf = 0;
	m_CaptureSerial = 0;
	m_CaptureFull = false;
	m_HoldDepth = false;
	m_ReuseWindow = false;
	m_ReuseValid = false;
	m_ReuseFBO = 0;
	m_ReuseView[0] = m_ReuseView[1] = m_ReuseView[2] = m_ReuseView[3] = 0;
	m_AirLut = 0;
	m_ScatterLut = 0;
	m_LutFBO = 0;
	m_TexLut = 0;
	m_TexLutCarry = 0;
	m_LutDim[0] = m_LutDim[1] = m_LutDim[2] = 0;
	m_LutOk = false;
	m_LutFailed = false;
	m_LutHorizon = 0;
	m_RingAirLut = 0;
	m_RingScatterLut = 0;
	m_RingLutOk = false;
	m_Overhead = false;
}

namespace
{
struct WxFxGL
{
	WxFxGL() : prog(0), tried(false), fbo(0), texColor(0), texDist(0), w(0), h(0), cloudColor(0), cloudDist(0), cloudSerial(0xffffffff)
	{
	}

	AuGLSLVolCloud*						prog;
	bool								tried;
	GLuint								fbo;
	GLuint								texColor;
	GLuint								texDist;
	int									w;
	int									h;
	GLuint								cloudColor;
	GLuint								cloudDist;
	quint32								cloudSerial;
};
QHash<const void*, WxFxGL*> s_WxFx;

WxFxGL& GetWxFx(const void* owner)
{
	WxFxGL*& g = s_WxFx[owner];
	if(!g)
		g = new WxFxGL;
	return *g;
}
}

AuVolClouds::~AuVolClouds()
{
	{
		QHash<const void*, WxFxGL*>::iterator wi = s_WxFx.find(this);
		if(wi != s_WxFx.end())
		{
			WxFxGL* g = *wi;
			if(g->prog)
			{
				g->prog->DeleteProgram();
				delete g->prog;
			}
			if(g->fbo)
				m_RE.glDeleteFramebuffers(1, &g->fbo);
			if(g->texColor)
				m_RE.glDeleteTextures(1, &g->texColor);
			if(g->texDist)
				m_RE.glDeleteTextures(1, &g->texDist);
			delete g;
			s_WxFx.erase(wi);
		}
	}
	AuGLSLVolCloud* programs[12] = { m_March, m_Blur, m_Up, m_Haze, m_Globe, m_Shadow, m_Scatter, m_RingMarch, m_RingShadow,
			m_RingScatter, m_AO, m_AOBlur };
	if(m_Sea)
	{
		m_Sea->DeleteProgram();
		delete m_Sea;
	}
	if(m_Glare)
	{
		m_Glare->DeleteProgram();
		delete m_Glare;
	}
	if(m_Lava)
	{
		m_Lava->DeleteProgram();
		delete m_Lava;
	}
	if(m_Giant)
	{
		m_Giant->DeleteProgram();
		delete m_Giant;
	}
	if(m_GiantHalo)
	{
		m_GiantHalo->DeleteProgram();
		delete m_GiantHalo;
	}
	if(m_NebFog)
	{
		m_NebFog->DeleteProgram();
		delete m_NebFog;
		m_NebFog = 0;
	}
	m_NebFogTried = false;
	AuGLSLVolCloud* worms[3] = { m_WormVol, m_WormLens, m_WormSpark };
	for(int i=0; i<3; i++)
		if(worms[i])
		{
			worms[i]->DeleteProgram();
			delete worms[i];
		}
	m_WormVol = m_WormLens = m_WormSpark = 0;
	m_WormTried = false;
	if(m_GiantSky)
	{
		m_GiantSky->DeleteProgram();
		delete m_GiantSky;
	}
	if(m_GiantSkyUp)
	{
		m_GiantSkyUp->DeleteProgram();
		delete m_GiantSkyUp;
	}
	if(m_Atm)
	{
		m_Atm->DeleteProgram();
		delete m_Atm;
	}
	if(m_RingAtm)
	{
		m_RingAtm->DeleteProgram();
		delete m_RingAtm;
	}
	if(m_FarFade)
	{
		m_FarFade->DeleteProgram();
		delete m_FarFade;
	}
	if(m_Ring)
	{
		m_Ring->DeleteProgram();
		delete m_Ring;
	}
	if(m_Rock)
	{
		m_Rock->DeleteProgram();
		delete m_Rock;
	}
	if(m_Dust)
	{
		m_Dust->DeleteProgram();
		delete m_Dust;
	}
	if(m_Temporal)
	{
		m_Temporal->DeleteProgram();
		delete m_Temporal;
	}
	AuGLSLVolCloud* lutPrograms[4] = { m_AirLut, m_ScatterLut, m_RingAirLut, m_RingScatterLut };
	for(int i=0; i<4; i++)
		if(lutPrograms[i])
		{
			lutPrograms[i]->DeleteProgram();
			delete lutPrograms[i];
		}
	GLuint lutTextures[2] = { m_TexLut, m_TexLutCarry };
	m_RE.glDeleteTextures(2, lutTextures);
	if(m_LutFBO)
		m_RE.glDeleteFramebuffers(1, &m_LutFBO);
	if(m_RockVAO)
	{
		m_RE.glDeleteVertexArrays(1, &m_RockVAO);
		m_RE.glDeleteBuffers(1, &m_RockVBO);
		m_RE.glDeleteBuffers(1, &m_RockIds);
	}
	for(QHash<quint32, GLuint>::const_iterator pi = m_RingProfiles.cbegin(); pi != m_RingProfiles.cend(); pi++)
		m_RE.glDeleteTextures(1, &pi.value());
	m_RE.glDeleteTextures(2, m_TexAO);
	m_RE.glDeleteFramebuffers(2, m_AOFBO);
	for(int i=0; i<12; i++)
		if(programs[i])
		{
			programs[i]->DeleteProgram();
			delete programs[i];
		}
	GLuint textures[7] = { m_TexNoise, m_TexBlue, m_TexDepth, m_TexColor, m_TexDist, m_TexBlur, m_TexCopy };
	m_RE.glDeleteTextures(7, textures);
	GLuint framebuffers[4] = { m_DepthFBO, m_MarchFBO, m_BlurFBO, m_CopyFBO };
	m_RE.glDeleteFramebuffers(4, framebuffers);
	GLuint stage2Textures[7] = { m_TexBlurH, m_TexQColor, m_TexQDist, m_TexHist[0], m_TexHist[1], m_TexHistDist[0],
			m_TexHistDist[1] };
	m_RE.glDeleteTextures(7, stage2Textures);
	GLuint stage2Framebuffers[4] = { m_BlurHFBO, m_QuarterFBO, m_HistFBO[0], m_HistFBO[1] };
	m_RE.glDeleteFramebuffers(4, stage2Framebuffers);
	if(m_EmptyVAO)
		m_RE.glDeleteVertexArrays(1, &m_EmptyVAO);
}

bool AuVolClouds::Ready()
{
	if(m_Failed)
		return false;
	if(m_Built)
		return true;
	m_Built = true;
	GLint saved2D = 0, saved3D = 0;
	m_RE.glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved2D);
	m_RE.glGetIntegerv(GL_TEXTURE_BINDING_3D, &saved3D);
	const AuGLSLProgramOpt opt(m_RE.MaxLights(), &m_RE.GLSL());
	m_March = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloud.f");
	m_Blur = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudBlur.f");
	m_Up = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudUp.f");
	m_Haze = new AuGLSLVolCloud("VolCloudSphere.v", "VolCloudHaze.f");
	m_Globe = new AuGLSLVolCloud("VolCloudGlobe.v", "VolCloudGlobe.f");
	m_Shadow = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudShadow.f");
	m_Scatter = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudScatter.f");
	m_RingMarch = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudRing.f");
	m_RingShadow = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudRingShadow.f");
	m_RingScatter = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudRingScatter.f");
	m_AO = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudAO.f");
	m_AOBlur = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudAOBlur.f");
	AuGLSLVolCloud* programs[12] = { m_March, m_Blur, m_Up, m_Haze, m_Globe, m_Shadow, m_Scatter, m_RingMarch, m_RingShadow,
			m_RingScatter, m_AO, m_AOBlur };
	GLint current = 0;
	m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &current);
	AuGLSLHoldSource(true);
	for(int i=0; i<12; i++)
	{
		programs[i]->Build(m_RE, opt);
		if(!programs[i]->Linked())
		{
			qWarning("AuVolClouds: program %d of 12 did not link; the New clouds/atmosphere/water modes are off.", i);
			m_Failed = true;
		}
	}
	m_Sea = new AuGLSLVolCloud("WaterPlus.v", "WaterPlus.f");
	m_Sea->Build(m_RE, opt);
	m_Glare = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudGlare.f");
	m_Glare->Build(m_RE, opt);
	m_Lava = new AuGLSLVolCloud("WaterPlus.v", "LavaPlus.f");
	m_Lava->Build(m_RE, opt);
	m_Giant = new AuGLSLVolCloud("GiantPlus.v", "GiantPlus.f");
	m_Giant->Build(m_RE, opt);
	m_GiantHalo = new AuGLSLVolCloud("RingPlusHalo.v", "GiantHalo.f");
	m_GiantHalo->Build(m_RE, opt);
	m_GiantSky = new AuGLSLVolCloud("VolCloudQuad.v", "GiantSky.f");
	m_GiantSky->Build(m_RE, opt);
	m_GiantSkyUp = new AuGLSLVolCloud("VolCloudQuad.v", "GiantSkyUp.f");
	m_GiantSkyUp->Build(m_RE, opt);
	m_Atm = new AuGLSLVolCloud("VolCloudQuad.v", "AtmScatter.f");
	m_Atm->Build(m_RE, opt);
	m_RingAtm = new AuGLSLVolCloud("VolCloudQuad.v", "RingAtm.f");
	m_RingAtm->Build(m_RE, opt);
	m_FarFade = new AuGLSLVolCloud("VolCloudQuad.v", "FarFade.f");
	m_FarFade->Build(m_RE, opt);
	m_Ring = new AuGLSLVolCloud("RingPlus.v", "RingPlus.f");
	m_Ring->Build(m_RE, opt);
	m_Rock = new AuGLSLVolCloud("RingRock.v", "RingRock.f");
	m_Rock->Build(m_RE, opt);
	m_Dust = new AuGLSLVolCloud("VolCloudQuad.v", "RingDust.f");
	m_Dust->Build(m_RE, opt);
	m_Temporal = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudTemporal.f");
	m_Temporal->Build(m_RE, opt);
	m_AirLut = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudAirLut.f");
	m_AirLut->Build(m_RE, opt);
	m_ScatterLut = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudScatterLut.f");
	m_ScatterLut->Build(m_RE, opt);
	m_RingAirLut = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudRingAirLut.f");
	m_RingAirLut->Build(m_RE, opt);
	m_RingScatterLut = new AuGLSLVolCloud("VolCloudQuad.v", "VolCloudRingScatterLut.f");
	m_RingScatterLut->Build(m_RE, opt);
	{
		GLint drawBuffers = 0, attachments = 0;
		m_RE.glGetIntegerv(GL_MAX_DRAW_BUFFERS, &drawBuffers);
		m_RE.glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &attachments);
		m_LutOk = m_AirLut->Linked() && m_ScatterLut->Linked() && drawBuffers >= 8 && attachments >= 8;
		if(!m_LutOk)
			qDebug("AuVolClouds::Ready - air LUT off, links %d %d, draw buffers %d, attachments %d", (int)m_AirLut->Linked(),
					(int)m_ScatterLut->Linked(), (int)drawBuffers, (int)attachments);
		m_RingLutOk = m_RingAirLut->Linked() && m_RingScatterLut->Linked() && drawBuffers >= 8 && attachments >= 8;
		if(!m_RingLutOk)
			qDebug("AuVolClouds::Ready - ring air LUT off, links %d %d", (int)m_RingAirLut->Linked(),
					(int)m_RingScatterLut->Linked());
	}
	AuGLSLHoldSource(false);
	m_RE.glUseProgram(current);
	if(m_Failed)
		return false;
	m_RE.glGenVertexArrays(1, &m_EmptyVAO);
	CreateCloudNoise();
	CreateBlueNoise();
	m_RE.glBindTexture(GL_TEXTURE_2D, saved2D);
	m_RE.glBindTexture(GL_TEXTURE_3D, saved3D);
	return true;
}

void AuVolClouds::CreateCloudNoise()
{
	int N = NOISE_SIZE;
	QVector<unsigned char> data(N*N*N*4);
	for(int zi=0; zi<N; zi++)
		for(int yi=0; yi<N; yi++)
			for(int xi=0; xi<N; xi++)
			{
				float x = (xi + .5f)/N, y = (yi + .5f)/N, z = (zi + .5f)/N;
				float perlin = NoiseValue(x, y, z, 4, 11)*.5f + NoiseValue(x, y, z, 8, 12)*.3f + NoiseValue(x, y, z, 16,
						13)*.2f;
				float w = NoiseWorley(x, y, z, 4, 21)*.6f + NoiseWorley(x, y, z, 8, 25)*.3f + NoiseWorley(x, y, z, 16,
						29)*.1f;
				float pw = (perlin - (1.f - w))/(w + .001f)*.5f + w*.55f + .1f;
				pw = pw < 0.f ? 0.f : pw > 1.f ? 1.f : pw;
				float g = NoiseWorley(x, y, z, 12, 33)*.7f + NoiseWorley(x, y, z, 24, 37)*.3f;
				float b = NoiseWorley(x, y, z, 24, 41)*.7f + NoiseWorley(x, y, z, 48, 43)*.3f;
				float a = NoiseValue(x, y, z, 12, 51)*.6f + NoiseValue(x, y, z, 24, 52)*.4f;
				unsigned char* d = &data[(zi*N*N + yi*N + xi)*4];
				d[0] = (unsigned char)(pw*255);
				d[1] = (unsigned char)(g*255);
				d[2] = (unsigned char)(b*255);
				d[3] = (unsigned char)(a*255);
			}
	for(int c=0; c<4; c++)
	{
		int lo = 255, hi = 0;
		for(int i=c; i<data.size(); i+=4)
		{
			if(data[i] < lo)
				lo = data[i];
			if(data[i] > hi)
				hi = data[i];
		}
		int range = hi > lo ? hi - lo : 1;
		for(int i=c; i<data.size(); i+=4)
			data[i] = (unsigned char)((data[i] - lo)*255/range);
	}
	m_RE.glGenTextures(1, &m_TexNoise);
	m_RE.glBindTexture(GL_TEXTURE_3D, m_TexNoise);
	m_RE.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	m_RE.glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, N, N, N, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
	m_RE.glGenerateMipmap(GL_TEXTURE_3D);
	m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
}

void AuVolClouds::CreateBlueNoise()
{
	int N = 64;
	QVector<float> energy(N*N);
	QVector<unsigned char> rank(N*N, 0);
	QVector<char> used(N*N, 0);
	float kern[9][9];
	for(int y=-4; y<=4; y++)
		for(int x=-4; x<=4; x++)
			kern[y + 4][x + 4] = expf(-(x*x + y*y)/(2.f*1.9f*1.9f));
	for(int i=0; i<N*N; i++)
		energy[i] = NoiseHash(i%N, i/N, 3, 7)*.001f;
	for(int i=0; i<N*N; i++)
	{
		int best = 0;
		float low = 1000000000.f;
		for(int k=0; k<N*N; k++)
			if(!used[k] && energy[k] < low)
			{
				low = energy[k];
				best = k;
			}
		used[best] = 1;
		rank[best] = (unsigned char)(i*256/(N*N));
		int bx = best%N, by = best/N;
		for(int y=-4; y<=4; y++)
			for(int x=-4; x<=4; x++)
				energy[((by + y + N)%N)*N + (bx + x + N)%N] += kern[y + 4][x + 4];
	}
	m_RE.glGenTextures(1, &m_TexBlue);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_TexBlue);
	m_RE.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, N, N, 0, GL_RED, GL_UNSIGNED_BYTE, rank.data());
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void AuVolClouds::SetView(const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	m_Eye = model.UnProject(m_RE.EyeLocation());
	m_LightAt = model.UnProject(LightEyeHere());
	m_CamR = AuPoint(model[0], model[4], model[8]);
	m_CamU = AuPoint(model[1], model[5], model[9]);
	m_CamF = AuPoint(-model[2], -model[6], -model[10]);
	m_CamR.Unit();
	m_CamU.Unit();
	m_CamF.Unit();
	m_TanHalf[0] = (float)(1./fabs(projection[0]));
	m_TanHalf[1] = (float)(1./fabs(projection[5]));
	m_DepthP[0] = (float)projection[10];
	m_DepthP[1] = (float)projection[14];
}

static int s_VolCaptureFailures = 0;
static bool VolCaptureFailed(const char* what, unsigned code)
{
	s_VolCaptureFailures++;
	if(s_VolCaptureFailures == 1 || s_VolCaptureFailures == 300)
		qWarning("AuVolClouds: depth copy failed (%s 0x%x), %s.", what, code,
				s_VolCaptureFailures >= 300 ? "300 frames in a row: the New clouds/atmosphere/water modes are off" : "retrying");
	return s_VolCaptureFailures >= 300;
}

bool AuVolClouds::Capture(const AuMatrix4x4& projection, const AuMatrix4x4& model, const int* rect)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_AtmCopy);
	m_HoldDepth = false;
	bool reuseOk = m_ReuseValid;
	m_ReuseValid = false;
	if(m_Failed)
		return false;
	SetView(projection, model);
	GLint viewport[4];
	m_RE.glGetIntegerv(GL_VIEWPORT, viewport);
	m_ViewX = viewport[0];
	m_ViewY = viewport[1];
	m_ViewW = viewport[2];
	m_ViewH = viewport[3];
	if(m_ViewW <= 0 || m_ViewH <= 0)
		return false;

	GLint source = 0;
	m_RE.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &source);
	GLint depthBits = 24, stencilBits = 0, type = GL_NONE;
	GLenum attachment = source ? GL_DEPTH_ATTACHMENT : GL_DEPTH;
	m_RE.glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &depthBits);
	m_RE.glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &stencilBits);
	m_RE.glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE, &type);
	GLenum format = GL_DEPTH_COMPONENT24;
	if(stencilBits > 0)
		format = depthBits > 24 ? GL_DEPTH32F_STENCIL8 : GL_DEPTH24_STENCIL8;
	else if(type == GL_FLOAT)
		format = GL_DEPTH_COMPONENT32F;
	else if(depthBits == 16)
		format = GL_DEPTH_COMPONENT16;
	else if(depthBits > 24)
		format = GL_DEPTH_COMPONENT32;

	if(reuseOk && m_ReuseWindow && source == m_ReuseFBO && format == m_DepthFormat &&
			m_ViewW == m_DepthW && m_ViewH == m_DepthH && m_ViewX == m_ReuseView[0] && m_ViewY == m_ReuseView[1] &&
			m_ViewW == m_ReuseView[2] && m_ViewH == m_ReuseView[3])
	{
		m_ReuseValid = true;
		m_CaptureSerial++;
		m_CaptureFull = true;
		return true;
	}

	if(m_ViewW != m_DepthW || m_ViewH != m_DepthH || format != m_DepthFormat)
	{
		GLint saved = 0;
		m_RE.glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
		if(!m_TexDepth)
		{
			m_RE.glGenTextures(1, &m_TexDepth);
			m_RE.glGenFramebuffers(1, &m_DepthFBO);
		}
		m_RE.glBindTexture(GL_TEXTURE_2D, m_TexDepth);
		bool packed = format == GL_DEPTH24_STENCIL8 || format == GL_DEPTH32F_STENCIL8;
		m_RE.glTexImage2D(GL_TEXTURE_2D, 0, format, m_ViewW, m_ViewH, 0, packed ? GL_DEPTH_STENCIL : GL_DEPTH_COMPONENT,
				format == GL_DEPTH32F_STENCIL8 ? GL_FLOAT_32_UNSIGNED_INT_24_8_REV : packed
						? GL_UNSIGNED_INT_24_8 : GL_UNSIGNED_INT, 0);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_DepthFBO);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, packed ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
				m_TexDepth, 0);
		m_RE.glDrawBuffer(GL_NONE);
		m_RE.glReadBuffer(GL_NONE);
		GLenum status = m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, source);
		m_RE.glBindTexture(GL_TEXTURE_2D, saved);
		if(status != GL_FRAMEBUFFER_COMPLETE)
		{
			m_DepthW = m_DepthH = 0;
			if(VolCaptureFailed("framebuffer status", (unsigned)status))
				m_Failed = true;
			return false;
		}
		m_DepthW = m_ViewW;
		m_DepthH = m_ViewH;
		m_DepthFormat = format;
	}
	while(m_RE.glGetError() != GL_NO_ERROR)
		;
	m_RE.glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
	m_RE.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_DepthFBO);
	if(rect)
		m_RE.glBlitFramebuffer(rect[0], rect[1], rect[0] + rect[2], rect[1] + rect[3], rect[0] - m_ViewX, rect[1] - m_ViewY,
				rect[0] - m_ViewX + rect[2], rect[1] - m_ViewY + rect[3], GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	else
		m_RE.glBlitFramebuffer(m_ViewX, m_ViewY, m_ViewX + m_ViewW, m_ViewY + m_ViewH, 0, 0, m_ViewW, m_ViewH,
				GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	GLenum blitError = m_RE.glGetError();
	bool blitted = blitError == GL_NO_ERROR;
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, source);
	if(!blitted)
	{
		m_DepthW = m_DepthH = 0;
		if(VolCaptureFailed("blit error", (unsigned)blitError))
			m_Failed = true;
	}
	else
	{
		s_VolCaptureFailures = 0;
		m_CaptureSerial++;
		m_CaptureFull = !rect;
		m_ReuseValid = m_ReuseWindow && !rect;
		m_ReuseFBO = source;
		m_ReuseView[0] = m_ViewX;
		m_ReuseView[1] = m_ViewY;
		m_ReuseView[2] = m_ViewW;
		m_ReuseView[3] = m_ViewH;
	}
	return blitted;
}

int AuVolClouds::AtmosphereRect(double radius, const GLint* viewport, int* rect) const
{
	double R = radius;
	const AuPoint c(-m_Eye.x, -m_Eye.y, -m_Eye.z);
	if(c.x*c.x + c.y*c.y + c.z*c.z <= R*R*1.0001)
		return 2;
	double cz = c.x*m_CamF.x + c.y*m_CamF.y + c.z*m_CamF.z;
	if(cz < -R)
		return 0;
	const double cs[2] = { c.x*m_CamR.x + c.y*m_CamR.y + c.z*m_CamR.z, c.x*m_CamU.x + c.y*m_CamU.y + c.z*m_CamU.z };
	const int size[2] = { viewport[2], viewport[3] };
	double lo[2], hi[2];
	int p0[2], p1[2];
	bool whole = true;
	for(int a=0; a<2; a++)
	{
		lo[a] = -1000000000.;
		hi[a] = 1000000000.;
		double d2 = cs[a]*cs[a] + cz*cz;
		if(d2 > R*R)
		{
			double t = sqrt(d2 - R*R);
			double zLo = cz*t + R*cs[a], zHi = cz*t - R*cs[a];
			if(zLo > 0.)
				lo[a] = (cs[a]*t - R*cz)/zLo/m_TanHalf[a]*.5 + .5;
			if(zHi > 0.)
				hi[a] = (cs[a]*t + R*cz)/zHi/m_TanHalf[a]*.5 + .5;
		}
		if(hi[a] <= lo[a] || hi[a] < 0. || lo[a] > 1.)
			return 0;
		p0[a] = MAX((int)floor(MAX(0., lo[a])*size[a] - 2.), 0);
		p1[a] = MIN(size[a], (int)ceil(MIN(hi[a], 1.)*size[a] + 2.));
		if(p1[a] <= p0[a])
			return 0;
		if(p0[a] > 0 || p1[a] < size[a])
			whole = false;
	}
	if((hi[0] - lo[0])*size[0] < 3. && (hi[1] - lo[1])*size[1] < 3.)
		return 0;
	if(whole)
		return 2;
	rect[0] = viewport[0] + p0[0];
	rect[1] = viewport[1] + p0[1];
	rect[2] = p1[0] - p0[0];
	rect[3] = p1[1] - p0[1];
	return 1;
}

bool AuVolClouds::CreateHistTargets(int width, int height)
{
	if(width == m_HistW && height == m_HistH)
		return m_HistOk;
	if(!m_QuarterFBO)
	{
		m_RE.glGenFramebuffers(1, &m_QuarterFBO);
		m_RE.glGenFramebuffers(2, m_HistFBO);
		m_RE.glGenTextures(1, &m_TexQColor);
		m_RE.glGenTextures(1, &m_TexQDist);
		m_RE.glGenTextures(2, m_TexHist);
		m_RE.glGenTextures(2, m_TexHistDist);
	}
	int qw = (width + 1)/2 > 0 ? (width + 1)/2 : 1, qh = (height + 1)/2 > 0 ? (height + 1)/2 : 1;
	struct Target
	{
		GLuint							tex;
		GLenum							format;
		GLenum							base;
		GLenum							filter;
		int								w;
		int								h;
	};
	const Target targets[6] =
	{
		{ m_TexQColor, GL_RGBA16F, GL_RGBA, GL_NEAREST, qw, qh },
		{ m_TexQDist, GL_RG32F, GL_RG, GL_NEAREST, qw, qh },
		{ m_TexHist[0], GL_RGBA16F, GL_RGBA, GL_LINEAR, width, height },
		{ m_TexHist[1], GL_RGBA16F, GL_RGBA, GL_LINEAR, width, height },
		{ m_TexHistDist[0], GL_RG32F, GL_RG, GL_NEAREST, width, height },
		{ m_TexHistDist[1], GL_RG32F, GL_RG, GL_NEAREST, width, height }
	};
	for(int i=0; i<6; i++)
	{
		m_RE.glBindTexture(GL_TEXTURE_2D, targets[i].tex);
		m_RE.glTexImage2D(GL_TEXTURE_2D, 0, targets[i].format, targets[i].w, targets[i].h, 0, targets[i].base, GL_FLOAT, 0);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, targets[i].filter);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, targets[i].filter);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	const GLenum buffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_QuarterFBO);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexQColor, 0);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, m_TexQDist, 0);
	m_RE.glDrawBuffers(2, buffers);
	bool complete = m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	for(int i=0; i<2; i++)
	{
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_HistFBO[i]);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexHist[i], 0);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, m_TexHistDist[i], 0);
		m_RE.glDrawBuffers(2, buffers);
		complete = complete && m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	}
	m_HistW = width;
	m_HistH = height;
	m_HistOk = complete;
	m_HistValid = false;
	return complete;
}

void AuVolClouds::CreateLowTargets(int width, int height)
{
	if(width == m_LowW && height == m_LowH)
		return;
	if(!m_MarchFBO)
	{
		m_RE.glGenFramebuffers(1, &m_MarchFBO);
		m_RE.glGenFramebuffers(1, &m_BlurFBO);
		m_RE.glGenTextures(1, &m_TexColor);
		m_RE.glGenTextures(1, &m_TexDist);
		m_RE.glGenTextures(1, &m_TexBlur);
	}
	if(!m_BlurHFBO)
	{
		m_RE.glGenFramebuffers(1, &m_BlurHFBO);
		m_RE.glGenTextures(1, &m_TexBlurH);
	}
	struct Target
	{
		GLuint							tex;
		GLenum							format;
		GLenum							base;
		GLenum							filter;
	};
	const Target targets[4] =
	{
		{ m_TexColor, GL_RGBA16F, GL_RGBA, GL_NEAREST },
		{ m_TexDist, GL_RG32F, GL_RG, GL_NEAREST },
		{ m_TexBlur, GL_RGBA16F, GL_RGBA, GL_LINEAR },
		{ m_TexBlurH, GL_RGBA16F, GL_RGBA, GL_NEAREST }
	};
	for(int i=0; i<4; i++)
	{
		m_RE.glBindTexture(GL_TEXTURE_2D, targets[i].tex);
		m_RE.glTexImage2D(GL_TEXTURE_2D, 0, targets[i].format, width, height, 0, targets[i].base, GL_FLOAT, 0);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, targets[i].filter);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, targets[i].filter);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_MarchFBO);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexColor, 0);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, m_TexDist, 0);
	const GLenum buffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
	m_RE.glDrawBuffers(2, buffers);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexBlur, 0);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BlurHFBO);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexBlurH, 0);
	m_LowW = width;
	m_LowH = height;
}

void AuVolClouds::BindTexture(AuGLSLVolCloud& p, const char* name, int unit, GLenum target, GLuint tex)
{
	m_RE.glActiveTexture(GL_TEXTURE0 + unit);
	m_RE.glBindTexture(target, tex);
	p.Set1i(name, unit);
}

void AuVolClouds::SetCommon(AuGLSLVolCloud& p, const AuVolCloudWorld& w)
{
	BindTexture(p, "texWxL", 10, GL_TEXTURE_2D, w.texLogWx);
	BindTexture(p, "texWx2", 11, GL_TEXTURE_2D, w.texWind);
	BindTexture(p, "texCloudNoise", 12, GL_TEXTURE_3D, m_TexNoise);
	p.Set2f("offWx", w.offSP, w.offVP);
	p.Set2f("wxCells", w.cells[0], w.cells[1]);
	p.Set1f("wxRadius", w.layerRadius);
	p.Set1f("wxNoiseAngle", -w.offVP*6.2831853f);
	p.Set4f("wxProfA", w.profA[0], w.profA[1], w.profA[2], w.profA[3]);
	p.Set4f("wxProfB", w.profB[0], w.profB[1], w.profB[2], w.profB[3]);
	p.Set3f("wxDustColor", w.dustColor[0], w.dustColor[1], w.dustColor[2]);
	p.Set1f("wxCloudScale", w.cloudScale);
	p.Set1f("wxLogRh", w.logRh);
	p.Set2f("wxWindRange", w.windLo, w.windHi);
	p.Set1i("labLevel2", 1);
	p.Set1f("wxLodOverride", -1.f);
	p.Set1i("stormCount", w.stormCount);
	m_RE.glUniform4fv(p.Location("stormC[0]"), 8, w.stormC);
	m_RE.glUniform4fv(p.Location("stormP[0]"), 8, w.stormP);
	float stormCos[8];
	for(int i=0; i<8; i++)
		stormCos[i] = cosf(w.stormC[i*4 + 3]);
	m_RE.glUniform1fv(p.Location("stormCos[0]"), 8, stormCos);
}

void AuVolClouds::SetCamera(AuGLSLVolCloud& p)
{
	p.Set3p("eyePos", m_Eye);
	p.Set3p("camF", m_CamF);
	p.Set3p("camR", m_CamR);
	p.Set3p("camU", m_CamU);
	p.Set2f("tanHalf", m_TanHalf[0], m_TanHalf[1]);
	p.Set2f("depthP", m_DepthP[0], m_DepthP[1]);
}

void AuVolClouds::SetRingShadow(AuGLSLVolCloud& p, const AuVolCloudWorld& w)
{
	p.Set1f("ringInner", w.ringInner);
	p.Set1f("ringOuter", w.ringId ? w.ringOuter : 0.f);
	BindTexture(p, "texRing", 3, GL_TEXTURE_2D, w.ringId ? RingProfile(w.ringId, w.ringSeed) : m_TexBlue);
}

void AuVolClouds::DrawShadow(const AuVolCloudWorld& w, float strength)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_CloudShadow);
	StateKeeper keep(m_RE);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_DST_COLOR, GL_ZERO);
	AuGLSLVolCloud& p = *m_Shadow;
	p.Use();
	SetCommon(p, w);
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	p.Set3p("sunPos", w.sunPos);
	p.Set1f("cloudRadius", w.layerRadius);
	p.Set1f("shadowStrength", strength);
	SetRingShadow(p, w);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
}

void AuVolClouds::DrawHaze(const AuVolCloudWorld& w, AuGLVAO& sphere, const AuMatrix4x4& pmv, float ambient)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_CloudHaze);
	if(w.profA[3] <= 0.f && w.profB[0] <= 0.f && w.profB[1] <= 0.f)
		return;
	StateKeeper keep(m_RE);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDepthFunc(GL_LEQUAL);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	AuGLSLVolCloud& p = *m_Haze;
	p.Use();
	SetCommon(p, w);
	p.SetMatrix("pmv", pmv);
	p.Set1f("ambient", ambient);
	p.Set3p("sunPos", w.sunPos);
	p.Set3f("sunColor", w.sunColor[0], w.sunColor[1], w.sunColor[2]);
	p.Set1f("sunAtten", w.sunAtten);
	p.Set1f("sunRadius", w.sunRadius);
	p.Set3p("eyePos", m_Eye);
	float low = w.layerRadius - w.surfRadius;
	const float alts[2] = { low*.35f, low*.75f };
	double eyeRadius = m_LightAt.Length();
	bool above = eyeRadius > w.surfRadius + alts[1];
	double band = MAX(100., (double)low*.1);
	for(int i=0; i<2; i++)
	{
		int layer = above ? i : 1 - i;
		if(m_Overhead && w.surfRadius + alts[layer] >= eyeRadius)
			continue;
		p.Set1f("layer", (float)layer);
		p.Set1f("layerOpacity", 1.1f);
		double below = MAX(MIN(1., (w.surfRadius + alts[layer] - eyeRadius)/band*.5 + .5), 0.);
		below = below*below*(3. - 2.*below);
		p.Set1f("eyeBelow", (float)below);
		p.Set1f("cloudLayerRadius", w.surfRadius + alts[layer]);
		sphere.DrawGL();
	}
}

void AuVolClouds::ClearBodies()
{
	m_BodyCount = 0;
}

void AuVolClouds::AddBody(const AuPoint& eyeCenter, double radius, quint32 id)
{
	if(m_BodyCount >= VOL_BODIES)
		return;
	m_BodyEye[m_BodyCount] = eyeCenter;
	m_BodyRadius[m_BodyCount] = radius;
	m_BodyId[m_BodyCount] = id;
	m_BodyCount++;
}

void AuVolClouds::FillAir(AuVolCloudWorld& w, const QColor& air, float density, float fog, double eyeAlt, float top, bool scatter)
{
	double H = top*.6;
	double peak = MAX(MAX(air.blueF(), air.greenF()), air.redF());
	const double n[3] = { air.redF()/peak, air.greenF()/peak, air.blueF()/peak };
	double dens = density/.5;
	double thin = w.ring ? .25 : 1.;
	double tau = .16*dens*thin, sunTau = .47*dens, fogK = (.02 + .06*fog)*thin;
	for(int c=0; c<3; c++)
	{
		w.airBeta[c] = (float)(sunTau*pow(n[c], 4)/H);
		w.airTint[c] = (float)(tau*pow(n[c], 2.5)/H);
	}
	w.airGain = w.ring ? 7.f : 3.4f;
	w.airPeak = w.ring ? .62f : 1.f;
	w.airMie = (float)(fogK*dens/H);
	w.airH = (float)H;
	w.airTop = top;
	w.eyeAlt = (float)eyeAlt;
	float s = 0.f;
	if(scatter && !m_ScatterFailed)
	{
		s = (float)(1. - (eyeAlt - top*.6)/(top*.4));
		s = s < 0.f ? 0.f : s > 1.f ? 1.f : s;
	}
	w.airStrength = s;
}

void AuVolClouds::FillLights(AuVolCloudWorld& w, const AuMatrix4x4& model, quint32 selfId, double surfRadius, float starLight)
{
	struct Item
	{
		AuPoint							pos;
		float							col[3];
		float							air;
		double							score;
	};
	Item items[MAX_SUNS + VOL_BODIES];
	int count = 0;
	AuPoint eye = model.UnProject(LightEyeHere());
	AuPoint up = eye;
	bool sphere = !w.ring;
	if(sphere)
		up.Unit();
	else
	{
		up = AuPoint(-eye.x, 0., w.ringR - eye.z);
		up.Unit();
	}
	float best[3] = { 0.f, 0.f, 0.f };
	AuPoint bestPos;
	double bestE = 0, bestAbove = 0;
	for(int i=0; i<MAX_SUNS; i++)
	{
		const AuGLSun& sun = m_RE.Sun(i);
		if(!sun.m_Enabled || !(sun.m_Attenuation > 0))
			continue;
		AuPoint pos = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
		AuPoint to(pos.x - eye.x, pos.y - eye.y, pos.z - eye.z);
		double dist2 = to.x*to.x + to.y*to.y + to.z*to.z;
		if(!(dist2 > 0))
			continue;
		to.Unit();
		double e = 1./(sun.m_Attenuation*dist2);
		Item& it = items[count++];
		it.pos = pos;
		it.col[0] = (float)(sun.m_ColorR*e);
		it.col[1] = (float)(sun.m_ColorG*e);
		it.col[2] = (float)(sun.m_ColorB*e);
		it.air = 1.f;
		double raw = MAX(MAX(it.col[2], it.col[1]), it.col[0]);
		double above = sphere ? (up.x*to.x + up.y*to.y + up.z*to.z + .15)/.3 : 1.;
		above = above < 0. ? 0. : above > 1. ? 1. : above;
		it.score = raw*(.02 + above);
		if(raw > bestE)
		{
			bestE = raw;
			bestPos = pos;
			bestAbove = above;
			for(int c=0; c<3; c++)
				best[c] = it.col[c];
		}
	}
	float bodyLight = 0.f;
	if(bestE > 0)
		for(int i=0; i<m_BodyCount; i++)
		{
			if(m_BodyId[i] == selfId)
				continue;
			AuPoint pos = model.UnProject(m_BodyEye[i].x, m_BodyEye[i].y, m_BodyEye[i].z);
			AuPoint to(pos.x - eye.x, pos.y - eye.y, pos.z - eye.z);
			double dist = to.Length();
			if(dist <= m_BodyRadius[i])
				continue;
			to.Unit();
			AuPoint toSun(bestPos.x - pos.x, bestPos.y - pos.y, bestPos.z - pos.z);
			toSun.Unit();
			double cosPhi = -(to.x*toSun.x + to.y*toSun.y + to.z*toSun.z);
			double phi = acos(cosPhi < -1. ? -1. : cosPhi > 1. ? 1. : cosPhi);
			double lambert = (sin(phi) + (PI - phi)*cos(phi))/PI;
			double ang = m_BodyRadius[i]/dist;
			double e = 2.6*sqrt(.3*ang*ang*(lambert > 0. ? lambert : 0.));
			e = e > 1. ? 1. : e;
			if(e < .004)
				continue;
			double above = sphere ? (up.x*to.x + up.y*to.y + up.z*to.z + .1)/.2 : 1.;
			above = above < 0. ? 0. : above > 1. ? 1. : above;
			bodyLight += (float)(e*above);
			if(above <= 0.)
				continue;
			Item& it = items[count++];
			it.pos = pos;
			float scale = (float)(e/bestE);
			for(int c=0; c<3; c++)
				it.col[c] = best[c]*scale;
			it.air = .3f;
			it.score = e*above;
		}
	w.lightCount = 0;
	while(w.lightCount < 4)
	{
		int top = -1;
		for(int i=0; i<count; i++)
			if(items[i].score > 0. && (top < 0 || items[i].score > items[top].score))
				top = i;
		if(top < 0)
			break;
		int n = w.lightCount++;
		w.lightPos[n*3] = (float)items[top].pos.x;
		w.lightPos[n*3 + 1] = (float)items[top].pos.y;
		w.lightPos[n*3 + 2] = (float)items[top].pos.z;
		for(int c=0; c<3; c++)
			w.lightCol[n*3 + c] = items[top].col[c];
		w.lightAir[n] = items[top].air;
		items[top].score = 0.;
	}
	Q_UNUSED(surfRadius);
	w.airGlow = starLight*.14f;
	w.ambientDay = .5f;
	w.ambientDark = starLight*.07f + bodyLight*.05f;
	w.ambientSun[0] = (float)bestPos.x;
	w.ambientSun[1] = (float)bestPos.y;
	w.ambientSun[2] = (float)bestPos.z;
	w.airLift = w.ring ? 0.f : bodyLight*(1.f - (float)bestAbove);
	if(w.airLift > .025f)
		w.airLift = .025f;
}

void AuVolClouds::SetAir(AuGLSLVolCloud& p, const AuVolCloudWorld& w)
{
	p.Set3f("airBeta", w.airBeta[0], w.airBeta[1], w.airBeta[2]);
	p.Set3f("airTint", w.airTint[0], w.airTint[1], w.airTint[2]);
	p.Set1f("airGain", w.airGain);
	p.Set1f("airPeak", w.airPeak);
	p.Set1f("airMie", w.airMie);
	p.Set1f("airH", w.airH);
	p.Set1f("airStrength", w.airStrength);
	p.Set3f("airGlow", w.airGlow, w.airGlow, w.airGlow);
	p.Set1f("airGround", w.surfRadius);
	p.Set1i("lightCount", w.lightCount);
	m_RE.glUniform3fv(p.Location("lightPos[0]"), 4, w.lightPos);
	m_RE.glUniform3fv(p.Location("lightCol[0]"), 4, w.lightCol);
	m_RE.glUniform1fv(p.Location("lightAir[0]"), 4, w.lightAir);
	p.Set1f("ambientDay", w.ambientDay);
	p.Set1f("ambientDark", w.ambientDark);
	p.Set3f("ambientSun", w.ambientSun[0], w.ambientSun[1], w.ambientSun[2]);
	p.Set1f("airLift", w.airLift);
	p.Set1f("cloudGain", 1.f);
}

void AuVolClouds::SetRing(AuGLSLVolCloud& p, const AuVolCloudWorld& w)
{
	p.Set1f("ringR", w.ringR);
	p.Set1f("ringAngle", w.ringAngle);
	p.Set1f("ringBandY", w.ringBandY);
	p.Set1f("ringNoiseLen", w.ringNoiseLen);
	p.Set1f("ringLayerAlt", w.ringLayerAlt);
	p.Set1f("ringLift", w.ringLift);
	p.Set1f("ringPanelAngle", w.ringPanelAngle);
	p.Set1f("ringPanelCount", w.ringPanelCount);
	p.Set3f("ringPanelX", w.ringPanelX[0], w.ringPanelX[1], w.ringPanelX[2]);
	p.Set3f("ringPanelY", w.ringPanelY[0], w.ringPanelY[1], w.ringPanelY[2]);
	p.Set3p("ringSun", w.sunPos);
	p.Set1f("eyeAlt", w.eyeAlt);
}

void AuVolClouds::Composite(int, int, float fade, GLint framebuffer, GLuint color, GLuint dist)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_CloudComposite);
	{
		AuGLSLVolCloud& p = *m_Blur;
		p.Use();
		BindTexture(p, "texDist", 2, GL_TEXTURE_2D, dist);
		p.Set1i("blurOn", 1);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BlurHFBO);
		BindTexture(p, "texCur", 0, GL_TEXTURE_2D, color);
		m_RE.glUniform2i(p.Location("blurAxis"), 1, 0);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO);
		BindTexture(p, "texCur", 0, GL_TEXTURE_2D, m_TexBlurH);
		m_RE.glUniform2i(p.Location("blurAxis"), 0, 1);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}

	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	m_RE.glViewport(m_ViewX, m_ViewY, m_ViewW, m_ViewH);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	{
		AuGLSLVolCloud& p = *m_Up;
		p.Use();
		BindTexture(p, "texCloud", 0, GL_TEXTURE_2D, m_TexBlur);
		BindTexture(p, "texDist", 1, GL_TEXTURE_2D, dist);
		BindTexture(p, "texDepth", 2, GL_TEXTURE_2D, m_TexDepth);
		SetCamera(p);
		p.Set1f("fade", fade);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
}

void AuVolClouds::DrawOcclusion()
{
	int lowW = m_ViewW/2 > 0 ? m_ViewW/2 : 1, lowH = m_ViewH/2 > 0 ? m_ViewH/2 : 1;
	if(!m_AOFBO[0])
	{
		m_RE.glGenFramebuffers(2, m_AOFBO);
		m_RE.glGenTextures(2, m_TexAO);
	}
	if(lowW != m_AOW || lowH != m_AOH)
	{
		for(int i=0; i<2; i++)
		{
			m_RE.glBindTexture(GL_TEXTURE_2D, m_TexAO[i]);
			m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, lowW, lowH, 0, GL_RGBA, GL_FLOAT, 0);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AOFBO[i]);
			m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexAO[i], 0);
		}
		m_AOW = lowW;
		m_AOH = lowH;
	}
	m_RE.glViewport(0, 0, lowW, lowH);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AOFBO[0]);
	{
		AuGLSLVolCloud& p = *m_AO;
		p.Use();
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		BindTexture(p, "texBlue", 8, GL_TEXTURE_2D, m_TexBlue);
		p.Set2f("tanHalf", m_TanHalf[0], m_TanHalf[1]);
		p.Set2f("depthP", m_DepthP[0], m_DepthP[1]);
		p.Set1f("aoRadius", 14.f);
		p.Set1i("aoLow", 0);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AOFBO[1]);
	{
		AuGLSLVolCloud& p = *m_AOBlur;
		p.Use();
		BindTexture(p, "texAO", 0, GL_TEXTURE_2D, m_TexAO[0]);
		m_RE.glUniform2i(p.Location("blurAxis"), 1, 0);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_AOFBO[0]);
		BindTexture(p, "texAO", 0, GL_TEXTURE_2D, m_TexAO[1]);
		m_RE.glUniform2i(p.Location("blurAxis"), 0, 1);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
}

void AuVolClouds::SetLut(AuGLSLVolCloud& p)
{
	p.Set3p("lutUp", m_LutUp);
	p.Set3p("lutE", m_LutE);
	p.Set3p("lutN", m_LutN);
	p.Set1f("lutHorizon", m_LutHorizon);
}

static double RingAltAt(const AuVolCloudWorld& w, const AuPoint& camera, const AuPoint& p)
{
	double R = w.ringR;
	double rc = sqrt(camera.x*camera.x + (camera.z - R)*(camera.z - R)), rp = sqrt(p.x*p.x + (p.z - R)*(p.z - R));
	return w.eyeAlt + (rc - rp);
}

bool AuVolClouds::BuildAirLut(const AuVolCloudWorld& w)
{
	int nx = 192, ny = 96*(w.ring ? 2 : 1), nz = 32;
	if(!m_LutFBO)
	{
		m_RE.glGenFramebuffers(1, &m_LutFBO);
		m_RE.glGenTextures(1, &m_TexLut);
		m_RE.glGenTextures(1, &m_TexLutCarry);
	}
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_LutFBO);
	if(m_LutDim[0] != nx || m_LutDim[1] != ny || m_LutDim[2] != nz)
	{
		m_RE.glActiveTexture(GL_TEXTURE5);
		m_RE.glBindTexture(GL_TEXTURE_3D, m_TexLut);
		m_RE.glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, nx, ny, nz, 0, GL_RGBA, GL_FLOAT, 0);
		m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		m_RE.glBindTexture(GL_TEXTURE_3D, 0);
		m_RE.glActiveTexture(GL_TEXTURE4);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_TexLutCarry);
		m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, nx, ny, 0, GL_RGBA, GL_FLOAT, 0);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		for(int i=0; i<8; i++)
			m_RE.glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, m_TexLut, 0, i);
		static const GLenum buffers[8] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3,
				GL_COLOR_ATTACHMENT4, GL_COLOR_ATTACHMENT5, GL_COLOR_ATTACHMENT6, GL_COLOR_ATTACHMENT7 };
		m_RE.glDrawBuffers(8, buffers);
		m_RE.glReadBuffer(GL_COLOR_ATTACHMENT7);
		GLenum status = m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if(status != GL_FRAMEBUFFER_COMPLETE)
		{
			qDebug("AuVolClouds::BuildAirLut - framebuffer status 0x%x", (unsigned)status);
			m_LutFailed = true;
			return false;
		}
		m_LutDim[0] = nx;
		m_LutDim[1] = ny;
		m_LutDim[2] = nz;
	}
	AuPoint from = m_Overhead ? m_LightAt : m_Eye;
	double r = from.Length(), R = w.surfRadius;
	m_LutUp = AuPoint(from.x/r, from.y/r, from.z/r);
	AuPoint e(-m_LutUp.y, m_LutUp.x, 0.);
	double el = sqrt(e.x*e.x + e.y*e.y);
	if(el < .000001)
	{
		e = AuPoint(1., 0., 0.);
		el = 1.;
	}
	m_LutE = AuPoint(e.x/el, e.y/el, 0.);
	m_LutN = AuPoint(m_LutUp.y*m_LutE.z - m_LutUp.z*m_LutE.y, m_LutUp.z*m_LutE.x - m_LutUp.x*m_LutE.z,
			m_LutUp.x*m_LutE.y - m_LutUp.y*m_LutE.x);
	m_LutHorizon = r > R ? (float)-acos(R/r) : -1.5707963f;
	if(w.ring)
	{
		m_LutUp = AuPoint(-from.x, 0., w.ringR - from.z);
		m_LutUp.Unit();
		m_LutE = AuPoint(0., 1., 0.);
		m_LutN = AuPoint(m_LutUp.y*m_LutE.z - m_LutUp.z*m_LutE.y, m_LutUp.z*m_LutE.x - m_LutUp.x*m_LutE.z,
				m_LutUp.x*m_LutE.y - m_LutUp.y*m_LutE.x);
		m_LutHorizon = 0.f;
	}
	m_RE.glViewport(0, 0, nx, ny);
	AuGLSLVolCloud& p = w.ring ? *m_RingAirLut : *m_AirLut;
	p.Use();
	if(w.ring)
	{
		SetCommon(p, w);
		SetRing(p, w);
		p.Set1f("eyeAlt", (float)RingAltAt(w, m_Eye, from));
		p.Set1f("airTopAlt", w.airTop);
	}
	SetAir(p, w);
	SetLut(p);
	p.Set3p("eyePos", from);
	p.Set1f("airTopR", w.surfRadius + w.airTop);
	p.Set1i("lutSteps", 1);
	p.Set1f("lutZ", (float)nz);
	BindTexture(p, "texCarry", 4, GL_TEXTURE_2D, m_TexLutCarry);
	m_RE.glBindVertexArray(m_EmptyVAO);
	for(int pass=0; pass<nz/8; pass++)
	{
		if(pass)
			for(int i=0; i<8; i++)
				m_RE.glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, m_TexLut, 0, pass*8 + i);
		p.Set1i("lutPass", pass);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		if(pass + 1 < nz/8)
			m_RE.glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, nx, ny);
	}
	for(int i=0; i<8; i++)
		m_RE.glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, m_TexLut, 0, i);
	return true;
}

void AuVolClouds::DrawScatter(const AuVolCloudWorld& w)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_AirScatter);
	StateKeeper keep(m_RE);
	if(!CopyScene(keep.Framebuffer()))
	{
		m_ScatterFailed = true;
		return;
	}
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_FALSE);
	DrawOcclusion();
	AuPoint lutFrom = m_Overhead ? m_LightAt : m_Eye;
	bool airOff = !w.ring && AuGLSLShader::ExpGraphics() && AuExpAtmo::AirActive();
	bool lut = !airOff && !m_LutFailed && (w.ring ? m_RingLutOk && RingAltAt(w, m_Eye, lutFrom) > 0. :
			m_LutOk && lutFrom.Length() > w.surfRadius) && BuildAirLut(w);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, keep.Framebuffer());
	m_RE.glViewport(m_ViewX, m_ViewY, m_ViewW, m_ViewH);
	AuGLSLVolCloud& p = w.ring ? (lut ? *m_RingScatterLut : *m_RingScatter) : lut ? *m_ScatterLut : *m_Scatter;
	p.Use();
	p.Set1f("airOff", airOff ? 1.f : 0.f);
	if(lut)
	{
		BindTexture(p, "texAirLut", 5, GL_TEXTURE_3D, m_TexLut);
		SetLut(p);
		p.Set3f("lutSize", (float)m_LutDim[0], (float)m_LutDim[1], (float)m_LutDim[2]);
	}
	if(w.ring)
	{
		SetCommon(p, w);
		SetRing(p, w);
		p.Set1f("airTopAlt", w.airTop);
		p.Set1f("airFromOn", m_Overhead ? 1.f : 0.f);
		p.Set3p("airFromRel", AuPoint(m_LightAt.x - m_Eye.x, m_LightAt.y - m_Eye.y, m_LightAt.z - m_Eye.z));
		p.Set1f("airFromAlt", (float)RingAltAt(w, m_Eye, m_LightAt));
	}
	else
		p.Set1f("airTopR", w.surfRadius + w.airTop);
	SetAir(p, w);
	SetCamera(p);
	if(!w.ring)
	{
		p.Set1f("airFromOn", m_Overhead ? 1.f : 0.f);
		p.Set3p("airFromRel", AuPoint(m_LightAt.x - m_Eye.x, m_LightAt.y - m_Eye.y, m_LightAt.z - m_Eye.z));
	}
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	BindTexture(p, "texScene", 7, GL_TEXTURE_2D, m_TexCopy);
	BindTexture(p, "texAO", 6, GL_TEXTURE_2D, m_TexAO[0]);
	p.Set1f("aoStrength", .62f);
	BindTexture(p, "texBlue", 8, GL_TEXTURE_2D, m_TexBlue);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	if(lut)
	{
		m_RE.glActiveTexture(GL_TEXTURE5);
		m_RE.glBindTexture(GL_TEXTURE_3D, 0);
	}
}

int AuVolClouds::s_WaterMode = -1;
int AuVolClouds::s_GiantMode = -1;
int AuVolClouds::s_AtmMode = -1;
int AuVolClouds::s_BeltMode = -1;
int AuVolClouds::s_NebulaMode = -1;
int AuVolClouds::s_NebulaQuality = 1;
int AuVolClouds::s_WormholeMode = -1;
int AuVolClouds::s_WormholeQuality = 1;
bool AuVolClouds::s_Classic = false;
bool AuVolClouds::s_WormholeViewerInside = false;

AuPoint AuVolClouds::s_LightEye(0, 0, 0);
bool AuVolClouds::s_LightEyeOn = false;

void AuVolClouds::SetLightEye(const AuPoint& eyeSpace, bool on)
{
	s_LightEyeOn = on;
	s_LightEye = on ? eyeSpace : AuPoint(0, 0, 0);
}

bool AuVolClouds::LightEyeOn()
{
	return s_LightEyeOn;
}

const AuPoint& AuVolClouds::LightEye()
{
	return s_LightEye;
}

AuPoint AuVolClouds::LightEyeHere() const
{
	return s_LightEyeOn ? s_LightEye : m_RE.EyeLocation();
}

void AuVolClouds::SetClassic(bool on)
{
	s_Classic = on;
}

bool AuVolClouds::Classic()
{
	return s_Classic;
}

int AuVolClouds::NebulaMode()
{
	return s_NebulaMode;
}

void AuVolClouds::SetNebulaMode(int mode)
{
	s_NebulaMode = !s_Classic && mode == 1 ? 1 : 0;
}

int AuVolClouds::NebulaQuality()
{
	return s_NebulaQuality;
}

void AuVolClouds::SetNebulaQuality(int quality)
{
	s_NebulaQuality = quality < 0 ? 0 : quality > 2 ? 2 : quality;
}

bool AuVolClouds::DrawNebulaFog(const AuVolNebFog& f, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	if(!Ready())
		return false;
	if(!m_NebFogTried)
	{
		m_NebFogTried = true;
		GLint current = 0;
		m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &current);
		const AuGLSLProgramOpt opt(m_RE.MaxLights(), &m_RE.GLSL());
		m_NebFog = new AuGLSLVolCloud("VolCloudQuad.v", "NebulaFog.f");
		AuGLSLHoldSource(true);
		m_NebFog->Build(m_RE, opt);
		AuGLSLHoldSource(false);
		m_RE.glUseProgram(current);
		if(!m_NebFog->Linked())
			qWarning("AuVolClouds::DrawNebulaFog - NebulaFog did not link");
	}
	if(!m_NebFog || !m_NebFog->Linked())
		return false;
	if(f.density <= 0.f || f.fade <= 0.f)
		return true;
	if(!Capture(projection, model))
		return false;
	StateKeeper keep(m_RE);
	int quality = s_NebulaQuality < 0 ? 1 : s_NebulaQuality;
	int divisor = (quality >= 2 ? 1 : quality == 1 ? 2 : 4);
	int lowW = m_ViewW/divisor > 0 ? m_ViewW/divisor : 1, lowH = m_ViewH/divisor > 0 ? m_ViewH/divisor : 1;
	CreateLowTargets(lowW, lowH);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glViewport(0, 0, lowW, lowH);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_MarchFBO);
	{
		AuGpuPassScope gpuMarch(AuPerfTimers::GP_CloudMarch);
		AuGLSLVolCloud& p = *m_NebFog;
		p.Use();
		SetCamera(p);
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		BindTexture(p, "texBlue", 8, GL_TEXTURE_2D, m_TexBlue);
		BindTexture(p, "texNoise", 7, GL_TEXTURE_3D, m_TexNoise);
		p.Set1i("volSamples", quality >= 2 ? 56 : quality == 1 ? 32 : 20);
		p.Set3f("nebColor", f.color[0], f.color[1], f.color[2]);
		p.Set1f("nebDensity", f.density);
		p.Set1f("reach", f.reach);
		p.Set1f("cellFeet", f.reach*.26f);
		p.Set1f("nearFeet", f.reach*.004f);
		float s = f.seed;
		p.Set3f("seedOffset", fmodf(s*.618034f, 1.f)*17.f, fmodf(s*.414214f, 1.f)*17.f, fmodf(s*.732051f, 1.f)*17.f);
		double days = (double)QDateTime::currentMSecsSinceEpoch()/86400000.;
		p.Set3f("drift", (float)fmod(days*.7, 100.), (float)fmod(days*.3, 100.), (float)-fmod(days*.5, 100.));
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	Composite(lowW, lowH, f.fade, keep.Framebuffer(), m_TexColor, m_TexDist);
	return true;
}

int AuVolClouds::WormholeMode()
{
	return s_WormholeMode;
}

void AuVolClouds::SetWormholeMode(int mode)
{
	s_WormholeMode = !s_Classic && mode == 1 ? 1 : 0;
}

int AuVolClouds::WormholeQuality()
{
	return s_WormholeQuality;
}

void AuVolClouds::SetWormholeQuality(int quality)
{
	s_WormholeQuality = quality < 0 ? 0 : quality > 2 ? 2 : quality;
}

static QElapsedTimer s_WormholeClock;

void AuVolClouds::SetWormholeViewerInside(bool inside)
{
	s_WormholeViewerInside = inside;
}

bool AuVolClouds::DrawWormhole(const AuVolWormhole& w, GLuint art, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	if(!art || !Ready())
		return false;
	if(!m_WormTried)
	{
		m_WormTried = true;
		GLint current = 0;
		m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &current);
		const AuGLSLProgramOpt opt(m_RE.MaxLights(), &m_RE.GLSL());
		m_WormVol = new AuGLSLVolCloud("VolCloudQuad.v", "WormholeVolume.f");
		m_WormLens = new AuGLSLVolCloud("VolCloudQuad.v", "WormholeLens.f");
		m_WormSpark = new AuGLSLVolCloud("WormholeSpark.v", "WormholeSpark.f");
		AuGLSLHoldSource(true);
		m_WormVol->Build(m_RE, opt);
		m_WormLens->Build(m_RE, opt);
		m_WormSpark->Build(m_RE, opt);
		AuGLSLHoldSource(false);
		m_RE.glUseProgram(current);
		if(!m_WormVol->Linked())
			qWarning("AuVolClouds::DrawWormhole - WormholeVolume did not link");
	}
	if(!m_WormVol || !m_WormVol->Linked())
		return false;

	double zMid = (w.shape == 1 ? 0. : 2.6)*w.scale[2];
	AuPoint e = model.Project(AuPoint(0., 0., zMid));
	double bound = 11.*MAX(w.scale[2], w.scale[0]);
	if(e.z > 0. && e.Length() > bound)
		return true;
	if(!Capture(projection, model))
		return false;
	StateKeeper keep(m_RE);
	int quality = s_WormholeQuality < 0 ? 1 : s_WormholeQuality;
	if(!s_WormholeClock.isValid())
		s_WormholeClock.start();
	float timeSec = (float)(s_WormholeClock.elapsed()/1000.);

	if(quality >= 1 && !s_WormholeViewerInside && m_WormLens && m_WormLens->Linked() && e.z < 0.)
	{
		double ndcX = (projection[0]*e.x + projection[8]*e.z + projection[12])/(-e.z);
		double ndcY = (projection[5]*e.y + projection[9]*e.z + projection[13])/(-e.z);
		double radPx = 6.*w.scale[0]/(-e.z)*projection[5]*m_ViewH*.5;
		if(radPx > 2. && radPx < m_ViewH*2. && CopyScene(keep.Framebuffer()))
		{
			m_RE.glBindFramebuffer(GL_FRAMEBUFFER, keep.Framebuffer());
			m_RE.glViewport(m_ViewX, m_ViewY, m_ViewW, m_ViewH);
			m_RE.glDisable(GL_DEPTH_TEST);
			m_RE.glDepthMask(GL_FALSE);
			m_RE.glDisable(GL_CULL_FACE);
			m_RE.glEnable(GL_BLEND);
			m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			m_RE.glBindVertexArray(m_EmptyVAO);
			AuGLSLVolCloud& p = *m_WormLens;
			p.Use();
			BindTexture(p, "texCopy", 0, GL_TEXTURE_2D, m_TexCopy);
			p.Set2f("lensCenter", (float)(m_ViewX + (ndcX*.5 + .5)*m_ViewW), (float)(m_ViewY + (ndcY*.5 + .5)*m_ViewH));
			p.Set1f("lensRadius", (float)radPx);
			p.Set1f("lensAmount", .6f);
			p.Set4f("viewRect", (float)m_ViewX, (float)m_ViewY, (float)m_ViewW, (float)m_ViewH);
			m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		}
	}

	int divisor = (quality >= 2 ? 1 : quality == 1 ? 2 : 4);
	int lowW = m_ViewW/divisor > 0 ? m_ViewW/divisor : 1, lowH = m_ViewH/divisor > 0 ? m_ViewH/divisor : 1;
	CreateLowTargets(lowW, lowH);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glViewport(0, 0, lowW, lowH);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_MarchFBO);
	{
		AuGpuPassScope gpuMarch(AuPerfTimers::GP_CloudMarch);
		AuGLSLVolCloud& p = *m_WormVol;
		p.Use();
		SetCamera(p);
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		BindTexture(p, "texBlue", 8, GL_TEXTURE_2D, m_TexBlue);
		BindTexture(p, "texNoise", 7, GL_TEXTURE_3D, m_TexNoise);
		BindTexture(p, "texArt", 6, GL_TEXTURE_2D, art);
		p.Set1f("pixelAngle", m_TanHalf[1]*2.f/m_ViewH);
		p.Set1i("volSamples", quality >= 2 ? 80 : quality == 1 ? 56 : 32);
		p.Set3f("wScale", w.scale[0], w.scale[1], w.scale[2]);
		p.Set1i("wShape", w.shape);
		p.Set1f("wGlow", w.glow);
		p.Set1f("wSwirl", w.swirl);
		p.Set1f("wArms", w.arms);
		p.Set1f("wTwist", w.twist);
		p.Set1f("wArcs", w.arcs);
		p.Set1f("wSpin", w.spin);
		p.Set1f("wTime", timeSec);
		p.Set3f("wHot", w.hot[0], w.hot[1], w.hot[2]);
		p.Set3f("wArc", w.arc[0], w.arc[1], w.arc[2]);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	Composite(lowW, lowH, 1.f, keep.Framebuffer(), m_TexColor, m_TexDist);

	if(m_WormSpark && m_WormSpark->Linked())
	{
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, keep.Framebuffer());
		m_RE.glViewport(m_ViewX, m_ViewY, m_ViewW, m_ViewH);
		m_RE.glEnable(GL_DEPTH_TEST);
		m_RE.glDepthFunc(GL_LEQUAL);
		m_RE.glDepthMask(GL_FALSE);
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_ONE, GL_ONE);
		m_RE.glEnable(GL_PROGRAM_POINT_SIZE);
		m_RE.glBindVertexArray(m_EmptyVAO);
		AuGLSLVolCloud& p = *m_WormSpark;
		p.Use();
		p.SetMatrix("pm", projection*model);
		p.Set3f("wScale", w.scale[0], w.scale[1], w.scale[2]);
		p.Set1i("wShape", w.shape);
		p.Set1f("wTime", timeSec);
		p.Set1f("wSwirl", w.swirl);
		p.Set1f("wSpin", w.spin);
		p.Set1f("wArms", w.arms);
		p.Set1f("wInflow", w.inflow);
		p.Set1f("pxScale", m_ViewH*.5f/m_TanHalf[1]);
		p.Set1f("sizeFeet", w.scale[0]*.14f);
		float sparkK = 1.f;
		if(AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive())
		{
			double px = e.z < 0. ? 6.*w.scale[0]/(-e.z)*projection[5]*m_ViewH*.5 : 0.;
			sparkK = (float)MAX(MIN(1., px/80.), .08);
		}
		p.Set3f("sparkColor", w.spark[0]*sparkK, w.spark[1]*sparkK, w.spark[2]*sparkK);
		m_RE.glDrawArrays(GL_POINTS, 0, quality >= 2 ? 1400 : quality == 1 ? 900 : 500);
		m_RE.glDisable(GL_PROGRAM_POINT_SIZE);
	}
	return true;
}

int AuVolClouds::BeltMode()
{
	return s_BeltMode;
}

void AuVolClouds::SetBeltMode(int mode)
{
	s_BeltMode = !s_Classic && mode == 1 ? 1 : 0;
}

int AuVolClouds::AtmMode()
{
	return s_AtmMode;
}

void AuVolClouds::SetAtmMode(int mode)
{
	s_AtmMode = !s_Classic && mode == 1 ? 1 : 0;
}

int AuVolClouds::GiantMode()
{
	return s_GiantMode;
}

void AuVolClouds::SetGiantMode(int mode)
{
	s_GiantMode = !s_Classic && mode == 1 ? 1 : 0;
}
float AuVolClouds::s_LandPeak = 0.f;

float AuVolClouds::LandPeak()
{
	return s_LandPeak;
}

void AuVolClouds::SetLandPeak(float feet)
{
	s_LandPeak = feet;
}

int AuVolClouds::WaterMode()
{
	return s_WaterMode;
}

void AuVolClouds::SetWaterMode(int mode)
{
	s_WaterMode = !s_Classic && (mode == 1 || mode == 2) ? mode : 0;
}

GLuint AuVolClouds::RingProfile(quint32 id, float seed)
{
	QHash<quint32, GLuint>::const_iterator found = m_RingProfiles.constFind(id);
	if(found != m_RingProfiles.cend())
		return *found;
	int size = 4096;
	QVector<unsigned char> pixels(size*4);
	struct Line
	{
		static float Hash(float q)
		{
			float s = sinf(q*127.1f + 311.7f)*43758.5453f;
			return s - floorf(s);
		}
		static float Noise(float q)
		{
			float i = floorf(q);
			float f = q - i;
			f = f*f*(3.f - 2.f*f);
			return Hash(i)*(1.f - f) + Hash(i + 1.f)*f;
		}
		static float Layers(float q, int count)
		{
			float sum = 0.f, weight = .5f, total = 0.f;
			for(int i=0; i<count; i++)
			{
				sum += Noise(q + i*17.3f)*weight;
				total += weight;
				weight *= .62f;
				q *= 2.17f;
			}
			return sum/total;
		}
	};
	float regionEdge[12], regionLevel[12];
	float place = 0.f;
	for(int i=0; i<12; i++)
	{
		place += .03f + .16f*Line::Hash(seed*91.f + i*7.7f);
		regionEdge[i] = place;
		regionLevel[i] = .38f + .62f*Line::Hash(seed*53.f + i*3.3f);
	}
	const float thin[4] = { .13f + seed*.1f, .36f + seed*.08f, .71f + seed*.09f, .9f - seed*.06f };
	float gapA = .22f + fmodf(seed*7.31f, 1.f)*.2f, gapB = .58f + fmodf(seed*13.7f, 1.f)*.25f;
	for(int i=0; i<size; i++)
	{
		float x = (float)i/(size - 1);
		float level = regionLevel[0];
		for(int r=1; r<12; r++)
		{
			float t = MAX(MIN(1.f, (x*place - regionEdge[r - 1])/.012f + .5f), 0.f);
			level += (regionLevel[r] - level)*t*t*(3.f - 2.f*t);
		}
		float bands = Line::Layers(x*34.f + seed*61.f, 6);
		float fine = Line::Layers(x*310.f + seed*29.f, 5);
		float v = level*(.62f + .62f*bands)*(.74f + .52f*fine);
		float g1 = (x - gapA)/.009f, g2 = (x - gapB)/.0045f;
		v *= 1.f - .98f*expf(-g1*g1);
		v *= 1.f - .95f*expf(-g2*g2);
		for(int g=0; g<4; g++)
		{
			float d = (x - thin[g])/.0016f;
			v *= 1.f - .8f*expf(-d*d);
		}
		float edge = MIN(x, 1.f - x);
		v *= MAX(MIN(1.f, edge/.025f), 0.f);
		float tone = .44f + .17f*Line::Layers(x*9.f + seed*17.f, 4);
		float warm = (Line::Layers(x*5.f + seed*43.f, 3) - .5f)*.16f;
		pixels[i*4] = (unsigned char)(MAX(MIN(1.f, tone + warm), 0.f)*255.f);
		pixels[i*4 + 1] = (unsigned char)(MAX(MIN(1.f, tone), 0.f)*255.f);
		pixels[i*4 + 2] = (unsigned char)(MAX(MIN(1.f, tone - warm), 0.f)*255.f);
		pixels[i*4 + 3] = (unsigned char)(MAX(MIN(1.f, v), 0.f)*255.f);
	}
	GLint saved = 0;
	m_RE.glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
	GLuint tex = 0;
	m_RE.glGenTextures(1, &tex);
	m_RE.glBindTexture(GL_TEXTURE_2D, tex);
	m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	m_RE.glGenerateMipmap(GL_TEXTURE_2D);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	m_RE.glBindTexture(GL_TEXTURE_2D, saved);
	m_RingProfiles.insert(id, tex);
	return tex;
}

void AuVolClouds::CreateRock()
{
	QVector<float> tris;
	const float corners[6][3] = { {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1} };
	const int faces[8][3] = { {0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5} };
	const int levels[4] = { 2, 3, 4, 8 };
	struct Rough
	{
		static void Put(QVector<float>& out, float x, float y, float z)
		{
			float l = sqrtf(x*x + y*y + z*z);
			x /= l;
			y /= l;
			z /= l;
			float crag = fabsf(sinf(x*7.3f + y*2.1f + 1.f))*.13f + fabsf(sinf(y*11.f - z*4.f + 2.f))*.07f;
			float bump = .74f + crag + .2f*sinf(x*3.1f + 1.f)*sinf(y*2.7f + 2.f) + .12f*sinf(z*3.9f + x*2.f);
			out.push_back(x*bump);
			out.push_back(y*bump);
			out.push_back(z*bump);
		}
	};
	for(int level=0; level<4; level++)
	{
	int steps = levels[level];
	m_RockFirst[level] = (int)tris.size()/3;
	for(int f=0; f<8; f++)
	{
		const float* A = corners[faces[f][0]];
		const float* B = corners[faces[f][1]];
		const float* D = corners[faces[f][2]];
		for(int i=0; i<steps; i++)
			for(int j=0; j<steps - i; j++)
			{
				float u0 = (float)i/steps, v0 = (float)j/steps, s = 1.f/steps;
				const float t[6][2] = { {u0, v0}, {u0 + s, v0}, {u0, v0 + s}, {u0 + s, v0}, {u0 + s, v0 + s}, {u0, v0 + s} };
				int count = i + j < steps - 1 ? 6 : 3;
				for(int k=0; k<count; k++)
				{
					float w = 1.f - t[k][0] - t[k][1];
					Rough::Put(tris, A[0]*w + B[0]*t[k][0] + D[0]*t[k][1], A[1]*w + B[1]*t[k][0] + D[1]*t[k][1],
							A[2]*w + B[2]*t[k][0] + D[2]*t[k][1]);
				}
			}
	}
	m_RockCount[level] = (int)tris.size()/3 - m_RockFirst[level];
	}
	m_RE.glGenVertexArrays(1, &m_RockVAO);
	m_RE.glGenBuffers(1, &m_RockVBO);
	m_RE.glGenBuffers(1, &m_RockIds);
	m_RE.glBindVertexArray(m_RockVAO);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, m_RockVBO);
	m_RE.glBufferData(GL_ARRAY_BUFFER, tris.size()*sizeof(float), tris.data(), GL_STATIC_DRAW);
	m_RE.glEnableVertexAttribArray(0);
	m_RE.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, m_RockIds);
	m_RE.glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 0, 0);
	typedef void (QOPENGLF_APIENTRYP DivisorFn)(GLuint, GLuint);
	DivisorFn divisor = (DivisorFn)QOpenGLContext::currentContext()->getProcAddress("glVertexAttribDivisor");
	if(!divisor)
		divisor = (DivisorFn)QOpenGLContext::currentContext()->getProcAddress("glVertexAttribDivisorARB");
	m_RockDivisor = divisor != 0;
	if(divisor)
		divisor(1, 1);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, 0);
}

bool AuVolClouds::DrawRing(const AuVolRing& r, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	if(!Ready() || !m_Ring || !m_Ring->Linked() || !m_Rock || !m_Rock->Linked())
		return false;
	StateKeeper keep(m_RE);
	GLuint profile = RingProfile(r.id, r.seed);
	if(!m_RockVAO)
		CreateRock();
	float ringTime = (float)(QDateTime::currentMSecsSinceEpoch() % 86400000)/1000.f;
	AuPoint eye = model.UnProject(m_RE.EyeLocation());
	const AuGLSun& sun = m_RE.Sun(0);
	AuPoint sunDir = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	sunDir.Unit();
	float width = r.outer - r.inner;
	float gapA = .22f + fmodf(r.seed*7.31f, 1.f)*.2f, gapB = .58f + fmodf(r.seed*13.7f, 1.f)*.25f;
	double angleA = r.seed*6.2831853 + ringTime*.0009, angleB = r.seed*19. - ringTime*.0006;
	double radA = r.inner + width*gapA, radB = r.inner + width*gapB;
	float moonSize = width*.0045f;

	m_RE.glEnable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_TRUE);
	double planeGap = fabs(eye.z);
	double eyeR = sqrt(eye.x*eye.x + eye.y*eye.y);
	SetView(projection, model);
	AuGLSLVolCloud& rock = *m_Rock;
	rock.Use();
	rock.SetMatrix("p", projection);
	rock.SetMatrix("mv", model);
	rock.Set3p("eyeLocal", eye);
	rock.Set1f("inner", r.inner);
	rock.Set1f("outer", r.outer);
	rock.Set1f("thickness", r.thickness);
	rock.Set1f("seed", r.seed);
	rock.Set1f("ringTime", ringTime);
	rock.Set1i("ringKind", r.kind);
	rock.Set3p("sunDir", sunDir);
	rock.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
	rock.Set1f("ambient", r.ambient);
	if(AuGLSLShader::ExpGraphics())
	{
		rock.Set3p("sunPos", model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ));
		rock.Set1f("sunAtten", sun.m_Enabled ? sun.m_Attenuation : 0.f);
		rock.Set1f("sunSize", sun.m_DiskRadius);
		rock.Set1f("planetRadius", r.planetRadius);
		rock.Set1f("lightCap", 1.2f);
		rock.SetShadowBodiesLocal(model);
		rock.SetMatrix("expLocalToEye", model);
	}
	{
		double along = eye.x*sunDir.x + eye.y*sunDir.y + eye.z*sunDir.z;
		double cx = eye.y*sunDir.z - eye.z*sunDir.y, cy = eye.z*sunDir.x - eye.x*sunDir.z,
				cz = eye.x*sunDir.y - eye.y*sunDir.x;
		double gap = sqrt(cx*cx + cy*cy + cz*cz);
		float lit = along < 0. && r.planetRadius > 0.f ? MAX(MIN(1.f, (float)((gap/r.planetRadius - .965)/.07)), 0.f) : 1.f;
		rock.Set1f("planetShade", lit);
	}
	BindTexture(rock, "texProfile", 3, GL_TEXTURE_2D, profile);
	BindTexture(rock, "texRock", 4, GL_TEXTURE_2D, r.rockTex);
	m_RE.glBindVertexArray(m_RockVAO);
	if(!r.beltOnly)
	{
		rock.Set1i("moonMode", 1);
		rock.Set4f("moonA", (float)(cos(angleA)*radA), (float)(sin(angleA)*radA), 0.f, moonSize);
		rock.Set4f("moonB", (float)(cos(angleB)*radB), (float)(sin(angleB)*radB), 0.f, moonSize*.7f);
		m_RE.glDisableVertexAttribArray(1);
		m_RE.glDrawArraysInstanced(GL_TRIANGLES, m_RockFirst[3], m_RockCount[3], 2);
	}
	bool inside = planeGap < MAX(8000., (double)r.thickness) + 340000. && eyeR > r.inner - 340000. && eyeR < r.outer
			+ 340000.;
	if(inside && m_RockDivisor)
	{
		const float cellSizes[4] = { 300.f, 1100.f, 6200.f, 34000.f };
		rock.Set1i("moonMode", 0);
		for(int tier=0; tier<4; tier++)
		{
			double cellSize = cellSizes[tier];
			double cx = eye.x/cellSize, cy = eye.y/cellSize, cz = eye.z/cellSize;
			double fx = floor(cx), fy = floor(cy), fz = floor(cz);
			rock.Set1f("cellSize", cellSizes[tier]);
			rock.Set3f("cellBase", (float)fmod(fx, 1024.) + tier*131.f, (float)fmod(fy, 1024.), (float)fmod(fz, 1024.));
			rock.Set3f("cellFrac", (float)(cx - fx), (float)(cy - fy), (float)(cz - fz));
			float reachOut = cellSizes[tier]*11.f;
			float margin = cellSizes[tier]*1.5f;
			QVector<float> nearIds, farIds;
			nearIds.reserve(2800);
			farIds.reserve(2800);
			for(int id=0; id<20*20*7; id++)
			{
				float ox = ((float)(id%20) - 10.f + .5f - (float)(cx - fx))*cellSizes[tier];
				float oy = ((float)((id/20)%20) - 10.f + .5f - (float)(cy - fy))*cellSizes[tier];
				float oz = ((float)(id/400) - 3.5f + .5f - (float)(cz - fz))*cellSizes[tier];
				float dist = sqrtf(ox*ox + oy*oy + oz*oz);
				if(dist > reachOut)
					continue;
				double wz = eye.z + oz;
				if(fabs(wz) > MAX(8000., (double)r.thickness) + margin)
					continue;
				float ahead = (float)(ox*m_CamF.x + oy*m_CamF.y + oz*m_CamF.z);
				if(ahead < -margin)
					continue;
				float across = (float)(ox*m_CamR.x + oy*m_CamR.y + oz*m_CamR.z);
				float rise = (float)(ox*m_CamU.x + oy*m_CamU.y + oz*m_CamU.z);
				float pad = MAX(0.f, ahead);
				if(fabsf(across) > pad*m_TanHalf[0] + margin*1.5f || fabsf(rise) > pad*m_TanHalf[1] + margin*1.5f)
					continue;
				(dist < cellSizes[tier]*4.f ? nearIds : farIds).push_back((float)id);
			}
			m_RE.glBindBuffer(GL_ARRAY_BUFFER, m_RockIds);
			m_RE.glEnableVertexAttribArray(1);
			int fineMesh = tier == 0 ? 2 : 3, plainMesh = tier == 0 ? 0 : 1;
			if(!nearIds.empty())
			{
				m_RE.glBufferData(GL_ARRAY_BUFFER, nearIds.size()*sizeof(float), nearIds.data(), GL_STREAM_DRAW);
				m_RE.glDrawArraysInstanced(GL_TRIANGLES, m_RockFirst[fineMesh], m_RockCount[fineMesh], (GLsizei)nearIds.size());
			}
			if(!farIds.empty())
			{
				m_RE.glBufferData(GL_ARRAY_BUFFER, farIds.size()*sizeof(float), farIds.data(), GL_STREAM_DRAW);
				m_RE.glDrawArraysInstanced(GL_TRIANGLES, m_RockFirst[plainMesh], m_RockCount[plainMesh], (GLsizei)farIds.size());
			}
			m_RE.glBindBuffer(GL_ARRAY_BUFFER, 0);
		}
	}
	m_RE.glBindVertexArray(0);

	if(r.beltOnly)
	{
		m_RE.glBindVertexArray(0);
		return true;
	}
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glDepthMask(GL_FALSE);
	if(inside && m_Dust && m_Dust->Linked() && Capture(projection, model))
	{
		const float dust[3][3] = { { .62f, .56f, .5f }, { .66f, .78f, .95f }, { .72f, .46f, .3f } };
		m_RE.glDisable(GL_DEPTH_TEST);
		m_RE.glViewport(m_ViewX, m_ViewY, m_ViewW, m_ViewH);
		AuGLSLVolCloud& d = *m_Dust;
		d.Use();
		SetCamera(d);
		BindTexture(d, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		BindTexture(d, "texProfile", 3, GL_TEXTURE_2D, profile);
		d.Set3p("sunDir", sunDir);
		d.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
		d.Set3f("dustColor", dust[r.kind][0], dust[r.kind][1], dust[r.kind][2]);
		d.Set1f("ambient", r.ambient);
		if(AuGLSLShader::ExpGraphics())
		{
			d.Set3p("sunPos", model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ));
			d.Set1f("sunAtten", sun.m_Enabled ? sun.m_Attenuation : 0.f);
			d.Set1f("sunSize", sun.m_DiskRadius);
			d.Set1f("planetRadius", r.planetRadius);
			d.Set1f("lightCap", 1.2f);
			d.SetShadowBodiesLocal(model);
			d.SetMatrix("expLocalToEye", model);
		}
		d.Set1f("inner", r.inner);
		d.Set1f("outer", r.outer);
		d.Set1f("thickness", r.thickness);
		d.Set1f("seed", r.seed);
		d.Set1f("ringTime", ringTime);
		m_RE.glBindVertexArray(m_EmptyVAO);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		m_RE.glEnable(GL_DEPTH_TEST);
	}
	if(ExpRingSheet(r, projection, model, profile, ringTime))
		return true;
	AuGLSLVolCloud& p = *m_Ring;
	p.Use();
	p.SetMatrix("p", projection);
	p.SetMatrix("mv", model);
	p.Set1f("inner", r.inner);
	p.Set1f("outer", r.outer);
	p.Set1f("planetRadius", r.planetRadius);
	p.Set1f("seed", r.seed);
	p.Set1f("ringTime", ringTime);
	p.Set1i("ringKind", r.kind);
	p.Set1i("ringEvent", r.event);
	p.Set3p("eyeLocal", eye);
	p.Set3p("sunDir", sunDir);
	p.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
	p.Set3f("airColor", r.air[0], r.air[1], r.air[2]);
	p.Set1f("ambient", r.ambient);
	BindTexture(p, "texProfile", 3, GL_TEXTURE_2D, profile);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLE_STRIP, 0, 1442);
	m_RE.glBindVertexArray(0);
	return true;
}

bool AuVolClouds::DrawGiant(const AuVolGiant& g, AuGLVAO& sphere, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	if(!Ready() || !m_Giant || !m_Giant->Linked())
		return false;
	StateKeeper keep(m_RE);
	AuGLSLVolCloud& p = *m_Giant;
	p.Use();
	p.SetMatrix("pmv", projection*model);
	p.Set2f("tileRange", g.tile[0], g.tile[1]);
	p.Set1i("tileFlip", g.flip ? 1 : 0);
	p.Set1i("family", g.family);
	p.SetShadowBodiesLocal(model);
	p.Set1f("seed", g.seed);
	p.Set1f("spinTime", (float)(QDateTime::currentMSecsSinceEpoch() % 86400000)/1000.f);
	p.Set1f("ringInner", g.ringInner);
	p.Set1f("ringOuter", g.ringId ? g.ringOuter : 0.f);
	if(g.ringId)
		BindTexture(p, "texRing", 3, GL_TEXTURE_2D, RingProfile(g.ringId, g.ringSeed));
	p.Set3p("eyeLocal", model.UnProject(m_RE.EyeLocation()));
	p.Set3f("airColor", g.air[0], g.air[1], g.air[2]);
	p.Set1f("ambient", g.ambient);
	bool expFrame = AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive();
	p.Set1f("emitK", expFrame ? .25f : 1.f);
	if(AuGLSLShader::ExpGraphics())
		p.SetMatrix("expLocalToEye", model);
	for(int i=0; i<3; i++)
	{
		const AuGLSun& sun = m_RE.Sun(i);
		QByteArray index = QByteArray::number(i);
		p.Set3p("sunPos[" + index + "]", model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ));
		p.Set3f("sunCol[" + index + "]", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
		p.Set1f("sunAtten[" + index + "]", sun.m_Enabled ? sun.m_Attenuation : 0.f);
		p.Set1f("sunSize[" + index + "]", sun.m_DiskRadius);
	}
	BindTexture(p, "tex", 0, GL_TEXTURE_2D, g.tex);
	m_RE.glDisable(GL_BLEND);
	sphere.SelectGL();
	bool expBody = ExpGiantBody(g, sphere, projection, model);
	if(!expBody)
		sphere.DrawGL();
	if(m_GiantHalo && m_GiantHalo->Linked() && !(expBody && g.expAir))
	{
		const AuGLSun& sun = m_RE.Sun(0);
		AuPoint sunDir = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
		sunDir.Unit();
		AuGLSLVolCloud& h = *m_GiantHalo;
		h.Use();
		h.SetMatrix("pmv", projection*model);
		h.Set1f("grow", 1.1f);
		h.Set3p("eyeLocal", model.UnProject(m_RE.EyeLocation()));
		float desat = expFrame ? 1.f/6.f : 0.f;
		float airL = .2126f*g.air[0] + .7152f*g.air[1] + .0722f*g.air[2];
		float haloK = expFrame ? .35f : 1.f;
		h.Set3f("airColor", (g.air[0] + (airL - g.air[0])*desat)*haloK, (g.air[1] + (airL - g.air[1])*desat)*haloK,
				(g.air[2] + (airL - g.air[2])*desat)*haloK);
		h.Set3p("sunDir", sunDir);
		float sunL = .2126f*sun.m_ColorR + .7152f*sun.m_ColorG + .0722f*sun.m_ColorB;
		h.Set3f("sunTint", (sun.m_ColorR + (sunL - sun.m_ColorR)*desat)*haloK, (sun.m_ColorG + (sunL - sun.m_ColorG)*desat)*haloK,
				(sun.m_ColorB + (sunL - sun.m_ColorB)*desat)*haloK);
		h.Set1f("radius", g.seaRadius);
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_ONE, GL_ONE);
		m_RE.glDepthMask(GL_FALSE);
		m_RE.glDisable(GL_CULL_FACE);
		sphere.DrawGL();
	}
	sphere.DeselectGL();
	return true;
}

void AuGLSLExpLightValues(float* v);

bool AuVolClouds::DrawFarFade(GLuint texPlanet, const AuVolAtm& a, float airAmount, float ambient, float fade,
		const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_FarGlobe);
	if(!Ready() || !m_FarFade || !m_FarFade->Linked() || !Capture(projection, model))
		return false;
	StateKeeper keep(m_RE);
	const AuGLSun& sun = m_RE.Sun(0);
	AuPoint sunDir = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	sunDir.Unit();
	AuGLSLVolCloud& p = *m_FarFade;
	p.Use();
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	BindTexture(p, "texPlanet", 3, GL_TEXTURE_2D, texPlanet);
	p.Set3p("sunDir", sunDir);
	p.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
	p.Set3f("airColor", a.air[0], a.air[1], a.air[2]);
	p.Set1f("airAmount", airAmount);
	p.Set1f("ambient", ambient);
	p.Set1f("radius", a.seaRadius);
	p.Set1f("fade", fade);
	p.Set1i("tintOnly", 0);
	if(AuGLSLShader::ExpGraphics())
	{
		float v[4];
		AuGLSLExpLightValues(v);
		AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
		double d2 = sunLoc.x*sunLoc.x + sunLoc.y*sunLoc.y + sunLoc.z*sunLoc.z;
		float sunE = sun.m_Enabled && sun.m_Attenuation > 0.f && d2 > 0.
				? (float)MIN(1./(sun.m_Attenuation*d2), 1.2) : 0.f;
		p.Set4f("expLit", sunE, airAmount > 0.f ? 0.f : 1.f, v[3], 0.f);
		p.Set3f("expSky", v[0], v[1], v[2]);
	}
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	return true;
}

bool AuVolClouds::DrawFarTint(const AuVolAtm& a, float amount, float ambient, const AuMatrix4x4& projection,
		const AuMatrix4x4& model)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_FarGlobe);
	if(!Ready() || !m_FarFade || !m_FarFade->Linked() || !Capture(projection, model))
		return false;
	StateKeeper keep(m_RE);
	const AuGLSun& sun = m_RE.Sun(0);
	AuPoint sunDir = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	sunDir.Unit();
	AuGLSLVolCloud& p = *m_FarFade;
	p.Use();
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	BindTexture(p, "texPlanet", 3, GL_TEXTURE_2D, m_TexBlue);
	p.Set3p("sunDir", sunDir);
	p.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
	p.Set3f("airColor", a.air[0], a.air[1], a.air[2]);
	p.Set1f("airAmount", 1.f);
	p.Set1f("ambient", ambient);
	p.Set1f("radius", a.seaRadius);
	p.Set1f("atmRadius", a.atmRadius);
	p.Set1f("fade", amount);
	p.Set1i("tintOnly", 1);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	return true;
}

bool AuVolClouds::DrawRingAtmosphere(const AuVolRingAtm& a, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_AtmScatter);
	if(!Ready() || !m_RingAtm || !m_RingAtm->Linked() || !Capture(projection, model))
		return false;
	StateKeeper keep(m_RE);
	const AuGLSun& sun = m_RE.Sun(0);
	AuGLSLVolCloud& p = *m_RingAtm;
	p.Use();
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	p.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
	p.Set3f("airColor", a.air[0], a.air[1], a.air[2]);
	p.Set1f("orbitRadius", a.orbitRadius);
	p.Set1f("thickness", a.thickness);
	p.Set1f("halfWidth", a.halfWidth);
	p.Set1f("density", a.density);
	p.Set1f("panelCount", a.panelCount);
	p.Set1f("panelAngle", a.panelAngle);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	return true;
}

bool AuVolClouds::DrawAtmosphere(const AuVolAtm& a, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_AtmScatter);
	bool held = m_HoldDepth && m_CaptureFull;
	m_HoldDepth = false;
	if(!Ready() || !m_Atm || !m_Atm->Linked())
		return false;
	int rect[4] = { 0, 0, 0, 0 };
	bool scissor = false;
	if(held)
		SetView(projection, model);
	else
	{
		SetView(projection, model);
		GLint viewport[4];
		m_RE.glGetIntegerv(GL_VIEWPORT, viewport);
		int seen = AtmosphereRect(a.atmRadius, viewport, rect);
		if(seen == 0)
			return true;
		scissor = seen == 1;
		if(!Capture(projection, model, scissor ? rect : 0))
			return false;
	}
	StateKeeper keep(m_RE);
	const AuGLSun& sun = m_RE.Sun(0);
	AuPoint sunDir = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	sunDir.Unit();
	AuGLSLVolCloud& p = *m_Atm;
	p.Use();
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	p.Set3p("sunDir", sunDir);
	p.Set3f("sunColor", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
	p.Set3f("airColor", a.air[0], a.air[1], a.air[2]);
	p.Set1f("seaRadius", a.seaRadius);
	p.Set1f("atmRadius", a.atmRadius);
	p.Set1f("density", a.density);
	p.Set1f("groundFog", a.groundFog);
	p.Set1i("atmSteps", 12);
	p.Set1f("skyOnly", 0.f);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glBindVertexArray(m_EmptyVAO);
	GLboolean scissorWas = GL_FALSE;
	GLint scissorBox[4] = { 0, 0, 0, 0 };
	if(scissor)
	{
		scissorWas = m_RE.glIsEnabled(GL_SCISSOR_TEST);
		m_RE.glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
		m_RE.glEnable(GL_SCISSOR_TEST);
		m_RE.glScissor(rect[0], rect[1], rect[2], rect[3]);
	}
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	if(scissor)
	{
		m_RE.glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
		if(!scissorWas)
			m_RE.glDisable(GL_SCISSOR_TEST);
	}
	return true;
}

bool AuVolClouds::DrawExpAtmosphere(const AuVolAtm& a, const AuExpAtmWorld& w, const AuMatrix4x4& projection,
		const AuMatrix4x4& model, bool half)
{
	if(!Ready() || m_Failed || !AuExpAtmo::Ready(m_RE))
		return false;
	SetView(projection, model);
	double eyeDist = m_Eye.Length();
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpAtmo);
	bool held = m_HoldDepth && m_CaptureFull;
	m_HoldDepth = false;
	GLint viewport[4];
	m_RE.glGetIntegerv(GL_VIEWPORT, viewport);
	int rect[4] = { 0, 0, 0, 0 };
	int seen = AtmosphereRect(AuExpAtmo::ProxyRadius(w, eyeDist, m_TanHalf[1], viewport[3]), viewport, rect);
	if(seen == 0)
		return true;
	bool scissor = seen == 1;
	if(!held && !Capture(projection, model, scissor ? rect : 0))
		return false;
	SetView(projection, model);
	StateKeeper keep(m_RE);
	if(!CopyScene(keep.Framebuffer(), scissor ? rect : 0))
		return false;
	AuExpAtmView v;
	v.eye = m_Eye;
	v.camF = m_CamF;
	v.camR = m_CamR;
	v.camU = m_CamU;
	v.tanHalf[0] = m_TanHalf[0];
	v.tanHalf[1] = m_TanHalf[1];
	v.depthP[0] = m_DepthP[0];
	v.depthP[1] = m_DepthP[1];
	v.texDepth = m_TexDepth;
	v.texScene = m_TexCopy;
	v.viewH = m_ViewH;
	v.viewW = m_ViewW;
	v.viewX = m_ViewX;
	v.viewY = m_ViewY;
	v.scissor = scissor;
	for(int i=0; i<4; i++)
		v.rect[i] = rect[i];
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDisable(GL_BLEND);
	GLboolean scissorWas = GL_FALSE;
	GLint scissorBox[4] = { 0, 0, 0, 0 };
	if(scissor)
	{
		scissorWas = m_RE.glIsEnabled(GL_SCISSOR_TEST);
		m_RE.glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
		m_RE.glEnable(GL_SCISSOR_TEST);
		m_RE.glScissor(rect[0], rect[1], rect[2], rect[3]);
	}
	bool drawn = AuExpAtmo::Draw(m_RE, w, v, model, half && eyeDist < a.atmRadius);
	if(scissor)
	{
		m_RE.glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
		if(!scissorWas)
			m_RE.glDisable(GL_SCISSOR_TEST);
	}
	return drawn;
}

namespace
{
class ExpVolProgram : public AuGLSLVolCloud
{
public:
	bool								m_Ok;
	const char*							m_Vert;
	const char*							m_Frag;
	const char*							m_Out2;

	ExpVolProgram(const char* vert, const char* frag, const char* out2) : AuGLSLVolCloud(vert, frag)
	{
		m_Ok = false;
		m_Vert = vert;
		m_Frag = frag;
		m_Out2 = out2;
	}

	virtual void Build(AuOpenGLFunctions& GLf, const AuGLSLProgramOpt& opt)
	{
		AuGLSLProgram::Build(GLf, opt);
		QString why;
		GLuint vs = AuExpProgram::CompileShader(GLf, GL_VERTEX_SHADER, m_Vert, why);
		GLuint fs = vs ? AuExpProgram::CompileShader(GLf, GL_FRAGMENT_SHADER, m_Frag, why) : 0;
		if(!vs || !fs)
		{
			if(vs)
				GLf.glDeleteShader(vs);
			qWarning("ExpVolProgram::Build %s", why.toLatin1().constData());
			return;
		}
		m_Program = GLf.glCreateProgram();
		GLf.glAttachShader(m_Program, vs);
		GLf.glAttachShader(m_Program, fs);
		GLf.glBindAttribLocation(m_Program, 0, "position");
		GLf.glBindAttribLocation(m_Program, 1, "texCoord");
		GLf.glBindFragDataLocation(m_Program, 0, "fragColor");
		if(m_Out2)
			GLf.glBindFragDataLocation(m_Program, 1, m_Out2);
		GLf.glLinkProgram(m_Program);
		GLint linked = 0;
		GLf.glGetProgramiv(m_Program, GL_LINK_STATUS, &linked);
		GLf.glDetachShader(m_Program, vs);
		GLf.glDetachShader(m_Program, fs);
		GLf.glDeleteShader(vs);
		GLf.glDeleteShader(fs);
		m_Ok = linked != 0;
		if(m_Ok)
		{
			GLuint expBlock = GLf.glGetUniformBlockIndex(m_Program, "ExpLightBlock");
			if(expBlock != GL_INVALID_INDEX)
				GLf.glUniformBlockBinding(m_Program, expBlock, 8);
		}
		if(!m_Ok)
			qWarning("ExpVolProgram::Build %s link FAILED", m_Frag);
	}
};

ExpVolProgram* ExpVolLoad(AuGLEffects& re, const char* vert, const char* frag, const char* out2 = 0)
{
	GLint program = 0;
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	ExpVolProgram* g = new ExpVolProgram(vert, frag, out2);
	AuGLSLHoldSource(true);
	g->Build(re, AuGLSLProgramOpt(re.MaxLights(), &re.GLSL()));
	AuGLSLHoldSource(false);
	re.glUseProgram(program);
	return g->m_Ok ? g : 0;
}

struct ExpShell
{
	quint32								key;
	GLuint								tex;
	GLuint								fbo;
	int									size;
	int									face;
	int									row;
	int									used;
	int									baked;
	double								dist;
	qint64								readyMs;
	qint64								mixMs;
	float								mix;
	bool								leaving;
	bool								idle;
	GLuint								wxTex;
	float								wxSP;
	float								wxVP;

	ExpShell()
	{
		idle = false;
		wxTex = 0;
		wxSP = wxVP = 0;
		key = 0;
		tex = fbo = 0;
		size = face = row = used = baked = 0;
		dist = 0;
		readyMs = mixMs = 0;
		mix = 0;
		leaving = false;
	}
};

ExpShell s_Shell[2];
bool s_ShellBroken = false;

void ExpShellFree(AuGLEffects& re, ExpShell& s)
{
	if(s.fbo)
		re.glDeleteFramebuffers(1, &s.fbo);
	if(s.tex)
		re.glDeleteTextures(1, &s.tex);
	s = ExpShell();
}

bool ExpShellCreate(AuGLEffects& re, ExpShell& s, int size, bool cloud = false)
{
	s.size = size;
	GLint active = 0;
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
	re.glActiveTexture(GL_TEXTURE0 + 15);
	re.glGenTextures(1, &s.tex);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, s.tex);
	for(int f=0; f<6; f++)
		re.glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, cloud ? GL_RG8 : GL_RGBA8, size, size, 0,
				cloud ? GL_RG : GL_RGBA, GL_UNSIGNED_BYTE, 0);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, cloud ? GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	if(!cloud)
		re.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	re.glActiveTexture(active);
	GLint framebuffer = 0;
	re.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
	re.glGenFramebuffers(1, &s.fbo);
	re.glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
	re.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X, s.tex, 0);
	bool ok = re.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	re.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	return ok;
}

ExpShell* ExpShellFor(AuGLEffects& re, quint32 key, double dist, int size)
{
	int frame = AuExpPost::FrameNo();
	ExpShell* pick = 0;
	for(int i=0; i<2; i++)
		if(s_Shell[i].tex && s_Shell[i].key == key)
			pick = &s_Shell[i];
	if(pick)
	{
		if(size <= 0 || pick->size != size)
			pick->leaving = true;
		pick->used = frame;
		pick->dist = dist;
		return pick;
	}
	if(size <= 0 || s_ShellBroken)
		return 0;
	for(int i=0; i<2 && !pick; i++)
		if(!s_Shell[i].tex || frame - s_Shell[i].used > 2)
			pick = &s_Shell[i];
	if(!pick)
	{
		ExpShell& o = s_Shell[0].dist > s_Shell[1].dist ? s_Shell[0] : s_Shell[1];
		if(dist < o.dist*.5)
			o.leaving = true;
		return 0;
	}
	ExpShellFree(re, *pick);
	if(!ExpShellCreate(re, *pick, size, true))
	{
		ExpShellFree(re, *pick);
		s_ShellBroken = true;
		return 0;
	}
	pick->key = key;
	pick->used = frame;
	pick->dist = dist;
	pick->mixMs = QDateTime::currentMSecsSinceEpoch();
	return pick;
}
}

int AuVolClouds::ExpShellStep(const AuVolCloudWorld& w, quint32 worldKey, int shellSize, double dist)
{
	static ExpVolProgram* s_Bake = 0;
	static bool s_BakeTried = false;
	if(!worldKey || !w.texLogWx || !Ready())
		return -1;
	if(!s_BakeTried)
	{
		s_BakeTried = true;
		s_Bake = ExpVolLoad(m_RE, "VolCloudQuad.v", "ExpCloudBake.f");
	}
	if(!s_Bake)
		return -1;
	ExpShell* shell = ExpShellFor(m_RE, worldKey, dist, shellSize);
	if(!shell)
		return -1;
	qint64 now = QDateTime::currentMSecsSinceEpoch();
	float dt = MAX(MIN(.1f, (float)(now - shell->mixMs)/1000.f), 0.f);
	shell->mixMs = now;
	float target = shell->readyMs && !shell->leaving ? 1.f : 0.f;
	shell->mix = target > shell->mix ? MIN(target, shell->mix + dt) : MAX(shell->mix - dt, target);
	if(shell->leaving && shell->mix <= 0.f)
	{
		ExpShellFree(m_RE, *shell);
		return -1;
	}
	int frame = AuExpPost::FrameNo();
	float drift = 1.f/1500.f;
	if(shell->idle && (w.texLogWx != shell->wxTex || fabsf(w.offSP - shell->wxSP) > drift
			|| fabsf(w.offVP - shell->wxVP) > drift))
		shell->idle = false;
	if(!shell->leaving && !shell->idle && !AuExpPost::Held() && shell->baked != frame
			&& (!shell->readyMs || (frame & 1) == (int)(shell - s_Shell)))
	{
		AuGpuPassScope gpuBake(AuPerfTimers::GP_ExpCloudBake);
		AuCpuDetailScope cpuBake(AuPerfTimers::CD_ExpShell);
		shell->baked = frame;
		if(shell->face == 0 && shell->row == 0)
		{
			shell->wxTex = w.texLogWx;
			shell->wxSP = w.offSP;
			shell->wxVP = w.offVP;
		}
		StateKeeper bakeKeep(m_RE);
		GLboolean scissorWas = m_RE.glIsEnabled(GL_SCISSOR_TEST);
		GLint scissorBox[4] = { 0, 0, 0, 0 };
		m_RE.glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
		int size = shell->size;
		int rows = MIN(size/16, size - shell->row);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, shell->fbo);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + shell->face,
				shell->tex, 0);
		m_RE.glViewport(0, 0, size, size);
		m_RE.glEnable(GL_SCISSOR_TEST);
		m_RE.glScissor(0, shell->row, size, rows);
		m_RE.glDisable(GL_BLEND);
		m_RE.glDisable(GL_DEPTH_TEST);
		m_RE.glDisable(GL_CULL_FACE);
		m_RE.glDepthMask(GL_FALSE);
		AuGLSLVolCloud& b = *s_Bake;
		b.Use();
		SetCommon(b, w);
		b.Set1i("face", shell->face);
		b.Set1f("size", (float)size);
		b.Set1f("texelFeet", (float)(PI/2./size*w.layerRadius));
		m_RE.glBindVertexArray(m_EmptyVAO);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		shell->row += rows;
		if(shell->row >= size)
		{
			shell->row = 0;
			shell->face++;
			if(shell->readyMs || shell->face >= 6)
			{
				m_RE.glActiveTexture(GL_TEXTURE0 + 15);
				m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, shell->tex);
				m_RE.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
				if(!shell->readyMs)
					m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
				m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
			}
			if(shell->face >= 6)
			{
				shell->face = 0;
				shell->idle = true;
				if(!shell->readyMs)
					shell->readyMs = now;
			}
		}
		m_RE.glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
		if(!scissorWas)
			m_RE.glDisable(GL_SCISSOR_TEST);
	}
	return (int)(shell - s_Shell);
}

namespace
{
struct ExpSurfSlot
{
	ExpShell							alb;
	GLuint								height;
	int									phase;
	qint64								startMs;

	ExpSurfSlot()
	{
		height = 0;
		phase = 0;
		startMs = 0;
	}
};

ExpSurfSlot s_Surf[2];
bool s_SurfBroken = false;
const AuExpSurf* s_SurfNow = 0;

void ExpSurfFree(AuGLEffects& re, ExpSurfSlot& s)
{
	if(s.height)
		re.glDeleteTextures(1, &s.height);
	ExpShellFree(re, s.alb);
	s.height = 0;
	s.phase = 0;
}

bool ExpSurfCreate(AuGLEffects& re, ExpSurfSlot& s, int size)
{
	if(!ExpShellCreate(re, s.alb, size))
		return false;
	GLint active = 0;
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
	re.glActiveTexture(GL_TEXTURE0 + 15);
	re.glGenTextures(1, &s.height);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, s.height);
	for(int f=0; f<6; f++)
		re.glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_R16F, size, size, 0, GL_RED, GL_HALF_FLOAT, 0);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	re.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	re.glActiveTexture(active);
	s.phase = 0;
	return true;
}

ExpSurfSlot* ExpSurfFor(AuGLEffects& re, quint32 key, double dist, int size)
{
	int frame = AuExpPost::FrameNo();
	ExpSurfSlot* pick = 0;
	for(int i=0; i<2; i++)
		if(s_Surf[i].alb.tex && s_Surf[i].alb.key == key)
			pick = &s_Surf[i];
	if(pick)
	{
		if(size <= 0 || pick->alb.size != size)
			pick->alb.leaving = true;
		pick->alb.used = frame;
		pick->alb.dist = dist;
		return pick;
	}
	if(size <= 0 || s_SurfBroken)
		return 0;
	for(int i=0; i<2 && !pick; i++)
		if(!s_Surf[i].alb.tex || frame - s_Surf[i].alb.used > 2)
			pick = &s_Surf[i];
	if(!pick)
	{
		ExpSurfSlot& o = s_Surf[0].alb.dist > s_Surf[1].alb.dist ? s_Surf[0] : s_Surf[1];
		if(dist < o.alb.dist*.5)
			o.alb.leaving = true;
		return 0;
	}
	ExpSurfFree(re, *pick);
	if(!ExpSurfCreate(re, *pick, size))
	{
		ExpSurfFree(re, *pick);
		s_SurfBroken = true;
		return 0;
	}
	pick->alb.key = key;
	pick->alb.used = frame;
	pick->alb.dist = dist;
	pick->alb.mixMs = QDateTime::currentMSecsSinceEpoch();
	pick->startMs = pick->alb.mixMs;
	qInfo("ExpSurfFor world %u size %d", key, size);
	return pick;
}
}

void AuVolClouds::ReleaseExpSurfaces(AuGLEffects& re)
{
	for(int i=0; i<2; i++)
		if(s_Surf[i].alb.tex || s_Surf[i].height)
			ExpSurfFree(re, s_Surf[i]);
}

void AuVolClouds::SetExpSurface(const AuExpSurf* sf)
{
	s_SurfNow = sf;
}

int AuVolClouds::ExpSurfStep(const AuExpSurf& sf, GLuint farTex, double dist)
{
	static ExpVolProgram* s_Height = 0;
	static ExpVolProgram* s_Alb = 0;
	static bool s_Tried = false;
	if(!sf.key || !farTex)
		return -1;
	if(!s_Tried)
	{
		s_Tried = true;
		s_Height = ExpVolLoad(m_RE, "VolCloudQuad.v", "ExpSurfHeight.f");
		s_Alb = s_Height ? ExpVolLoad(m_RE, "VolCloudQuad.v", "ExpSurfAlb.f") : 0;
	}
	if(!s_Height || !s_Alb)
		return -1;
	ExpSurfSlot* slot = ExpSurfFor(m_RE, sf.key, dist, sf.size);
	if(!slot)
		return -1;
	ExpShell& a = slot->alb;
	qint64 now = QDateTime::currentMSecsSinceEpoch();
	float dt = MAX(MIN(.1f, (float)(now - a.mixMs)/1000.f), 0.f);
	a.mixMs = now;
	float target = a.readyMs && !a.leaving ? 1.f : 0.f;
	a.mix = target > a.mix ? MIN(target, a.mix + dt) : MAX(a.mix - dt, target);
	if(a.leaving && a.mix <= 0.f)
	{
		ExpSurfFree(m_RE, *slot);
		return -1;
	}
	int frame = AuExpPost::FrameNo();
	if(slot->phase < 2 && !a.leaving && !AuExpPost::Held() && a.baked != frame)
	{
		AuGpuPassScope gpuBake(AuPerfTimers::GP_ExpGlobe);
		AuCpuDetailScope cpuBake(AuPerfTimers::CD_ExpShell);
		a.baked = frame;
		StateKeeper bakeKeep(m_RE);
		GLboolean scissorWas = m_RE.glIsEnabled(GL_SCISSOR_TEST);
		GLint scissorBox[4] = { 0, 0, 0, 0 };
		m_RE.glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
		int N = a.size, tiles = slot->phase == 0 ? 8 : 4, q = N/tiles;
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, a.fbo);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + a.face,
				slot->phase == 0 ? slot->height : a.tex, 0);
		m_RE.glViewport(0, 0, N, N);
		m_RE.glEnable(GL_SCISSOR_TEST);
		m_RE.glScissor((a.row%tiles)*q, (a.row/tiles)*q, q, q);
		m_RE.glDisable(GL_BLEND);
		m_RE.glDisable(GL_DEPTH_TEST);
		m_RE.glDisable(GL_CULL_FACE);
		m_RE.glDepthMask(GL_FALSE);
		AuGLSLVolCloud& p = slot->phase == 0 ? *s_Height : *s_Alb;
		p.Use();
		p.Set1i("face", a.face);
		p.Set1f("size", (float)N);
		if(slot->phase == 0)
		{
			p.Set4f("tgDomain", sf.domain[0], sf.domain[1], sf.domain[2], sf.domain[3]);
			m_RE.glUniform1ui(p.Location("tgSeed"), sf.seed);
			p.Set1i("tgStyle", sf.style);
			p.Set1f("tgGain", sf.gain);
			p.Set3f("tgSea", sf.sea[0], sf.sea[1], sf.sea[2]);
			p.Set1f("reliefK", sf.reliefK);
		}
		else
		{
			GLint farW = 1024;
			m_RE.glActiveTexture(GL_TEXTURE0);
			m_RE.glBindTexture(GL_TEXTURE_2D, farTex);
			m_RE.glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &farW);
			BindTexture(p, "texFar", 0, GL_TEXTURE_2D, farTex);
			BindTexture(p, "texHeight", 15, GL_TEXTURE_CUBE_MAP, slot->height);
			p.Set1f("farStep", (float)(2.*PI/MAX(16, farW)));
			p.Set1i("hasWater", sf.water ? 1 : 0);
			p.Set1i("iceWorld", sf.frigid ? 1 : 0);
		}
		p.Set1i("craterOn", sf.airless ? 1 : 0);
		p.Set1f("seedC", sf.seedC);
		m_RE.glBindVertexArray(m_EmptyVAO);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		if(++a.row >= tiles*tiles)
		{
			a.row = 0;
			if(++a.face >= 6)
			{
				a.face = 0;
				m_RE.glActiveTexture(GL_TEXTURE0 + 15);
				m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, slot->phase == 0 ? slot->height : a.tex);
				m_RE.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
				m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
				if(++slot->phase >= 2)
				{
					a.readyMs = now;
					qInfo("AuVolClouds::ExpSurfStep world %u %lld ms", sf.key, (long long)(now - slot->startMs));
				}
			}
		}
		m_RE.glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
		if(!scissorWas)
			m_RE.glDisable(GL_SCISSOR_TEST);
	}
	return (int)(slot - s_Surf);
}

void AuVolClouds::WarmExpShell(const AuVolCloudWorld& w, quint32 worldKey, int shellSize, double dist, GLuint farTex)
{
	if(!AuExpPost::FrameActive())
		return;
	ExpShellStep(w, worldKey, shellSize, dist);
	if(s_SurfNow && farTex)
		ExpSurfStep(*s_SurfNow, farTex, dist);
}

static void ExpOrbitSuns(AuGLEffects& re, AuGLSLVolCloud& p, const AuMatrix4x4& model)
{
	float pos[12], flux[12];
	int n = 0;
	for(int i=0; i<MAX_SUNS && n<3; i++)
	{
		const AuGLSun& sun = re.Sun(i);
		if(!sun.m_Enabled || !(sun.m_Attenuation > 0.))
			continue;
		if(sun.m_LocX == 0. && sun.m_LocY == 0. && sun.m_LocZ == 0.)
			continue;
		AuPoint q = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
		pos[4*n] = (float)q.x;
		pos[4*n + 1] = (float)q.y;
		pos[4*n + 2] = (float)q.z;
		pos[4*n + 3] = sun.m_DiskRadius;
		flux[4*n] = sun.m_ColorR;
		flux[4*n + 1] = sun.m_ColorG;
		flux[4*n + 2] = sun.m_ColorB;
		flux[4*n + 3] = sun.m_Attenuation;
		n++;
	}
	p.Set1i("orbitCount", n);
	if(n)
	{
		re.glUniform4fv(p.Location("orbitSun[0]"), n, pos);
		re.glUniform4fv(p.Location("orbitFlux[0]"), n, flux);
	}
}

bool AuVolClouds::DrawExpGlobe(const AuVolCloudWorld& w, AuGLVAO& sphere, const AuMatrix4x4& projection,
		const AuMatrix4x4& model, quint32 worldKey, int shellSize, int equatorDivisions, GLuint planetTexture, float atmR,
		float atmG, float atmB, float atmA, float ambient, bool lava, float fade, bool overlay, const AuExpAtmWorld* air)
{
	static ExpVolProgram* s_Globe = 0;
	static bool s_Tried = false;
	if(!AuExpPost::FrameActive())
		return false;
	if(!s_Tried)
	{
		s_Tried = true;
		s_Globe = ExpVolLoad(m_RE, "ExpGlobe.v", "ExpGlobe.f");
	}
	if(!s_Globe)
		return false;
	int surfSlot = s_SurfNow ? ExpSurfStep(*s_SurfNow, planetTexture, m_Eye.Length()) : -1;
	int slot = ExpShellStep(w, worldKey, shellSize, m_Eye.Length());
	ExpShell* shell = slot >= 0 ? &s_Shell[slot] : 0;
	float shellMix = shell ? shell->mix : 0.f;
	float topR = 1.f;
	GLuint trans = air ? AuExpAtmo::Transmittance(m_RE, *air, topR) : 0;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpGlobe);
	StateKeeper keep(m_RE);
	GLint viewport[4] = { 0, 0, 1, 1 };
	m_RE.glGetIntegerv(GL_VIEWPORT, viewport);
	AuGLSLVolCloud& p = *s_Globe;
	p.Use();
	SetCommon(p, w);
	p.SetMatrix("pmv", projection*model);
	p.Set1f("surfRadius", w.surfRadius);
	p.Set1f("proxyScale", equatorDivisions >= 5 ? (float)(1.002/cos(2.*PI/equatorDivisions)) : 2.2f);
	p.SetShadowBodiesLocal(model);
	float envLod = 0.f;
	GLuint env = AuExpSky::CurrentCube(envLod);
	BindTexture(p, "texEnv", 13, GL_TEXTURE_CUBE_MAP, env);
	p.Set1i("envOn", env ? 1 : 0);
	p.Set1f("envLod", envLod);
	GLuint adapt = AuExpPost::AdaptTexture();
	BindTexture(p, "adapt", 14, GL_TEXTURE_2D, adapt);
	p.Set1i("autoExp", adapt ? 1 : 0);
	p.Set2f("evRange", AuExpPost::EvMin(), AuExpPost::EvMax());
	p.Set1f("skyCap", 3.03f);
	p.SetMatrix("expLocalToEye", model);
	p.Set4f("atmosphereColor", atmR, atmG, atmB, atmA);
	BindTexture(p, "texPlanet", 0, GL_TEXTURE_2D, planetTexture);
	p.Set4f("cloudColor", w.cloudColor[0], w.cloudColor[1], w.cloudColor[2], 1.f);
	p.Set1f("ambient", ambient);
	ExpOrbitSuns(m_RE, p, model);
	p.Set3f("sunsetColor", 1.f, .55f, .3f);
	p.Set3p("eyePos", m_Eye);
	p.Set1i("labLava", lava ? 1 : 0);
	SetRingShadow(p, w);
	p.Set1f("atmFar", 1.f);
	p.Set1f("farFade", fade);
	p.Set1i("farOverlay", overlay ? 1 : 0);
	p.Set2f("depthP", m_DepthP[0], m_DepthP[1]);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, overlay ? m_TexDepth : m_TexBlue);
	p.Set1i("flashCount", w.flashCount);
	m_RE.glUniform4fv(p.Location("flashP[0]"), 8, w.flash);
	p.Set1f("flashRadius", .0035f);
	p.Set1f("edgePix", 2.f*m_TanHalf[1]/(float)(viewport[3] > 0 ? viewport[3] : 1));
	BindTexture(p, "texShell", 15, GL_TEXTURE_CUBE_MAP, shellMix > 0.f ? shell->tex : 0);
	p.Set1f("shellMix", shellMix);
	p.Set1f("shellTexel", (float)(PI/2./(shell ? shell->size : 1024)));
	p.Set1f("shellVs", MAX(w.liftFeet, 3000.f)/MAX(w.surfRadius, 1.f));
	p.Set1f("pixAng", 2.f*m_TanHalf[1]/(float)(viewport[3] > 0 ? viewport[3] : 1));
	p.Set1f("cloudR", w.layerRadius + .5f*w.liftFeet);
	p.Set1f("shellLook", 1.f);
	const ExpSurfSlot* surf = surfSlot >= 0 ? &s_Surf[surfSlot] : 0;
	float surfMix = surf ? surf->alb.mix : 0.f;
	BindTexture(p, "texSurfAlb", 6, GL_TEXTURE_CUBE_MAP, surfMix > 0.f ? surf->alb.tex : 0);
	BindTexture(p, "texSurfHeight", 7, GL_TEXTURE_CUBE_MAP, surfMix > 0.f ? surf->height : 0);
	p.Set1f("surfMix", surfMix);
	p.Set1f("surfTexel", (float)(PI/2./(surf ? surf->alb.size : 1024)));
	p.Set1f("reliefK", s_SurfNow ? s_SurfNow->reliefK : 0.f);
	p.Set1i("gameAtm", air ? 0 : 1);
	p.Set1i("hasAtm", trans ? 1 : 0);
	p.Set1f("atmTop", topR);
	BindTexture(p, "texTrans", 8, GL_TEXTURE_2D, trans ? trans : m_TexBlue);
	p.Set1f("lunar", atmA > 0.f ? 0.f : 1.f);
	p.Set1f("lightCap", 1.2f);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	if(overlay)
	{
		m_RE.glDisable(GL_DEPTH_TEST);
		m_RE.glDepthMask(GL_FALSE);
	}
	sphere.DrawGL();
	m_RE.glActiveTexture(GL_TEXTURE0 + 15);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	m_RE.glActiveTexture(GL_TEXTURE0 + 6);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	m_RE.glActiveTexture(GL_TEXTURE0 + 7);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	return true;
}

namespace
{
struct ExpRingTex
{
	GLuint								a;
	GLuint								b;
	int									kind;
};

QHash<quint32, ExpRingTex> s_RingTex;
GLuint s_RingNoise = 0;
bool s_RingFailed = false;

float ExpRingGapA(float seed)
{
	return .22f + fmodf(seed*7.31f, 1.f)*.2f;
}

GLuint ExpRingNoiseTex(AuGLEffects& re)
{
	if(s_RingNoise)
		return s_RingNoise;
	int n = 256;
	QVector<unsigned char> px(n*n*4);
	QVector<float> acc(n*n*4, 0.f);
	quint32 st = 0x9e3779b9u;
	for(int c=0; c<4; c++)
	{
		float amp = 1.f, sum = 0.f;
		for(int period=8; period<=128; period*=2)
		{
			QVector<float> g(period*period);
			for(int k=0; k<g.size(); k++)
			{
				st ^= st << 13;
				st ^= st >> 17;
				st ^= st << 5;
				g[k] = (float)(st & 0xffffff)/(float)0x1000000;
			}
			float cell = (float)n/period;
			for(int y=0; y<n; y++)
				for(int x=0; x<n; x++)
				{
					float fx = x/cell, fy = y/cell;
					int ix = (int)fx, iy = (int)fy;
					float tx = fx - ix, ty = fy - iy;
					tx = tx*tx*(3.f - 2.f*tx);
					ty = ty*ty*(3.f - 2.f*ty);
					int x0 = ix%period, x1 = (ix + 1)%period, y0 = iy%period, y1 = (iy + 1)%period;
					float a = g[y0*period + x0] + (g[y0*period + x1] - g[y0*period + x0])*tx;
					float b = g[y1*period + x0] + (g[y1*period + x1] - g[y1*period + x0])*tx;
					acc[(y*n + x)*4 + c] += (a + (b - a)*ty)*amp;
				}
			sum += amp;
			amp *= .55f;
		}
		for(int k=0; k<n*n; k++)
			px[k*4 + c] = (unsigned char)MAX(MIN(255, (int)lroundf((acc[k*4 + c]/sum - .5f)*1.6f*255.f + 127.5f)), 0);
	}
	GLint active = 0, bound = 0;
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
	re.glActiveTexture(GL_TEXTURE0 + 7);
	re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
	re.glGenTextures(1, &s_RingNoise);
	re.glBindTexture(GL_TEXTURE_2D, s_RingNoise);
	re.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.constData());
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	re.glGenerateMipmap(GL_TEXTURE_2D);
	re.glBindTexture(GL_TEXTURE_2D, bound);
	re.glActiveTexture(active);
	return s_RingNoise;
}

void ExpSkyLight(AuGLEffects& re, AuGLSLVolCloud& p)
{
	float envLod = 0.f;
	GLuint env = AuExpSky::CurrentCube(envLod);
	re.glActiveTexture(GL_TEXTURE0 + 13);
	re.glBindTexture(GL_TEXTURE_CUBE_MAP, env);
	p.Set1i("texEnv", 13);
	p.Set1i("envOn", env ? 1 : 0);
	p.Set1f("envLod", envLod);
	GLuint adapt = AuExpPost::AdaptTexture();
	re.glActiveTexture(GL_TEXTURE0 + 14);
	re.glBindTexture(GL_TEXTURE_2D, adapt);
	p.Set1i("adapt", 14);
	p.Set1i("autoExp", adapt ? 1 : 0);
	p.Set2f("evRange", AuExpPost::EvMin(), AuExpPost::EvMax());
	p.Set1f("skyCap", 3.03f);
	p.Set1f("lightCap", 1.2f);
}
}

bool AuVolClouds::ExpRingBake(quint32 id, float seed, int kind, GLuint profile)
{
	static ExpVolProgram* s_Bake = 0;
	static bool s_Tried = false;
	if(s_RingTex.contains(id))
		return true;
	if(s_RingFailed || !profile)
		return false;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpRing);
	AuCpuDetailScope cpuBake(AuPerfTimers::CD_ExpRingBake);
	if(!s_Tried)
	{
		s_Tried = true;
		s_Bake = ExpVolLoad(m_RE, "VolCloudQuad.v", "ExpRingBake.f", "fragTrans");
	}
	if(!s_Bake)
	{
		s_RingFailed = true;
		return false;
	}
	if(s_RingTex.size() >= 16)
	{
		for(QHash<quint32, ExpRingTex>::const_iterator ti = s_RingTex.cbegin(); ti != s_RingTex.cend(); ti++)
		{
			GLuint tex[2] = { ti->a, ti->b };
			m_RE.glDeleteTextures(2, tex);
		}
		s_RingTex.clear();
	}
	GLint maxSize = 4096;
	m_RE.glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
	int N = MIN(16384, (int)maxSize);
	StateKeeper keep(m_RE);
	GLboolean scissorWas = m_RE.glIsEnabled(GL_SCISSOR_TEST);
	GLuint tex[2] = { 0, 0 };
	m_RE.glActiveTexture(GL_TEXTURE0 + 5);
	m_RE.glGenTextures(2, tex);
	for(int i=0; i<2; i++)
	{
		m_RE.glBindTexture(GL_TEXTURE_2D, tex[i]);
		m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, N, 1, 0, GL_RGBA, GL_HALF_FLOAT, 0);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	}
	m_RE.glBindTexture(GL_TEXTURE_2D, 0);
	GLuint fbo = 0;
	m_RE.glGenFramebuffers(1, &fbo);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[0], 0);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, tex[1], 0);
	GLenum buffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
	m_RE.glDrawBuffers(2, buffers);
	if(m_RE.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, keep.Framebuffer());
		m_RE.glDeleteFramebuffers(1, &fbo);
		m_RE.glDeleteTextures(2, tex);
		s_RingFailed = true;
		qWarning("AuVolClouds::ExpRingBake target incomplete");
		return false;
	}
	bool rich = kind != 2;
	float gapA = ExpRingGapA(seed);
	AuGLSLVolCloud& b = *s_Bake;
	b.Use();
	BindTexture(b, "texProfile", 3, GL_TEXTURE_2D, profile);
	b.Set1f("seed", seed);
	b.Set1i("ringKind", kind);
	b.Set2f("gaps", gapA, .58f + fmodf(seed*13.7f, 1.f)*.25f);
	b.Set4f("thinGaps", .13f + seed*.1f, .36f + seed*.08f, .71f + seed*.09f, .9f - seed*.06f);
	b.Set4f("ringZone", gapA, rich ? 1.f : 0.f, seed, rich ? 1.f : 0.f);
	b.Set1i("ringColor", 1);
	b.Set1i("cassiniOn", 1);
	b.Set1f("ringTau", 3.f);
	b.Set1f("bakeW", (float)N);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_SCISSOR_TEST);
	m_RE.glViewport(0, 0, N, 1);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, keep.Framebuffer());
	m_RE.glDeleteFramebuffers(1, &fbo);
	m_RE.glActiveTexture(GL_TEXTURE0 + 5);
	for(int i=0; i<2; i++)
	{
		m_RE.glBindTexture(GL_TEXTURE_2D, tex[i]);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		m_RE.glGenerateMipmap(GL_TEXTURE_2D);
	}
	m_RE.glBindTexture(GL_TEXTURE_2D, 0);
	if(scissorWas)
		m_RE.glEnable(GL_SCISSOR_TEST);
	ExpRingTex t;
	t.a = tex[0];
	t.b = tex[1];
	t.kind = kind;
	s_RingTex.insert(id, t);
	return true;
}

bool AuVolClouds::ExpRingSheet(const AuVolRing& r, const AuMatrix4x4& projection, const AuMatrix4x4& model, GLuint profile,
		float ringTime)
{
	static ExpVolProgram* s_Sheet = 0;
	static bool s_Tried = false;
	if(!AuExpPost::FrameActive())
		return false;
	if(!s_Tried)
	{
		s_Tried = true;
		s_Sheet = ExpVolLoad(m_RE, "RingPlus.v", "ExpRing.f");
	}
	if(!s_Sheet || !ExpRingBake(r.id, r.seed, r.kind, profile))
		return false;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpRing);
	const ExpRingTex t = s_RingTex.value(r.id);
	GLuint noise = ExpRingNoiseTex(m_RE);
	GLint viewport[4] = { 0, 0, 1, 1 };
	m_RE.glGetIntegerv(GL_VIEWPORT, viewport);
	AuGLSLVolCloud& p = *s_Sheet;
	p.Use();
	p.SetMatrix("p", projection);
	p.SetMatrix("mv", model);
	p.Set1f("inner", r.inner);
	p.Set1f("outer", r.outer);
	p.Set1f("planetRadius", r.planetRadius);
	p.Set1f("seed", r.seed);
	p.Set1f("ringTime", ringTime);
	p.Set1i("ringKind", r.kind);
	p.Set1i("ringEvent", r.event);
	p.Set3p("eyeLocal", model.UnProject(m_RE.EyeLocation()));
	p.Set3f("airColor", r.air[0], r.air[1], r.air[2]);
	p.Set1f("ambient", r.ambient);
	p.Set3f("planetAlb", .45f, .43f, .4f);
	p.Set1f("airK", MAX(MIN(1.f, r.airDensity), 0.f));
	p.Set1f("pixAng", 2.f*m_TanHalf[1]/(float)(viewport[3] > 0 ? viewport[3] : 1));
	p.Set1f("sparkOn", r.kind == 1 ? 1.f : 0.f);
	ExpOrbitSuns(m_RE, p, model);
	p.Set1i("depthPass", 0);
	p.SetShadowBodiesLocal(model);
	p.SetMatrix("expLocalToEye", model);
	ExpSkyLight(m_RE, p);
	BindTexture(p, "texRingA", 5, GL_TEXTURE_2D, t.a);
	BindTexture(p, "texRingB", 6, GL_TEXTURE_2D, t.b);
	BindTexture(p, "texRingN", 7, GL_TEXTURE_2D, noise);
	m_RE.glEnable(GL_DEPTH_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLE_STRIP, 0, 1442);
	m_RE.glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
	m_RE.glDepthMask(GL_TRUE);
	GLboolean offsetWas = m_RE.glIsEnabled(GL_POLYGON_OFFSET_FILL);
	GLfloat offsetF = 0.f, offsetU = 0.f;
	m_RE.glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &offsetF);
	m_RE.glGetFloatv(GL_POLYGON_OFFSET_UNITS, &offsetU);
	m_RE.glEnable(GL_POLYGON_OFFSET_FILL);
	m_RE.glPolygonOffset(2.f, 8.f);
	p.Set1i("depthPass", 1);
	m_RE.glDrawArrays(GL_TRIANGLE_STRIP, 0, 1442);
	p.Set1i("depthPass", 0);
	m_RE.glPolygonOffset(offsetF, offsetU);
	if(!offsetWas)
		m_RE.glDisable(GL_POLYGON_OFFSET_FILL);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	m_RE.glBindVertexArray(0);
	m_RE.glActiveTexture(GL_TEXTURE0 + 13);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	return true;
}

static ExpShell s_GiantBake;
static bool s_GiantBakeBroken = false;

bool AuVolClouds::ExpGiantBody(const AuVolGiant& g, AuGLVAO& sphere, const AuMatrix4x4& projection,
		const AuMatrix4x4& model)
{
	static ExpVolProgram* s_Giant = 0;
	static bool s_Tried = false;
	static ExpVolProgram* s_Bake = 0;
	static bool s_BakeTried = false;
	if(!g.expBody || !AuExpPost::FrameActive())
		return false;
	AuPoint eye = model.UnProject(m_RE.EyeLocation());
	if(eye.Length() < g.seaRadius + MAX(g.topHeight, 0.f))
		return false;
	if(!s_Tried)
	{
		s_Tried = true;
		s_Giant = ExpVolLoad(m_RE, "ExpGiant.v", "ExpGiant.f");
	}
	if(!s_Giant)
		return false;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpGiant);
	SetView(projection, model);
	GLint viewport[4] = { 0, 0, 1, 1 };
	m_RE.glGetIntegerv(GL_VIEWPORT, viewport);
	float topR = 1.f;
	GLuint trans = g.expAir ? AuExpAtmo::Transmittance(m_RE, *g.expAir, topR) : 0;
	const AuGLSun& sun0 = m_RE.Sun(0);
	AuPoint sunDir = model.UnProject(sun0.m_LocX, sun0.m_LocY, sun0.m_LocZ);
	sunDir.Unit();
	float spin = (float)(QDateTime::currentMSecsSinceEpoch() % 86400000)/1000.f;
	int frame = AuExpPost::FrameNo();
	float screenR = (float)(g.seaRadius/MAX(eye.Length(), 1.)/MAX(m_TanHalf[1], .000001f)*viewport[3]*.5);
	bool bakeOn = false;
	ExpShell& gb = s_GiantBake;
	if(screenR > 120.f && g.key && !s_GiantBakeBroken)
	{
		if(gb.key != g.key && (!gb.tex || frame - gb.used > 2 || screenR > gb.dist*1.5))
		{
			gb.key = g.key;
			gb.face = gb.row = 0;
			gb.readyMs = 0;
		}
		if(gb.key == g.key)
		{
			gb.used = frame;
			gb.dist = screenR;
			if(!s_BakeTried)
			{
				s_BakeTried = true;
				s_Bake = ExpVolLoad(m_RE, "VolCloudQuad.v", "ExpGiantBake.f");
			}
			if(!s_Bake)
				s_GiantBakeBroken = true;
			else if(!gb.tex)
			{
				quint32 key = gb.key;
				if(!ExpShellCreate(m_RE, gb, 1024))
				{
					ExpShellFree(m_RE, gb);
					s_GiantBakeBroken = true;
				}
				gb.key = key;
				gb.used = frame;
				gb.dist = screenR;
			}
			if(gb.tex && !AuExpPost::Held() && gb.baked != frame && (!gb.readyMs || (frame & 7) == 0))
			{
				AuCpuDetailScope cpuBake(AuPerfTimers::CD_ExpShell);
				gb.baked = frame;
				StateKeeper bakeKeep(m_RE);
				GLboolean scissorWas = m_RE.glIsEnabled(GL_SCISSOR_TEST);
				GLint scissorBox[4] = { 0, 0, 0, 0 };
				m_RE.glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
				int N = gb.size, q = N/4;
				m_RE.glBindFramebuffer(GL_FRAMEBUFFER, gb.fbo);
				m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + gb.face,
						gb.tex, 0);
				m_RE.glViewport(0, 0, N, N);
				m_RE.glEnable(GL_SCISSOR_TEST);
				m_RE.glScissor((gb.row & 3)*q, (gb.row >> 2)*q, q, q);
				m_RE.glDisable(GL_BLEND);
				m_RE.glDisable(GL_DEPTH_TEST);
				m_RE.glDisable(GL_CULL_FACE);
				m_RE.glDepthMask(GL_FALSE);
				AuGLSLVolCloud& b = *s_Bake;
				b.Use();
				BindTexture(b, "tex", 0, GL_TEXTURE_2D, g.tex);
				b.Set2f("tileRange", g.tile[0], g.tile[1]);
				b.Set1i("tileFlip", g.flip ? 1 : 0);
				b.Set1i("family", g.family);
				b.Set1f("seed", g.seed);
				b.Set1f("spinTime", spin);
				b.Set1i("face", gb.face);
				b.Set1f("size", (float)N);
				b.Set1f("texel", 2.6f/N);
				b.Set3p("bakeSunL", sunDir);
				m_RE.glBindVertexArray(m_EmptyVAO);
				m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
				if(++gb.row >= 16)
				{
					gb.row = 0;
					m_RE.glActiveTexture(GL_TEXTURE0 + 15);
					m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, gb.tex);
					m_RE.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
					m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
					if(++gb.face >= 6)
					{
						gb.face = 0;
						if(!gb.readyMs)
							gb.readyMs = QDateTime::currentMSecsSinceEpoch();
					}
				}
				m_RE.glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
				if(!scissorWas)
					m_RE.glDisable(GL_SCISSOR_TEST);
			}
			bakeOn = gb.readyMs != 0;
		}
	}
	double proxy = 1.2;
	if(g.meshLon >= 4 && g.meshLat >= 2)
	{
		double dl = 2.*PI/g.meshLon, dt = PI/g.meshLat;
		proxy = 1.002/cos(sqrt(dl*dl + dt*dt)*.5);
	}
	AuGLSLVolCloud& p = *s_Giant;
	p.Use();
	p.SetMatrix("pmv", projection*model);
	p.Set1f("R", g.seaRadius);
	p.Set1f("proxyScale", (float)proxy);
	p.Set3p("eyeL", eye);
	p.Set1f("edgePix", 2.f*m_TanHalf[1]/(float)(viewport[3] > 0 ? viewport[3] : 1));
	for(int i=0; i<3; i++)
	{
		const AuGLSun& sun = m_RE.Sun(i);
		QByteArray index = QByteArray::number(i);
		p.Set3p("sunPos[" + index + "]", model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ));
		p.Set3f("sunCol[" + index + "]", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
		p.Set1f("sunAtten[" + index + "]", sun.m_Enabled ? sun.m_Attenuation : 0.f);
		p.Set1f("sunSize[" + index + "]", sun.m_DiskRadius);
	}
	p.SetShadowBodiesLocal(model);
	p.SetMatrix("expLocalToEye", model);
	ExpSkyLight(m_RE, p);
	float gapA = ExpRingGapA(g.ringSeed);
	if(g.ringId && s_RingTex.contains(g.ringId))
	{
		const ExpRingTex t = s_RingTex.value(g.ringId);
		BindTexture(p, "texRingP", 3, GL_TEXTURE_2D, t.a);
		p.Set4f("ringZone", gapA, 2.f, 0.f, 0.f);
		p.Set1f("ringTauK", 1.6f);
		if(t.kind == 1)
			p.Set3f("ringAlb", .62f, .6f, .57f);
		else
			p.Set3f("ringAlb", .36f, .33f, .3f);
	}
	else
	{
		BindTexture(p, "texRingP", 3, GL_TEXTURE_2D, g.ringId ? RingProfile(g.ringId, g.ringSeed) : m_TexBlue);
		p.Set4f("ringZone", gapA, 0.f, g.ringSeed, 0.f);
		p.Set1f("ringTauK", 3.f);
		p.Set3f("ringAlb", .36f, .33f, .3f);
	}
	p.Set2f("ringR", g.ringId ? g.ringInner : 0.f, g.ringId ? g.ringOuter : 0.f);
	p.Set2f("shineR", g.ringId ? g.ringInner : 0.f, g.ringId ? g.ringOuter : 0.f);
	BindTexture(p, "texGNoise", 12, GL_TEXTURE_3D, m_TexNoise);
	BindTexture(p, "tex", 0, GL_TEXTURE_2D, g.tex);
	p.Set2f("tileRange", g.tile[0], g.tile[1]);
	p.Set1i("tileFlip", g.flip ? 1 : 0);
	p.Set1i("family", g.family);
	p.Set1f("seed", g.seed);
	p.Set1f("spinTime", spin);
	p.Set3f("airColor", g.air[0], g.air[1], g.air[2]);
	p.Set1f("ambient", g.ambient);
	p.Set1i("bakeOn", bakeOn ? 1 : 0);
	BindTexture(p, "texGiantBake", 15, GL_TEXTURE_CUBE_MAP, bakeOn ? gb.tex : 0);
	p.Set1f("bakeTexel", 2.6f/1024.f);
	p.Set1f("bakeK", 1400.f);
	p.Set1i("hasAtm", trans ? 1 : 0);
	p.Set1f("atmTop", topR);
	BindTexture(p, "texTrans", 8, GL_TEXTURE_2D, trans ? trans : m_TexBlue);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	sphere.DrawGL();
	m_RE.glDisable(GL_BLEND);
	m_RE.glActiveTexture(GL_TEXTURE0 + 13);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	m_RE.glActiveTexture(GL_TEXTURE0 + 15);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	return true;
}

bool AuVolClouds::DrawGiantSky(const AuVolGiant& g, const AuMatrix4x4& projection, const AuMatrix4x4& model, float light)
{
	if(!Ready() || !m_GiantSky || !m_GiantSky->Linked() || !m_GiantSkyUp || !m_GiantSkyUp->Linked() || !Capture(projection,
			model))
		return false;
	StateKeeper keep(m_RE);
	const AuGLSun& sun = m_RE.Sun(0);
	AuPoint sunDir = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	sunDir.Unit();
	AuGLSLVolCloud& p = *m_GiantSky;
	p.Use();
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	BindTexture(p, "tex", 0, GL_TEXTURE_2D, g.tex);
	p.Set2f("tileRange", g.tile[0], g.tile[1]);
	p.Set1i("tileFlip", g.flip ? 1 : 0);
	p.Set1f("seed", g.seed);
	p.Set1f("spinTime", (float)(QDateTime::currentMSecsSinceEpoch() % 86400000)/1000.f);
	p.Set3p("sunDir", sunDir);
	float sunPeak = MAX(MAX(MAX(sun.m_ColorB, sun.m_ColorG), sun.m_ColorR), .001f);
	p.Set3f("sunColor", sun.m_ColorR/sunPeak, sun.m_ColorG/sunPeak, sun.m_ColorB/sunPeak);
	p.Set3f("airColor", g.air[0], g.air[1], g.air[2]);
	p.Set1f("light", MAX(.9f, light));
	p.Set1f("seaRadius", g.seaRadius);
	p.Set1f("topHeight", g.topHeight);
	int lowW = m_ViewW/2 > 0 ? m_ViewW/2 : 1, lowH = m_ViewH/2 > 0 ? m_ViewH/2 : 1;
	CreateLowTargets(lowW, lowH);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_BlurFBO);
	m_RE.glViewport(0, 0, lowW, lowH);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, keep.Framebuffer());
	m_RE.glViewport(m_ViewX, m_ViewY, m_ViewW, m_ViewH);
	AuGLSLVolCloud& up = *m_GiantSkyUp;
	up.Use();
	BindTexture(up, "texCloud", 0, GL_TEXTURE_2D, m_TexBlur);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	return true;
}

bool AuVolClouds::DrawSea(const AuVolSea& s, AuGLVAO& sea, const AuMatrix4x4& projection, const AuMatrix4x4& model)
{
	if(!Ready() || !m_Sea || !m_Sea->Linked() || !m_Lava || !m_Lava->Linked())
		return false;
	bool patched = s.patches && !s.patches->counts.isEmpty();
	QVector<GLsizei> counts;
	QVector<const void*> firsts;
	if(patched)
	{
		AuPoint eye = model.UnProject(m_RE.EyeLocation());
		double eyeDist = eye.Length();
		AuPoint eyeDir = eye;
		eyeDir.Unit();
		double horizon = eyeDist > s.seaRadius ? (double)s.seaRadius*s.seaRadius/eyeDist : -1e30;
		const AuViewFrustum frustum(projection);
		for(int i=0; i<s.patches->counts.count(); i++)
		{
			const AuPoint& c = s.patches->centers.at(i);
			double reach = s.patches->radii.at(i) + 300.;
			if(c.Dot(eyeDir) + reach < horizon || !frustum.Sees(model.Project(c), reach))
				continue;
			counts.append(s.patches->counts.at(i));
			firsts.append((const void*)s.patches->firsts.at(i));
		}
		if(counts.isEmpty())
			return true;
	}
	if(!Capture(projection, model))
		return false;
	StateKeeper keep(m_RE);
	if(!CopyScene(keep.Framebuffer()))
		return false;

	AuGLSLVolCloud& p = s.lava ? *m_Lava : *m_Sea;
	p.Use();
	if(!s.lava)
		p.SetShadowBodiesLocal(model);
	p.SetMatrix("p", projection);
	p.SetMatrix("mv", model);
	{
		AuPoint eyeAt = model.UnProject(m_RE.EyeLocation());
		double hx = floor(eyeAt.x/4096.)*4096., hy = floor(eyeAt.y/4096.)*4096., hz = floor(eyeAt.z/4096.)*4096.;
		p.Set3f("eyeHi", (float)hx, (float)hy, (float)hz);
		p.Set3f("eyeLo", (float)(eyeAt.x - hx), (float)(eyeAt.y - hy), (float)(eyeAt.z - hz));
		p.Set3p("viewEye", m_RE.EyeLocation());
	}
	p.Set4f("viewRect", (float)m_ViewX, (float)m_ViewY, (float)m_ViewW, (float)m_ViewH);
	p.Set2f("depthP", m_DepthP[0], m_DepthP[1]);
	p.Set2f("texOffset", s.texOff[0], s.texOff[1]);
	p.Set4f("seaTint", s.tint[0], s.tint[1], s.tint[2], s.tint[3]);
	p.Set3p("eyeLocal", model.UnProject(m_RE.EyeLocation()));
	for(int i=0; i<3; i++)
	{
		const AuGLSun& sun = m_RE.Sun(i);
		QByteArray index = QByteArray::number(i);
		p.Set3p("sunPos[" + index + "]", model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ));
		p.Set3f("sunCol[" + index + "]", sun.m_ColorR, sun.m_ColorG, sun.m_ColorB);
		p.Set1f("sunAtten[" + index + "]", sun.m_Enabled ? sun.m_Attenuation : 0.f);
		p.Set2f("sunSquare[" + index + "]", sun.m_ShadowAngle, (float)sun.m_ShadowCount);
		p.Set3p("sunX[" + index + "]", sun.m_XVec);
		p.Set3p("sunY[" + index + "]", sun.m_YVec);
	}
	int lights = 0;
	for(unsigned int i=0; i<m_RE.MaxLights() && lights<8; i++)
	{
		const AuGLLight& light = m_RE.Light(i);
		if(!light.m_bEnabled)
			continue;
		QByteArray index = QByteArray::number(lights);
		p.Set3p("lightPos[" + index + "]", model.UnProject(light.m_Position));
		p.Set3f("lightCol[" + index + "]", light.m_ColorR, light.m_ColorG, light.m_ColorB);
		p.Set2f("lightK[" + index + "]", light.m_kL, light.m_kQ);
		lights++;
	}
	p.Set1i("lightCount", lights);
	p.Set1f("ambient", s.ambient);
	p.Set1f("skyLevel", s.skyLevel);
	p.Set3f("airColor", s.air[0], s.air[1], s.air[2]);
	p.Set1f("fogDensity", s.fog[0]);
	p.Set3f("fogColor", s.fog[1], s.fog[2], s.fog[3]);
	AuPoint seaEye = model.UnProject(m_RE.EyeLocation());
	AuPoint seaUp = seaEye;
	if(s.ringR > 0.f)
		seaUp = AuPoint(-seaEye.x, 0., s.ringR - seaEye.z);
	seaUp.Unit();
	AuPoint seaEast(-seaUp.y, seaUp.x, 0.);
	if(seaEast.Length() < .001)
		seaEast = AuPoint(1., 0., 0.);
	seaEast.Unit();
	AuPoint seaNorth(seaUp.y*seaEast.z - seaUp.z*seaEast.y, seaUp.z*seaEast.x - seaUp.x*seaEast.z,
			seaUp.x*seaEast.y - seaUp.y*seaEast.x);
	float mph = sqrtf(s.windE*s.windE + s.windN*s.windN);
	AuPoint windTarget(seaEast.x*s.windE + seaNorth.x*s.windN, seaEast.y*s.windE + seaNorth.y*s.windN,
			seaEast.z*s.windE + seaNorth.z*s.windN);
	if(windTarget.Length() < .01)
		windTarget = seaEast;
	windTarget.Unit();
	qint64 now = QDateTime::currentMSecsSinceEpoch();
	float dt = m_SeaClock ? MAX(MIN(.25f, (float)(now - m_SeaClock)/1000.f), 0.f) : 0.f;
	m_SeaClock = now;
	float windGoal = MAX(MIN(1.f, mph/40.f + s.storm*.25f), .05f);
	const AuPoint originGap(seaEye.x - m_WaveOrigin.x, seaEye.y - m_WaveOrigin.y, seaEye.z - m_WaveOrigin.z);
	if(m_WindLevel < 0.f || originGap.Length() > 6000.)
	{
		m_WindLevel = windGoal;
		m_WaveWind = windTarget;
		m_WaveOrigin = AuPoint(seaUp.x*s.seaRadius, seaUp.y*s.seaRadius, seaUp.z*s.seaRadius);
	}
	else
	{
		double steer = dt*.004;
		m_WaveWind = AuPoint(m_WaveWind.x + (windTarget.x - m_WaveWind.x)*steer,
				m_WaveWind.y + (windTarget.y - m_WaveWind.y)*steer,
				m_WaveWind.z + (windTarget.z - m_WaveWind.z)*steer);
		m_WaveWind.Unit();
		m_WindLevel += (windGoal - m_WindLevel)*MIN(1.f, dt*.15f);
	}
	double flowSpeed = dt*(1.2 + 9.*m_WindLevel)*(s.thick ? .4 : 1.);
	m_SeaFlow = AuPoint(m_SeaFlow.x + m_WaveWind.x*flowSpeed, m_SeaFlow.y + m_WaveWind.y*flowSpeed,
			m_SeaFlow.z + m_WaveWind.z*flowSpeed);
	float wind = m_WindLevel;
	float thickness = s.thick ? .5f : 1.f;
	const float amps[5] = { 0.f, .1f*wind*thickness, .07f*(.4f + wind)*thickness, .05f*(.5f + wind)*thickness,
			.03f*(.6f + wind)*thickness };
	const float spread[5] = { 0.f, .38f, -.52f, .85f, -1.1f };
	AuPoint windSide(seaUp.y*m_WaveWind.z - seaUp.z*m_WaveWind.y, seaUp.z*m_WaveWind.x - seaUp.x*m_WaveWind.z,
			seaUp.x*m_WaveWind.y - seaUp.y*m_WaveWind.x);
	for(int i=0; i<5; i++)
	{
		QByteArray index = QByteArray::number(i);
		double c = cos(spread[i]), n = sin(spread[i]);
		p.Set3p("waveDir[" + index + "]", AuPoint(m_WaveWind.x*c + windSide.x*n, m_WaveWind.y*c + windSide.y*n,
				m_WaveWind.z*c + windSide.z*n));
		p.Set1f("waveAmp[" + index + "]", amps[i]);
	}
	p.Set3p("waveOrigin", m_WaveOrigin);
	p.Set3p("flowOffset", m_SeaFlow);
	p.Set1f("windLevel", wind);
	p.Set1f("ringR", s.ringR);
	p.Set1f("waveG", MAX(MIN(90.f, s.gravity), 6.f));
	p.Set1f("rainLevel", s.rain);
	p.Set1f("waveTime", (float)(now % 3600000)/1000.f);
	p.Set1i("ssrSteps", s_WaterMode == 2 ? 40 : 0);
	p.Set1f("cloudRadius", s.texWx ? s.cloudRadius : 0.f);
	p.Set2f("offWx", s.offWx[0], s.offWx[1]);
	p.Set2f("minWx", s.minWx[0], s.minWx[1]);
	p.Set2f("maxWx", s.maxWx[0], s.maxWx[1]);
	BindTexture(p, "tex", 0, GL_TEXTURE_2D, s.texSea);
	BindTexture(p, "texBump", 1, GL_TEXTURE_2D, s.texBump);
	BindTexture(p, "texWx", 2, GL_TEXTURE_2D, s.texWx);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	BindTexture(p, "texScene", 7, GL_TEXTURE_2D, m_TexCopy);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	sea.SelectGL();
	AuRenderCounters::NameProgram(&p, s.lava ? "New Lava" : "New Water");
	if(patched)
	{
		sea.DrawGLSpareMulti(counts.constData(), firsts.constData(), counts.count());
	}
	else
		sea.DrawGL();
	if(AuRenderCounters::s_On)
		AuRenderCounters::NameProgram(0, 0);
	sea.DeselectGL();
	return true;
}

bool AuVolClouds::CopyScene(GLint framebuffer, const int* rect)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_AtmCopy);
	if(!m_CopyFBO)
	{
		m_RE.glGenFramebuffers(1, &m_CopyFBO);
		m_RE.glGenTextures(1, &m_TexCopy);
	}
	if(m_ViewW != m_CopyW || m_ViewH != m_CopyH)
	{
		m_RE.glBindTexture(GL_TEXTURE_2D, m_TexCopy);
		if(AuGLSLShader::ExpGraphics())
			m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_ViewW, m_ViewH, 0, GL_RGBA, GL_FLOAT, 0);
		else
			m_RE.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_ViewW, m_ViewH, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_CopyFBO);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TexCopy, 0);
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
		m_CopyW = m_ViewW;
		m_CopyH = m_ViewH;
	}
	while(m_RE.glGetError() != GL_NO_ERROR)
		;
	int x0 = 0, y0 = 0, x1 = m_ViewW, y1 = m_ViewH;
	if(rect)
	{
		x0 = MAX(0, rect[0] - m_ViewX - 2);
		y0 = MAX(0, rect[1] - m_ViewY - 2);
		x1 = MIN(m_ViewW, rect[0] - m_ViewX + rect[2] + 2);
		y1 = MIN(m_ViewH, rect[1] - m_ViewY + rect[3] + 2);
		if(x1 <= x0 || y1 <= y0)
		{
			x0 = y0 = 0;
			x1 = m_ViewW;
			y1 = m_ViewH;
		}
	}
	m_RE.glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
	m_RE.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_CopyFBO);
	m_RE.glBlitFramebuffer(m_ViewX + x0, m_ViewY + y0, m_ViewX + x1, m_ViewY + y1, x0, y0, x1, y1, GL_COLOR_BUFFER_BIT,
			GL_NEAREST);
	bool copied = m_RE.glGetError() == GL_NO_ERROR;
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	return copied;
}

void AuVolClouds::DrawRingShadow(const AuVolCloudWorld& w, float strength)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_CloudShadow);
	StateKeeper keep(m_RE);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_DST_COLOR, GL_ZERO);
	AuGLSLVolCloud& p = *m_RingShadow;
	p.Use();
	SetCommon(p, w);
	SetRing(p, w);
	SetCamera(p);
	BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	p.Set1f("shadowStrength", strength);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
}

void AuVolClouds::DrawRingVolume(const AuVolCloudWorld& w, float fade, int scalePercent)
{
	StateKeeper keep(m_RE);
	int divisor = (scalePercent >= 100 ? 1 : scalePercent >= 50 ? 2 : 4);
	int lowW = m_ViewW/divisor > 0 ? m_ViewW/divisor : 1, lowH = m_ViewH/divisor > 0 ? m_ViewH/divisor : 1;
	CreateLowTargets(lowW, lowH);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glViewport(0, 0, lowW, lowH);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_MarchFBO);
	{
		AuGpuPassScope gpuMarch(AuPerfTimers::GP_CloudMarch);
		AuGLSLVolCloud& p = *m_RingMarch;
		p.Use();
		SetCommon(p, w);
		SetRing(p, w);
		SetAir(p, w);
		SetCamera(p);
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		BindTexture(p, "texBlue", 8, GL_TEXTURE_2D, m_TexBlue);
		p.Set1f("pixelAngle", m_TanHalf[1]*2.f/lowH);
		p.Set2f("slab", -.1f, 2.6f);
		p.Set1f("reach", w.ringR*w.ringAngle*1.5f);
		p.Set1i("volSamples", VOL_STEPS);
		p.Set1i("lightTaps", 3);
		p.Set4f("cloudColor", w.cloudColor[0], w.cloudColor[1], w.cloudColor[2], 1.f);
		p.Set1i("flashCount", w.flashCount);
		m_RE.glUniform4fv(p.Location("flashP[0]"), 8, w.flash);
		p.Set1f("flashRadius", .0035f);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	Composite(lowW, lowH, fade, keep.Framebuffer(), m_TexColor, m_TexDist);
	DrawGlare(w);
}

void AuVolClouds::DrawVolume(const AuVolCloudWorld& w, float, int scalePercent)
{
	StateKeeper keep(m_RE);
	int divisor = (scalePercent >= 100 ? 1 : scalePercent >= 50 ? 2 : 4);
	int lowW = m_ViewW/divisor > 0 ? m_ViewW/divisor : 1, lowH = m_ViewH/divisor > 0 ? m_ViewH/divisor : 1;
	CreateLowTargets(lowW, lowH);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_EmptyVAO);

	bool temporal = m_Temporal && m_Temporal->Linked() && CreateHistTargets(lowW, lowH);
	bool reuse = false;
	if(temporal)
	{
		qint64 now = QDateTime::currentMSecsSinceEpoch();
		const AuPoint moved(m_Eye.x - m_HistEye.x, m_Eye.y - m_HistEye.y, m_Eye.z - m_HistEye.z);
		double turn = m_CamF.x*m_HistF.x + m_CamF.y*m_HistF.y + m_CamF.z*m_HistF.z;
		reuse = m_HistValid && now >= m_HistMs && now - m_HistMs < 250 && m_HistLayer == w.layerRadius
				&& m_HistSurf == w.surfRadius &&
				moved.Length() < 5000. && turn > .94 && m_HistTan[0] == m_TanHalf[0] && m_HistTan[1] == m_TanHalf[1];
		m_HistMs = now;
	}
	else
		m_HistValid = false;
	static const int gridOff[4][2] = { { 0, 0 }, { 1, 1 }, { 1, 0 }, { 0, 1 } };
	int stride = reuse ? 2 : 1;
	int offX = reuse ? gridOff[m_VolFrame & 3][0] : 0, offY = reuse ? gridOff[m_VolFrame & 3][1] : 0;
	m_RE.glViewport(0, 0, reuse ? (lowW + 1)/2 : lowW, reuse ? (lowH + 1)/2 : lowH);

	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, reuse ? m_QuarterFBO : m_MarchFBO);
	{
		AuGpuPassScope gpuMarch(AuPerfTimers::GP_CloudMarch);
		AuGLSLVolCloud& p = *m_March;
		p.Use();
		SetCommon(p, w);
		SetCamera(p);
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		BindTexture(p, "texBlue", 8, GL_TEXTURE_2D, m_TexBlue);
		p.Set1i("volFlags", VOL_FLAGS);
		p.Set1f("expLimb", AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive() ? 1.f : 0.f);
		p.Set1i("deckSplit", 1);
		p.Set1f("pixelAngle", m_TanHalf[1]*2.f/lowH);
		p.Set1f("layerRadius", w.layerRadius);
		p.Set1f("liftFeet", w.liftFeet);
		p.Set2f("slab", -.1f, 2.6f);
		p.Set1i("volSamples", VOL_STEPS);
		p.Set1i("frameIndex", temporal ? (int)(m_VolFrame & 0xffff) : 0);
		m_RE.glUniform4i(p.Location("marchGrid"), offX, offY, stride, 0);
		p.Set2f("marchSize", (float)lowW, (float)lowH);
		p.Set1i("marchFast", 1);
		p.Set1i("lightTaps", 3);
		p.Set4f("cloudColor", w.cloudColor[0], w.cloudColor[1], w.cloudColor[2], 1.f);
		SetAir(p, w);
		p.Set1i("flashCount", w.flashCount);
		m_RE.glUniform4fv(p.Location("flashP[0]"), 8, w.flash);
		p.Set1f("flashRadius", .0035f);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}

	GLuint color = m_TexColor, dist = m_TexDist;
	m_RE.glViewport(0, 0, lowW, lowH);
	if(temporal)
	{
		AuGpuPassScope gpuTemporal(AuPerfTimers::GP_CloudTemporal);
		int next = 1 - m_HistIdx;
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_HistFBO[next]);
		AuGLSLVolCloud& t = *m_Temporal;
		t.Use();
		BindTexture(t, "texFresh", 0, GL_TEXTURE_2D, reuse ? m_TexQColor : m_TexColor);
		BindTexture(t, "texFreshDist", 1, GL_TEXTURE_2D, reuse ? m_TexQDist : m_TexDist);
		BindTexture(t, "texHist", 2, GL_TEXTURE_2D, m_TexHist[m_HistIdx]);
		BindTexture(t, "texHistDist", 3, GL_TEXTURE_2D, m_TexHistDist[m_HistIdx]);
		BindTexture(t, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		SetCamera(t);
		m_RE.glUniform4i(t.Location("marchGrid"), offX, offY, stride, 0);
		t.Set2f("marchSize", (float)lowW, (float)lowH);
		t.Set3p("eyeShift", AuPoint(m_Eye.x - m_HistEye.x, m_Eye.y - m_HistEye.y, m_Eye.z - m_HistEye.z));
		t.Set3p("prevF", m_HistF);
		t.Set3p("prevR", m_HistR);
		t.Set3p("prevU", m_HistU);
		t.Set2f("prevTan", m_HistTan[0], m_HistTan[1]);
		t.Set1f("histWeight", reuse ? 1.f : 0.f);
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
		m_HistIdx = next;
		m_HistValid = true;
		m_HistEye = m_Eye;
		m_HistF = m_CamF;
		m_HistR = m_CamR;
		m_HistU = m_CamU;
		m_HistTan[0] = m_TanHalf[0];
		m_HistTan[1] = m_TanHalf[1];
		m_HistLayer = w.layerRadius;
		m_HistSurf = w.surfRadius;
		color = m_TexHist[next];
		dist = m_TexHistDist[next];
	}
	m_VolFrame++;

	{
		WxFxGL& wx = GetWxFx(this);
		wx.cloudColor = color;
		wx.cloudDist = dist;
		wx.cloudSerial = m_CaptureSerial;
	}
	Composite(lowW, lowH, 1.f, keep.Framebuffer(), color, dist);
	DrawGlare(w);
}

bool AuVolClouds::DrawWeather(const AuVolCloudWorld& w, const AuVolWx& fx, float ambient, int scalePercent)
{
	if(fx.Empty() || !Ready())
		return false;
	WxFxGL& g = GetWxFx(this);
	if(!g.tried)
	{
		g.tried = true;
		GLint current = 0;
		m_RE.glGetIntegerv(GL_CURRENT_PROGRAM, &current);
		const AuGLSLProgramOpt opt(m_RE.MaxLights(), &m_RE.GLSL());
		g.prog = new AuGLSLVolCloud("VolCloudQuad.v", "VolWx.f");
		AuGLSLHoldSource(true);
		g.prog->Build(m_RE, opt);
		AuGLSLHoldSource(false);
		m_RE.glUseProgram(current);
		if(!g.prog->Linked())
			qWarning("AuVolClouds::DrawWeather - VolWx did not link");
	}
	if(!g.prog || !g.prog->Linked())
		return false;

	StateKeeper keep(m_RE);
	int divisor = (scalePercent >= 100 ? 1 : scalePercent >= 50 ? 2 : 4);
	int lowW = m_ViewW/divisor > 0 ? m_ViewW/divisor : 1, lowH = m_ViewH/divisor > 0 ? m_ViewH/divisor : 1;
	CreateLowTargets(lowW, lowH);
	if(!g.fbo)
	{
		m_RE.glGenFramebuffers(1, &g.fbo);
		m_RE.glGenTextures(1, &g.texColor);
		m_RE.glGenTextures(1, &g.texDist);
	}
	if(g.w != lowW || g.h != lowH)
	{
		const GLuint texs[2] = { g.texColor, g.texDist };
		const GLenum formats[2] = { GL_RGBA16F, GL_RG32F };
		const GLenum bases[2] = { GL_RGBA, GL_RG };
		for(int i=0; i<2; i++)
		{
			m_RE.glBindTexture(GL_TEXTURE_2D, texs[i]);
			m_RE.glTexImage2D(GL_TEXTURE_2D, 0, formats[i], lowW, lowH, 0, bases[i], GL_FLOAT, 0);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
		m_RE.glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g.texColor, 0);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, g.texDist, 0);
		const GLenum buffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		m_RE.glDrawBuffers(2, buffers);
		g.w = lowW;
		g.h = lowH;
	}

	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_EmptyVAO);
	m_RE.glViewport(0, 0, lowW, lowH);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
	{
		AuGpuPassScope gpuMarch(AuPerfTimers::GP_CloudMarch);
		AuGLSLVolCloud& p = *g.prog;
		p.Use();
		SetCommon(p, w);
		SetCamera(p);
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
		bool cloudOn = g.cloudSerial == m_CaptureSerial && g.cloudColor && g.cloudDist;
		BindTexture(p, "texCloud", 0, GL_TEXTURE_2D, cloudOn ? g.cloudColor : m_TexBlue);
		BindTexture(p, "texCloudDist", 1, GL_TEXTURE_2D, cloudOn ? g.cloudDist : m_TexBlue);
		p.Set1i("cloudOn", cloudOn ? 1 : 0);
		p.Set1f("pixelAngle", m_TanHalf[1]*2.f/lowH);
		p.Set1f("surfRadius", w.surfRadius);
		p.Set1f("layerRadius", w.layerRadius);
		p.Set3p("sunPos", w.sunPos);
		p.Set3f("sunColor", w.sunColor[0], w.sunColor[1], w.sunColor[2]);
		p.Set1f("sunAtten", w.sunAtten);
		p.Set1f("sunRadius", w.sunRadius);
		p.Set1f("ambient", ambient);
		p.Set1f("wxTime", (float)(QDateTime::currentMSecsSinceEpoch() % 3600000)/1000.f);
		p.Set1f("gDensity", fx.groundDensity);
		p.Set3f("gColor", fx.groundColor[0], fx.groundColor[1], fx.groundColor[2]);
		p.Set1f("gTop", fx.groundTop > 1.f ? fx.groundTop : 1.f);
		p.Set1f("gEyeH", fx.groundEyeH);
		p.Set1f("gReach", fx.groundReach);
		p.Set3f("gWind", fx.groundWind[0], fx.groundWind[1], fx.groundWind[2]);
		p.Set3f("gGlow", fx.groundGlow[0], fx.groundGlow[1], fx.groundGlow[2]);
		p.Set1f("gGrain", fx.groundGrain);
		p.Set1f("gForward", fx.groundForward);
		p.Set1f("shaftAmount", fx.shaftAmount);
		int funnels = MAX(MIN((int)AuVolWx::FunnelMax, fx.funnelCount), 0);
		p.Set1i("funnelCount", funnels);
		if(funnels)
		{
			m_RE.glUniform4fv(p.Location("funnelA[0]"), funnels, fx.funnelA);
			m_RE.glUniform4fv(p.Location("funnelU[0]"), funnels, fx.funnelU);
			m_RE.glUniform4fv(p.Location("funnelB[0]"), funnels, fx.funnelB);
			m_RE.glUniform4fv(p.Location("funnelC[0]"), funnels, fx.funnelC);
		}
		int plumes = MAX(MIN((int)AuVolWx::PlumeMax, fx.plumeCount), 0);
		p.Set1i("plumeCount", plumes);
		if(plumes)
		{
			m_RE.glUniform4fv(p.Location("plumeA[0]"), plumes, fx.plumeA);
			m_RE.glUniform4fv(p.Location("plumeU[0]"), plumes, fx.plumeU);
			m_RE.glUniform4fv(p.Location("plumeW[0]"), plumes, fx.plumeW);
			m_RE.glUniform4fv(p.Location("plumeC[0]"), plumes, fx.plumeC);
		}
		m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	Composite(lowW, lowH, 1.f, keep.Framebuffer(), g.texColor, g.texDist);
	return true;
}

void AuVolClouds::DrawGlare(const AuVolCloudWorld& w)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_CloudGlare);
	if(!m_Glare || !m_Glare->Linked())
		return;
	AuPoint toSun(w.sunPos.x - m_Eye.x, w.sunPos.y - m_Eye.y, w.sunPos.z - m_Eye.z);
	toSun.Unit();
	float ahead = (float)(toSun.x*m_CamF.x + toSun.y*m_CamF.y + toSun.z*m_CamF.z);
	if(ahead < .05f)
		return;
	float u = (float)(toSun.x*m_CamR.x + toSun.y*m_CamR.y + toSun.z*m_CamR.z)/ahead/m_TanHalf[0]*.5f + .5f;
	float v = (float)(toSun.x*m_CamU.x + toSun.y*m_CamU.y + toSun.z*m_CamU.z)/ahead/m_TanHalf[1]*.5f + .5f;
	if(u < -.05f || u > 1.05f || v < -.05f || v > 1.05f)
		return;
	AuPoint up = m_Eye;
	if(w.ring)
		up = AuPoint(-m_Eye.x, 0., w.ringR - m_Eye.z);
	up.Unit();
	float elevation = (float)(toSun.x*up.x + toSun.y*up.y + toSun.z*up.z);
	float rise = MAX(MIN(1.f, (elevation + .03f)/.15f), 0.f);
	if(rise <= 0.f)
		return;
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFunc(GL_ONE, GL_ONE);
	AuGLSLVolCloud& p = *m_Glare;
	p.Use();
	BindTexture(p, "texCloud", 0, GL_TEXTURE_2D, m_TexBlur);
	BindTexture(p, "texDepth", 2, GL_TEXTURE_2D, m_TexDepth);
	p.Set2f("sunUV", u, v);
	p.Set1f("aspect", m_TanHalf[0]/m_TanHalf[1]);
	p.Set3f("glareColor", w.sunColor[0]*rise, w.sunColor[1]*rise, w.sunColor[2]*rise);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
}

void AuVolClouds::DrawGlobe(const AuVolCloudWorld& w, AuGLVAO& sphere, const AuMatrix4x4& pmv, GLuint planetTexture, float atmR,
		float atmG, float atmB,
		float atmA, float ambient, bool lava, float fade, bool overlay)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_FarGlobe);
	StateKeeper keep(m_RE);
	AuGLSLVolCloud& p = *m_Globe;
	p.Use();
	SetCommon(p, w);
	p.SetMatrix("pmv", pmv);
	p.Set1f("surfRadius", w.surfRadius);
	p.Set4f("atmosphereColor", atmR, atmG, atmB, atmA);
	BindTexture(p, "texPlanet", 0, GL_TEXTURE_2D, planetTexture);
	p.Set4f("cloudColor", w.cloudColor[0], w.cloudColor[1], w.cloudColor[2], 1.f);
	p.Set1f("ambient", ambient);
	p.Set3p("sunPos", w.sunPos);
	p.Set3f("sunColor", w.sunColor[0], w.sunColor[1], w.sunColor[2]);
	p.Set3f("sunsetColor", 1.f, .55f, .3f);
	p.Set1f("sunAtten", w.sunAtten);
	p.Set1f("sunRadius", w.sunRadius);
	p.Set3p("eyePos", m_Eye);
	p.Set1i("labLava", lava ? 1 : 0);
	SetRingShadow(p, w);
	p.Set1f("atmFar", 1.f);
	p.Set1f("farFade", fade);
	p.Set1i("farOverlay", overlay ? 1 : 0);
	p.Set2f("depthP", m_DepthP[0], m_DepthP[1]);
	if(overlay)
		BindTexture(p, "texDepth", 9, GL_TEXTURE_2D, m_TexDepth);
	p.Set1i("flashCount", w.flashCount);
	m_RE.glUniform4fv(p.Location("flashP[0]"), 8, w.flash);
	p.Set1f("flashRadius", .0035f);
	if(overlay)
	{
		m_RE.glDisable(GL_DEPTH_TEST);
		m_RE.glDepthMask(GL_FALSE);
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	}
	sphere.DrawGL();
}
