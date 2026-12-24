//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: main.cpp,v 1.15 2022/02/19 18:39:13 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

//
#include "auatomres.h"
#include "aubodypartsres.h"
#include "auclientapp.h"
#include "auclientframe.h"
#include "auclientlib.h"
#include "auclientmailres.h"
#include "auclientres.h"
#include "aumodelres.h"
#include "autexture.h"
#include <iostream>
#include <QDir>
#include <QMessageBox>
#include <QSettings>
#include "auglobal.h"
#include "auglsl.h"
#include "auvolclouds.h"
#include "auglmodelmaker.h"
#include "oldshipconvert.h"
#include <signal.h>

#if defined(_WIN32)
extern "C"
{
	__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

void SignalHandler(int value)
{
	auApp->HandleSignal(value);
}

int main(int argc, char** argv)
{
	OldShip::RegisterPlanExpander();
	int returnValue;
	{
		// Install signal handler(s).
		signal(SIGINT, SignalHandler);
		signal(SIGTERM, SignalHandler);
#if !defined(Q_OS_WIN)
		signal(SIGPIPE, SignalHandler);	// Broken pipe gets ignored.
		signal(SIGHUP, SignalHandler);
		signal(SIGQUIT, SignalHandler);
#endif

		// Determine the path to my files.
		QFileInfo exe(QString::fromLocal8Bit(argv[0]));
		QDir dir(exe.absoluteDir());

		// Change my current directory.
		QDir::setCurrent(dir.absolutePath());

		QStringList libPaths;
#if defined(Q_OS_MACOS)
		libPaths << dir.absolutePath();
		dir.cdUp();
		dir.cd("PlugIns");
		libPaths << dir.absolutePath();
#elif defined(Q_OS_WIN)
		libPaths << dir.absolutePath();
		dir.cd("platforms");
		libPaths << dir.absolutePath();
#endif
		libPaths << QCoreApplication::libraryPaths();

		/*
		qDebug() << "Library Paths";
		for(QStringList::const_iterator pi = libPaths.cbegin(); pi != libPaths.cend(); pi++)
			qDebug() << *pi;
		*/

		QCoreApplication::setLibraryPaths(libPaths);
		//QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

		// Must set default OpenGL version before app constructor, particularly for Mac.
		QSurfaceFormat glformat;
		glformat.setProfile(QSurfaceFormat::CoreProfile);
		glformat.setVersion(GLMajorVersion, GLMinorVersion);

		{
			QSettings::Format settingsFormat = QSettings::NativeFormat;
			bool expGraphics = false;
			for(int i=1; i<argc; i++)
			{
				if(QString::fromLocal8Bit(argv[i]) == "-ini")
					settingsFormat = QSettings::IniFormat;
				else if(QString::fromLocal8Bit(argv[i]) == "-exp")
					expGraphics = true;
			}
			QSettings displaySettings(settingsFormat, QSettings::UserScope, "OpenShores", "OpenShores");
			int graphicsStyle = displaySettings.value("/Settings/GraphicsStyle", -1).toInt();
			if(graphicsStyle < 0 || graphicsStyle > 2)
				graphicsStyle = displaySettings.value("/Settings/ExpGraphics", 0).toInt() == 1 ? 2 : 1;
			bool classicGraphics = !expGraphics && graphicsStyle == 0;
			AuGLSLShader::SetExpGraphics(expGraphics || graphicsStyle == 2);
			AuVolClouds::SetClassic(classicGraphics);
			AuGlobal::SetClassicGraphics(classicGraphics);
			AuGLSLShader::SetPerPixelLighting(!classicGraphics
					&& displaySettings.value(AuGlobal::PerPixelLightingKey(), false).toBool());
			AuGLSLShader::SetPerPixelSkinGloss(displaySettings.value(AuGlobal::PerPixelSkinGlossKey(), .4).toFloat());
			AuGLSLShader::SetPerPixelClothGloss(displaySettings.value(AuGlobal::PerPixelClothGlossKey(), .1).toFloat());
			AuGLSLShader::SetPerPixelHairGloss(displaySettings.value(AuGlobal::PerPixelHairGlossKey(), .5).toFloat());
			AuGLSLShader::SetShadows(!classicGraphics && displaySettings.value(AuGlobal::ShadowsKey(), false).toBool());
			AuGLSLShader::SetShadowsDebug(displaySettings.value(AuGlobal::ShadowsDebugKey(), false).toBool());
			AuGLSLShader::SetShadowMaps(displaySettings.value(AuGlobal::ShadowMapsKey(), true).toBool());
			AuGLSLShader::SetShadowMapSoftness(displaySettings.value(AuGlobal::ShadowMapSoftnessKey(), 1).toInt());
			AuGLSLShader::SetShadowMapSize(displaySettings.value(AuGlobal::ShadowMapSizeKey(), 2048).toInt());
			AuGLSLShader::SetShadowMapRadiusMeters(displaySettings.value(AuGlobal::ShadowMapRadiusKey(), 500.).toDouble());
			AuGLSLShader::SetShadowMapBias(displaySettings.value(AuGlobal::ShadowMapBiasKey(), 1.).toDouble());
			AuRenderCounters::s_On = displaySettings.value(AuGlobal::RenderCountersKey(), false).toBool();
			glformat.setSwapInterval(displaySettings.value("/Settings/FrameRateCap", -2).toInt() == -1 ? 1 : 0);
			AuGLSLShader::SetShadowCasters(displaySettings.value(AuGlobal::ShadowCastersKey(), 15).toUInt());
			AuGLSLShader::SetShadowSecondSun(displaySettings.value(AuGlobal::ShadowSecondSunKey(), false).toBool());
			AuGLSLShader::SetShadowLights(displaySettings.value(AuGlobal::ShadowLightsKey(), 0).toInt());
			AuGLSLShader::SetShadowCasterLimitMeters(SSF_Creatures,
					displaySettings.value(AuGlobal::ShadowCreatureDistanceKey(), 100).toInt());
			AuGLSLShader::SetShadowCasterLimitMeters(SSF_Plants,
					displaySettings.value(AuGlobal::ShadowPlantDistanceKey(), 150).toInt());
		}
		QSurfaceFormat::setDefaultFormat(glformat);

		// Create an object from each library, so their constructors can call the appropriate Q_INIT_RESOURCE macros.
		// The objects for shared libraries must persist through the life of the program. Otherwise, they get thrashed loading and
		// unloading every time a resource is needed on Windows, which makes this program load very slowly.
		AuAtomRes auAtomRes;
		AuBodyPartsRes auBodyPartsRes;
		AuClientMailRes auClientMailRes;
		AuClientRes auClientRes;
		AuDesigner auDesigner;
		AuGL auGL;
		AuModelRes auModelRes;
		AuTexture auTexture;
		AuUtil auUtil;

		AuClientApp a(argc, argv);
		QStringList args = a.arguments();
		if(args.contains("-version") || args.contains("-v"))
		{
			// Display version information and then exit.
			cout << "AuSceneClient " << AuUtil::VersionFull().toLatin1().data() << '\n';
			exit(0);
		}

		AuWorldMemory::InstallCrashHandlers(g_Au.CacheApp() + "/soh.txt");

		// Create the main frame window.
		AuClientFrame cw;
		a.SetFrame(&cw);
		cw.showNormal();

		int oldKind = -1;
		if(args.contains("-spacecraft"))
			oldKind = 1;
		else if(args.contains("-building"))
			oldKind = 2;
		else if(args.contains("-designer"))
			oldKind = 0;
		if(oldKind >= 0)
			QMetaObject::invokeMethod(&cw, "LaunchDesignerFromCommandLine", Qt::QueuedConnection, Q_ARG(int, oldKind));

		// Start chuggin'.
		returnValue = a.exec();
	}

//#if !defined(QT_NO_DEBUG)
	//AuGlobal::MemoryInfo();
//#endif

	return returnValue;
}
