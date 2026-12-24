// Copyright (c) 2026 OpenShores

#ifndef AuExpProgram_H
#define AuExpProgram_H

#include "auglsl.h"
#include <QByteArray>
#include <QHash>
#include <QString>

class AUGL_DLL AuExpProgram
{
public:
	AuExpProgram();

	bool Build(AuOpenGLFunctions& gl, const char* vertexName, const char* fragmentName, const char* const* attribs,
			int attribCount, QString& why);
	void Release(AuOpenGLFunctions& gl);
	static GLuint CompileShader(AuOpenGLFunctions& gl, GLenum type, const char* name, QString& why);

	inline bool Linked() const
	{
		return m_Id != 0;
	}

	GLint Loc(const char* name);
	void Use();
	void U1i(const char* name, int v);
	void U1f(const char* name, float v);
	void U2f(const char* name, float a, float b);
	void U3f(const char* name, float a, float b, float c);
	void U4f(const char* name, float a, float b, float c, float d);
	void UMat3(const char* name, const float* m);
	void UMat4(const char* name, const float* m);

private:
	GLuint Compile(GLenum type, const char* name, QString& why);

	AuOpenGLFunctions*					m_GL;
	GLuint								m_Id;
	QHash<QByteArray, GLint>			m_Loc;
};

#endif
