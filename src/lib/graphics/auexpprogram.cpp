// Copyright (c) 2026 OpenShores

#include "auexpprogram.h"
#include <string.h>

extern QHash<QString, QByteArray> s_GLSLProgramSrc;

AuExpProgram::AuExpProgram()
{
	m_GL = 0;
	m_Id = 0;
}

GLuint AuExpProgram::Compile(GLenum type, const char* name, QString& why)
{
	return CompileShader(*m_GL, type, name, why);
}

GLuint AuExpProgram::CompileShader(AuOpenGLFunctions& gl, GLenum type, const char* name, QString& why)
{
	QHash<QString, QByteArray>::const_iterator it = s_GLSLProgramSrc.constFind(QString("%1.glsl").arg(name));
	if(it == s_GLSLProgramSrc.constEnd() || it->isEmpty())
	{
		why = QString("%1 missing").arg(name);
		return 0;
	}
	QByteArray src = qUncompress(*it);
	if(src.isEmpty())
	{
		why = QString("%1 unreadable").arg(name);
		return 0;
	}
	int v = GLMajorVersion == 3 && GLMinorVersion < 3 ? 130 + GLMinorVersion*10 : GLMajorVersion*100 + GLMinorVersion*10;
	src.replace(QByteArray("#version 150"), QByteArray("#version ") + QByteArray::number(v));
	static const char* const includes[12][2] =
	{
		{ "#VolCloudRingSide", "H_VolCloudRingAir.glsl" },
		{ "#VolCloudRing", "H_VolCloudRing.glsl" },
		{ "#VolCloudAir", "H_VolCloudAir.glsl" },
		{ "#VolCloudGlobeSide", "H_VolCloudGlobeAir.glsl" },
		{ "#VolCloudLight", "H_VolCloudLight.glsl" },
		{ "#DitherFrag", "H_Dither.glsl" },
		{ "#LandFrag", "H_Land.glsl" },
		{ "#CloakFrag", "H_Cloak.glsl" },
		{ "#PatternFrag", "H_Pattern.glsl" },
		{ "#PatternVert", "H_PatternVert.glsl" },
		{ "#ValueNoise", "H_Noise.glsl" },
		{ "#VolCloudCommon", "H_VolCloud.glsl" }
	};
	for(int i=0; i<12; i++)
		if(src.contains(includes[i][0]))
		{
			QHash<QString, QByteArray>::const_iterator inc = s_GLSLProgramSrc.constFind(QString(includes[i][1]));
			if(inc == s_GLSLProgramSrc.constEnd() || inc->isEmpty())
			{
				why = QString("%1 missing %2").arg(name).arg(includes[i][1]);
				return 0;
			}
			src.replace(QByteArray(includes[i][0]), qUncompress(*inc));
		}
	if(src.contains("#ExpLight"))
	{
		QHash<QString, QByteArray>::const_iterator inc = s_GLSLProgramSrc.constFind(QString("H_ExpLight.glsl"));
		if(inc == s_GLSLProgramSrc.constEnd() || inc->isEmpty())
		{
			why = QString("%1 missing H_ExpLight.glsl").arg(name);
			return 0;
		}
		src.replace(QByteArray("#ExpLight"), QByteArray("#define EXP_LIGHT 1\n") + qUncompress(*inc));
	}
	GLuint shader = gl.glCreateShader(type);
	const char* text = src.constData();
	gl.glShaderSource(shader, 1, &text, 0);
	gl.glCompileShader(shader);
	GLint compiled = 0;
	gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
	if(!compiled)
	{
		GLint length = 0;
		gl.glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
		QByteArray log(MAX(1, length), '\0');
		gl.glGetShaderInfoLog(shader, log.size(), 0, log.data());
		why = QString("%1 compile %2").arg(name).arg(QString::fromLatin1(log.constData()).trimmed());
		gl.glDeleteShader(shader);
		return 0;
	}
	return shader;
}

bool AuExpProgram::Build(AuOpenGLFunctions& gl, const char* vertexName, const char* fragmentName, const char* const* attribs,
		int attribCount, QString& why)
{
	m_GL = &gl;
	m_Loc.clear();
	GLuint vs = Compile(GL_VERTEX_SHADER, vertexName, why);
	GLuint fs = vs ? Compile(GL_FRAGMENT_SHADER, fragmentName, why) : 0;
	if(!vs || !fs)
	{
		if(vs)
			gl.glDeleteShader(vs);
		return false;
	}
	GLuint id = gl.glCreateProgram();
	gl.glAttachShader(id, vs);
	gl.glAttachShader(id, fs);
	for(int i=0; i<attribCount; i++)
		gl.glBindAttribLocation(id, i, attribs[i]);
	gl.glBindFragDataLocation(id, 0, "fragColor");
	gl.glBindFragDataLocation(id, 1, "fragStar");
	gl.glLinkProgram(id);
	GLint linked = 0;
	gl.glGetProgramiv(id, GL_LINK_STATUS, &linked);
	gl.glDetachShader(id, vs);
	gl.glDetachShader(id, fs);
	gl.glDeleteShader(vs);
	gl.glDeleteShader(fs);
	if(!linked)
	{
		gl.glDeleteProgram(id);
		why = QString("%1 %2 link").arg(vertexName).arg(fragmentName);
		return false;
	}
	GLuint expBlock = gl.glGetUniformBlockIndex(id, "ExpLightBlock");
	if(expBlock != GL_INVALID_INDEX)
		gl.glUniformBlockBinding(id, expBlock, 8);
	m_Id = id;
	return true;
}

void AuExpProgram::Release(AuOpenGLFunctions& gl)
{
	if(m_Id)
		gl.glDeleteProgram(m_Id);
	m_Id = 0;
	m_Loc.clear();
}

GLint AuExpProgram::Loc(const char* name)
{
	QHash<QByteArray, GLint>::const_iterator it = m_Loc.constFind(QByteArray::fromRawData(name, (int)strlen(name)));
	if(it != m_Loc.constEnd())
		return *it;
	GLint loc = m_GL->glGetUniformLocation(m_Id, name);
	m_Loc.insert(QByteArray(name), loc);
	return loc;
}

void AuExpProgram::Use()
{
	m_GL->glUseProgram(m_Id);
}

void AuExpProgram::U1i(const char* name, int v)
{
	m_GL->glUniform1i(Loc(name), v);
}

void AuExpProgram::U1f(const char* name, float v)
{
	m_GL->glUniform1f(Loc(name), v);
}

void AuExpProgram::U2f(const char* name, float a, float b)
{
	m_GL->glUniform2f(Loc(name), a, b);
}

void AuExpProgram::U3f(const char* name, float a, float b, float c)
{
	m_GL->glUniform3f(Loc(name), a, b, c);
}

void AuExpProgram::U4f(const char* name, float a, float b, float c, float d)
{
	m_GL->glUniform4f(Loc(name), a, b, c, d);
}

void AuExpProgram::UMat3(const char* name, const float* m)
{
	m_GL->glUniformMatrix3fv(Loc(name), 1, GL_FALSE, m);
}

void AuExpProgram::UMat4(const char* name, const float* m)
{
	m_GL->glUniformMatrix4fv(Loc(name), 1, GL_FALSE, m);
}
