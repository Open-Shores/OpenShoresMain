//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: main.cpp,v 1.9 2022/04/15 22:49:51 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

//
#include "auapp.h"
#include "auatomres.h"
#include "aubodypartsres.h"
#include "auclientres.h"
#include "auclientmailres.h"
#include "auframe.h"
#include "auglsl.h"
#include "aumodelres.h"
#include "autexture.h"
#include "auutil.h"
#include <iostream>
#include <QDir>
#include <QTimer>
#include "auview.h"
#include "dhdna.h"
#include <QMessageBox>
#include <signal.h>

void SignalHandler(int value)
{
	auApp->HandleSignal(value);
}

int main(int argc, char** argv)
{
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

#if defined(QT_NO_DEBUG)
		QStringList libPaths;
#else
		// In debug mode, we need the default library paths.
		QStringList libPaths = QCoreApplication::libraryPaths();
#endif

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
		/*
		qDebug() << "Library Paths";
		for(QStringList::const_iterator pi = libPaths.cbegin(); pi != libPaths.cend(); pi++)
			qDebug() << *pi;
		*/

		QCoreApplication::setLibraryPaths(libPaths);

		// Must set default OpenGL version before app constructor, particularly for Mac.
		QSurfaceFormat glformat;
		glformat.setProfile(QSurfaceFormat::CoreProfile);
		glformat.setVersion(GLMajorVersion, GLMinorVersion);
		QSurfaceFormat::setDefaultFormat(glformat);

		// Create an object from each library, so their constructors can call the appropriate Q_INIT_RESOURCE macros.
		// The objects for shared libraries must persist through the life of the program. Otherwise, they get thrashed loading and
		// unloading every time a resource is needed on Windows, which makes this program load very slowly.
		AuAtomRes auAtomRes;
		AuBodyPartsRes auBodyPartsRes;
		AuClientRes auClientRes;
		AuClientMailRes auClientMailRes;
		AuGL auGL;
		AuModelRes auModelRes;
		AuTexture auTexture;
		AuUtil auUtil;

		AuApp a(argc, argv);

		AuView::s_RigPreviewMode = QCoreApplication::arguments().contains("--vtrig");

		// Create the main frame window.
		AuFrame cw;
		a.SetFrame(&cw);
		cw.showNormal();

		QStringList args = QCoreApplication::arguments();
		int vtrig = args.indexOf("--vtrig");
		if(vtrig >= 0 && vtrig + 2 < args.size())
		{
			QString outDir = args[vtrig + 1];
			QStringList jobs = args[vtrig + 2].split(',', QString::SkipEmptyParts);
			AuView* view = cw.findChild<AuView*>();
			QTimer::singleShot(1000, [view, outDir, jobs]()
			{
				int failed = 0;
				if(view)
				{
					DhDNA dna;
					dna.InitVekTarDrone();
					view->ViewBody(1, false, dna);
					QDir().mkpath(outDir);
					for(QStringList::const_iterator ji = jobs.cbegin(); ji != jobs.cend(); ji++)
					{
						QStringList p = (*ji).split(':');
						if(p.size() != 3)
						{
							failed++;
							continue;
						}
						QString file = QString("%1/%2_%3_%4.png").arg(outDir, p[0], p[1], p[2]);
						if(!view->RigPreview(p[0], p[1].toFloat(), p[2].toFloat(), file))
							failed++;
					}
				}
				else
					failed = jobs.size();
				QCoreApplication::exit(failed);
			});
		}

		// Start chuggin'.
		returnValue = a.exec();
	}

	return returnValue;
}
