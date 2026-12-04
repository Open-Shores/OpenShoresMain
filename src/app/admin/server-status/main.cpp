//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: main.cpp,v 1.74 2022/03/04 16:39:15 build Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

//
#include "auutil.h"
#include "auplayeronlinestatus.h"
#include "dtloginserver.h"
#include "dtmailserver.h"
#include "dtmcpacket.h"
#include "dtsspacket.h"
#include <iostream>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QTextStream>

//-+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

void DoTest();
void PrintUsage();
void PrintVersion();
void PollLoginServer();
void PollMailServer();
void PollSceneServer(int dbLoadTime);
bool PollServerManager(int dbLoadTime, bool chatOnly = false);
bool ReportGalacticChat(const QList<AuTime>& posted, const QList<quint8>& galaxies, const QStringList& senders,
		const QStringList& msgs);
bool ReportPlayersOnline();

//-+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

int main(int argc, char** argv)
{
	bool didSomething = false;
	QCoreApplication a(argc, argv);
	QStringList args = a.arguments();

	if(args.contains("-c"))
		return PollServerManager(60, true) ? 0 : 1;
	if(args.contains("-p"))
		return ReportPlayersOnline() ? 0 : 1;

	// Extract my path from arg 0.
	QFileInfo fileInfo(args.first());
	QString dataPath = fileInfo.path();

	if(args.contains("-v"))
	{
		PrintVersion();
		didSomething = true;
	}

	if(args.contains("-l"))
	{
		PollLoginServer();
		didSomething = true;
	}

	if(args.contains("-m"))
	{
		PollMailServer();
		didSomething = true;
	}

	if(args.contains("-t"))
	{
		DoTest();
		didSomething = true;
	}

	if(args.contains("-s"))
	{
		PollSceneServer(60);
		didSomething = true;
	}
	else
	{
		// Look for a '-sNN' argument.
		for(QStringList::const_iterator ai = args.constBegin(); ai != args.constEnd(); ai++)
		{
			if((*ai).left(2) == "-s")
			{
				int dbLoadTime = QVariant((*ai).mid(2)).toInt();
				if(dbLoadTime > 1)
					PollSceneServer(dbLoadTime);
				else
					PollSceneServer(1);
				didSomething = true;
				break;
			}
		}
	}

	if(args.contains("-g"))
	{
		PollServerManager(60);
		didSomething = true;
	}
	else
	{
		// Look for a '-gNN' argument.
		for(QStringList::const_iterator ai = args.constBegin(); ai != args.constEnd(); ai++)
		{
			if((*ai).left(2) == "-g")
			{
				int dbLoadTime = QVariant((*ai).mid(2)).toInt();
				if(dbLoadTime > 1)
					PollServerManager(dbLoadTime);
				else
					PollServerManager(1);
				didSomething = true;
				break;
			}
		}
	}

	if(!didSomething)
		PrintUsage();
}

void PrintUsage()
{
	QTextStream out(stdout);
	out << "OpenShores Server Status\n";
	out << " Usage: AuServerStatus [-l] [-m] [-s] [-g] [-p] [-c] [-v] [-?]\n";
	out << "  -l      Poll login master server for status. \n";
	out << "  -m      Poll mail master server for status. \n";
	out << "  -s[nn]  Poll scene master server for status on scene channel. 'nn' is estimated database load time in minutes, default 60.\n";
	out << "  -g[nn]  Poll scene master server for status on manager channel. 'nn' is estimated database load time in minutes, default 60.\n";
	out << "  -c      Output recent public galactic chat as JSON.\n";
	out << "  -p      Output the online avatar list as JSON.\n";
	out << "  -v      Outputs the program version.\n";
	out << "  -?      Outputs this program usage information.\n";
}

void PrintVersion()
{
	QTextStream out(stdout);
	out << "OpenShores Server Status " << AuUtil::VersionFull() << '\n';
}

void PollLoginServer()
{
	// Values we will get from the server on successful status query.
	quint8 status = 255;
	QDateTime tmUp;
	quint8 workers = 0;

	QTcpSocket tcpSocket;
	tcpSocket.connectToHost(QStringLiteral("login-master"), AuUtil::LoginMasterPort());
	tcpSocket.waitForConnected(10000);
	if(tcpSocket.state() == QAbstractSocket::ConnectedState)
	{
		// The connection attempt succeeded.
		// Transmit the status query packet to the server and wait for a reply.
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << (quint8)DtLoginServer::P_StatusQuery;
		AuUtil::WritePacketSize(tcpSocket, ba.size());
		tcpSocket.write(ba);
		tcpSocket.waitForBytesWritten(10000);

		// The server will send back a reply, good or bad.
		quint32 packetSize = 0;
		int packetSizeBytesLeft = 0;
		tcpSocket.waitForReadyRead(10000);
		for(qint64 leftOver = -1; AuUtil::KeepReading(tcpSocket, leftOver); )
		{
			// Pull in any data that is waiting for us.
			while(tcpSocket.bytesAvailable())
			{
				if(!packetSize || packetSizeBytesLeft)
				{
					AuUtil::ReadPacketSize(tcpSocket, packetSize, packetSizeBytesLeft);
					if(packetSizeBytesLeft)
						break;					// We don't have all of the packet size bytes yet.
				}

				// Wait until all of the bytes arrive.
				if(tcpSocket.bytesAvailable() < packetSize)
					break;

				// It is now safe to read our data packet from the socket buffer.
				QByteArray ba = tcpSocket.read(packetSize);
				packetSize = 0;

				// Read the contents of the packet.
				QDataStream block(ba);
				block.setVersion(QDataStream::Qt_4_1);

				// The first byte is always the packet type.
				quint8 ptype;
				block >> ptype;
				switch(ptype)
				{
				case DtLoginServer::P_StatusQuery:
					block >> status;	// Actual response from server.
					block >> tmUp;
					block >> workers;
					break;

				default:
					status = 100;		// Invalid response from server.
					break;
				}

				// Close the socket.
				if(tcpSocket.state() == QAbstractSocket::ConnectedState)
					tcpSocket.disconnectFromHost();
			}

			if(tcpSocket.state() == QAbstractSocket::ConnectedState)
				tcpSocket.waitForDisconnected(100);
		}
	}
	else
		status = 101;		// Could not connect to server.

	// Output the server status.
	QTextStream out(stdout);
	out << "<b>Login Servers</b><br>";
	switch(status)
	{
	case 0:
		out << "Master Up " << tmUp.toLocalTime().toString("M/d/yyyy h:mm") << " <br>";
		if(workers == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Worker Servers</span>";
		else if(workers == 1)
			out << "1 Worker Server";
		else
			out << workers << " Worker Servers";
		break;
	case 100:	// Invalid response from server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Confused</span>";
		break;
	case 101:	// Could not connect to server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Down</span>";
		break;
	case 255:	// Connected but broken communication.
		out << "<span style=\"color: rgb(255, 0, 0);\">Not Up</span>";
		break;
	default:
		out << "<span style=\"color: rgb(255, 0, 0);\">Hacked</span>";
		break;
	}
}

void PollMailServer()
{
	// Values we will get from the server on successful status query.
	quint8 status = 255;
	QDateTime tmUp;
	quint8 workers = 0;

	QTcpSocket tcpSocket;
	tcpSocket.connectToHost(QStringLiteral("mail-master"), AuUtil::MailMasterPort());
	tcpSocket.waitForConnected(10000);
	if(tcpSocket.state() == QAbstractSocket::ConnectedState)
	{
		// The connection attempt succeeded.
		// Transmit the status query packet to the server and wait for a reply.
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << (quint8)DtMailServer::P_StatusQuery;
		AuUtil::WritePacketSize(tcpSocket, ba.size());
		tcpSocket.write(ba);
		tcpSocket.waitForBytesWritten(10000);

		// The server will send back a reply, good or bad.
		quint32 packetSize = 0;
		int packetSizeBytesLeft = 0;
		tcpSocket.waitForReadyRead(10000);
		for(qint64 leftOver = -1; AuUtil::KeepReading(tcpSocket, leftOver); )
		{
			// Pull in any data that is waiting for us.
			while(tcpSocket.bytesAvailable())
			{
				if(!packetSize || packetSizeBytesLeft)
				{
					AuUtil::ReadPacketSize(tcpSocket, packetSize, packetSizeBytesLeft);
					if(packetSizeBytesLeft)
						break;					// We don't have all of the packet size bytes yet.
				}

				// Wait until all of the bytes arrive.
				if(tcpSocket.bytesAvailable() < packetSize)
					break;

				// It is now safe to read our data packet from the socket buffer.
				QByteArray ba = tcpSocket.read(packetSize);
				packetSize = 0;

				// Read the contents of the packet.
				QDataStream block(ba);
				block.setVersion(QDataStream::Qt_4_1);

				// The first byte is always the packet type.
				quint8 ptype;
				block >> ptype;
				switch(ptype)
				{
				case DtMailServer::P_StatusQuery:
					block >> status;	// Actual response from server.
					block >> tmUp;
					block >> workers;
					break;

				default:
					status = 100;		// Invalid response from server.
					qWarning("PollMailStatus received unexpected packet type %d reply", ptype);
					break;
				}

				// Close the socket.
				if(tcpSocket.state() == QAbstractSocket::ConnectedState)
					tcpSocket.disconnectFromHost();
			}

			if(tcpSocket.state() == QAbstractSocket::ConnectedState)
				tcpSocket.waitForDisconnected(100);
		}
	}
	else
		status = 101;		// Could not connect to server.

	// Output the server status.
	QTextStream out(stdout);
	out << "<b>Mail Servers</b><br>";
	switch(status)
	{
	case 0:
		out << "Master Up " << tmUp.toLocalTime().toString("M/d/yyyy h:mm") << " <br>";
		if(workers == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Worker Servers</span>";
		else if(workers == 1)
			out << "1 Worker Server";
		else
			out << workers << " Worker Servers";
		break;
	case 100:	// Invalid response from server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Confused</span>";
		break;
	case 101:	// Could not connect to server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Down</span>";
		break;
	case 255:	// Connected but broken communication.
		out << "<span style=\"color: rgb(255, 0, 0);\">Not Up</span>";
		break;
	default:
		out << "<span style=\"color: rgb(255, 0, 0);\">Hacked</span>";
		break;
	}
}

void PollSceneServer(int dbLoadTime)
{
	// Values we will get from the server on successful status query.
	quint8 status = 255;
	QDateTime tmUp;
	quint16 managers = 0;
	quint16 workers = 0;
	quint16 workerCores = 0;
	quint32 players = 0;
	QList<AuTime> posted;
	QList<quint8> galaxies;
	QStringList senders;
	QStringList msgs;

	QTcpSocket tcpSocket;
	tcpSocket.connectToHost(QStringLiteral("scene-master"), AuUtil::SceneMasterPort());
	tcpSocket.waitForConnected(10000);
	if(tcpSocket.state() == QAbstractSocket::ConnectedState)
	{
		// The connection attempt succeeded.
		// Transmit the status query packet to the server and wait for a reply.
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << (quint8)DtSceneServerPacket::PZ_StatusQuery;
		AuUtil::WritePacketSize(tcpSocket, ba.size());
		tcpSocket.write(ba);
		tcpSocket.waitForBytesWritten(10000);

		// The server will send back a reply, good or bad.
		quint32 packetSize = 0;
		int packetSizeBytesLeft = 0;
		tcpSocket.waitForReadyRead(10000);
		for(qint64 leftOver = -1; AuUtil::KeepReading(tcpSocket, leftOver); )
		{
			// Pull in any data that is waiting for us.
			while(tcpSocket.bytesAvailable())
			{
				if(!packetSize || packetSizeBytesLeft)
				{
					AuUtil::ReadPacketSize(tcpSocket, packetSize, packetSizeBytesLeft);
					if(packetSizeBytesLeft)
						break;					// We don't have all of the packet size bytes yet.
				}

				// Wait until all of the bytes arrive.
				if(tcpSocket.bytesAvailable() < packetSize)
					break;

				// It is now safe to read our data packet from the socket buffer.
				QByteArray ba = tcpSocket.read(packetSize);
				packetSize = 0;

				// Read the contents of the packet.
				QDataStream block(ba);
				block.setVersion(QDataStream::Qt_4_1);

				// The first byte is always the packet type.
				quint8 ptype;
				block >> ptype;
				switch(ptype)
				{
				case DtSceneServerPacket::PZ_StatusQuery:
					block >> status;	// Actual response from server.
					block >> tmUp;
					block >> managers;
					block >> workers;
					block >> players;
					block >> workerCores;
					block >> posted;
					block >> galaxies;
					block >> senders;
					block >> msgs;
					break;

				default:
					status = 100;		// Invalid response from server.
					qWarning("PollSceneServer received unexpected packet type %d reply", ptype);
					break;
				}

				// Close the socket.
				if(tcpSocket.state() == QAbstractSocket::ConnectedState)
					tcpSocket.disconnectFromHost();
			}

			if(tcpSocket.state() == QAbstractSocket::ConnectedState)
				tcpSocket.waitForDisconnected(100);
		}
	}
	else
		status = 101;		// Could not connect to server.

	// Output the server status.
	QTextStream out(stdout);
	out << "<b>Scene Servers</b><br>";
	switch(status)
	{
	case 0:
		// During the dbLoadTime, show orange text and an "estimated" ready time.
		if(tmUp.toLocalTime().secsTo(QDateTime::currentDateTime())/60 < dbLoadTime)
			out << "<span style=\"color: rgb(255, 128, 0);\">Master Est. Ready At " <<
				(tmUp.addSecs(dbLoadTime*60)).toLocalTime().toString("M/d/yyyy h:mm") << " </span><br>";
		else
			out << "Master Up " << tmUp.toLocalTime().toString("M/d/yyyy h:mm") << " <br>";
		if(managers == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Manager Servers</span>";
		else if(managers == 1)
			out << "1 Manager Server";
		else
			out << managers << " Manager Servers";
		out << "<br>";

		if(workers == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Worker Servers</span>";
		else if(workers == 1)
			out << "1 Worker Server";
		else
			out << workers << " Worker Servers";
		out << "<br>";

		if(workerCores == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Atom Managers</span>";
		else if(workerCores == 1)
			out << "1 Atom Manager";
		else
			out << workerCores << " Atom Managers";
		out << "<br>";

		if(players == 0)
			out << "<a class=\"aon\" style=\"color: rgb(112, 127, 255);\" href=\"/playerson.php\">No Avatars Online</a>";
		else if(players == 1)
			out << "<a class=\"aon\" style=\"color: rgb(112, 127, 255);\" href=\"/playerson.php\">1 Avatar Online</a>";
		else
			out << QString("<a class=\"aon\" style=\"color: rgb(112, 127, 255);\" href=\"/playerson.php\">%1 Avatars Online</a>").arg(players);
		break;
	case 100:	// Invalid response from server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Confused</span>";
		break;
	case 101:	// Could not connect to server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Down</span>";
		break;
	case 255:	// Connected but broken communication.
		out << "<span style=\"color: rgb(255, 0, 0);\">Not Up</span>";
		break;
	default:
		out << "<span style=\"color: rgb(255, 0, 0);\">Hacked</span>";
		break;
	}

}

bool PollServerManager(int dbLoadTime, bool chatOnly)
{
	bool received = false;
	// Values we will get from the server on successful status query.
	quint8 status = 255;
	QDateTime tmUp;
	quint16 managers = 0;
	quint16 workers = 0;
	quint16 workerCores = 0;
	quint32 players = 0;
	QList<AuTime> posted;
	QList<quint8> galaxies;
	QStringList senders;
	QStringList msgs;

	QTcpSocket tcpSocket;
	tcpSocket.connectToHost(QStringLiteral("scene-master"), 16762);
	tcpSocket.waitForConnected(10000);
	if(tcpSocket.state() == QAbstractSocket::ConnectedState)
	{
		// The connection attempt succeeded.
		// Transmit the connect packet.
		{
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			out << (quint8)DtMgrChannelPacket::P_Connect;
			out << AuId::Haxus();
			AuUtil::WritePacketSize(tcpSocket, ba.size());
			tcpSocket.write(ba);
			tcpSocket.waitForBytesWritten(10000);
		}

		// Transmit the status query packet to the server and wait for a reply.
		{
			QByteArray ba;
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_4_1);
			out << (quint8)DtMgrChannelPacket::P_StatusQuery;
			AuUtil::WritePacketSize(tcpSocket, ba.size());
			tcpSocket.write(ba);
			tcpSocket.waitForBytesWritten(10000);
		}

		// The server will send back a reply to the status query, good or bad.
		quint32 packetSize = 0;
		int packetSizeBytesLeft = 0;
		tcpSocket.waitForReadyRead(10000);
		for(qint64 leftOver = -1; AuUtil::KeepReading(tcpSocket, leftOver); )
		{
			// Pull in any data that is waiting for us.
			while(tcpSocket.bytesAvailable())
			{
				if(!packetSize || packetSizeBytesLeft)
				{
					AuUtil::ReadPacketSize(tcpSocket, packetSize, packetSizeBytesLeft);
					if(packetSizeBytesLeft)
						break;					// We don't have all of the packet size bytes yet.
				}

				// Wait until all of the bytes arrive.
				if(tcpSocket.bytesAvailable() < packetSize)
					break;

				// It is now safe to read our data packet from the socket buffer.
				QByteArray ba = tcpSocket.read(packetSize);
				packetSize = 0;

				// Read the contents of the packet.
				QDataStream block(ba);
				block.setVersion(QDataStream::Qt_4_1);

				// The first byte is always the packet type.
				quint8 ptype;
				block >> ptype;
				switch(ptype)
				{
				case DtMgrChannelPacket::P_StatusQuery:
					block >> status;	// Actual response from server is DtDb::DBSTATUS enum.
					block >> tmUp;
					block >> managers;
					block >> workers;
					block >> players;
					block >> workerCores;
					block >> posted;
					block >> galaxies;
					block >> senders;
					block >> msgs;
					received = block.status() == QDataStream::Ok;
					break;

				default:
					status = 100;		// Invalid response from server.
					qWarning("PollSceneServer received unexpected packet type %d reply", ptype);
					break;
				}

				// Close the socket.
				if(tcpSocket.state() == QAbstractSocket::ConnectedState)
					tcpSocket.disconnectFromHost();
			}

			if(tcpSocket.state() == QAbstractSocket::ConnectedState)
				tcpSocket.waitForDisconnected(100);
		}
	}
	else
		status = 101;		// Could not connect to server.

	if(chatOnly)
	{
		if(!received)
		{
			qWarning("Galactic chat query failed or returned an invalid response.");
			return false;
		}
		return ReportGalacticChat(posted, galaxies, senders, msgs);
	}

	// Output the server status.
	QTextStream out(stdout);
	out << "<b>Scene Servers</b><br>";
	switch(status)
	{
	case 0:	// NotLoaded,		// Database has not been loaded yet.
		// During the dbLoadTime, show orange text and an "estimated" ready time.
		out << "<span style=\"color: rgb(255, 128, 0);\">Master Loading Universe Database<br>"
			"Load Started " << tmUp.toLocalTime().toString("M/d/yyyy h:mm") << " <br>"
			"Estimated Ready For Players At " << (tmUp.addSecs(dbLoadTime*60)).toLocalTime().toString("M/d/yyyy h:mm") << " "
			"</span>";

		// Other status may be known.
		if(managers)
		{
			out << "<br>";
			if(managers == 1)
				out << "1 Manager Server";
			else
				out << managers << " Manager Servers";

			if(workers)
			{
				out << "<br>";
				if(workers == 1)
					out << "1 Worker Server";
				else
					out << workers << " Worker Servers";

				if(workerCores)
				{
					out << "<br>";
					if(workerCores == 1)
						out << "1 Atom Manager";
					else
						out << workerCores << " Atom Managers";
				}
			}
		}
		break;

	case 1:	// Loaded,			// Database loaded ok.
	case 2:	// Storing,		// Database loaded ok and is currently storing.
		// Master server is up and ready. Manager could still be loading.
		out << "Master Up " << tmUp.toLocalTime().toString("M/d/yyyy h:mm") << " <br>";

		if(managers == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Manager Servers</span>";
		else if(managers == 1)
			out << "1 Manager Server";
		else
			out << managers << " Manager Servers";
		out << "<br>";

		if(workers == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Worker Servers</span>";
		else if(workers == 1)
			out << "1 Worker Server";
		else
			out << workers << " Worker Servers";
		out << "<br>";

		if(workerCores == 0)
			out << "<span style=\"color: rgb(255, 0, 0);\">No Atom Managers</span>";
		else if(workerCores == 1)
			out << "1 Atom Manager";
		else
			out << workerCores << " Atom Managers";
		out << "<br>";

		if(players == 0)
			out << "<a class=\"aon\" style=\"color: rgb(112, 127, 255);\" href=\"/playerson.php\">No Avatars Online</a>";
		else if(players == 1)
			out << "<a class=\"aon\" style=\"color: rgb(112, 127, 255);\" href=\"/playerson.php\">1 Avatar Online</a>";
		else
			out << QString("<a class=\"aon\" style=\"color: rgb(112, 127, 255);\" href=\"/playerson.php\">%1 Avatars Online</a>").arg(players);
		break;

	case 3:	// OpenError,		// Database did not open ok.
		out << "<span style=\"color: rgb(255, 0, 0);\">Database Open Failed</span>";
		break;

	case 4:	// DriverError,	// Database driver did not init ok.
		out << "<span style=\"color: rgb(255, 0, 0);\">SQL Driver Failed</span>";
		break;

	case 100:	// Invalid response from server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Confused</span>";
		break;
	case 101:	// Could not connect to server.
		out << "<span style=\"color: rgb(255, 0, 0);\">Down</span>";
		break;
	case 255:	// Connected but broken communication.
		out << "<span style=\"color: rgb(255, 0, 0);\">Not Up</span>";
		break;
	default:
		out << "<span style=\"color: rgb(255, 0, 0);\">Hacked</span>";
		break;
	}

	return received;
}

bool ReportPlayersOnline()
{
	// Values we will get from the server on successful players query.
	AuPlayerOnlineStatusVector playersList;
	bool received = false;

	QTcpSocket tcpSocket;
	tcpSocket.connectToHost(QStringLiteral("scene-master"), AuUtil::SceneMasterPort());
	tcpSocket.waitForConnected(10000);
	if(tcpSocket.state() == QAbstractSocket::ConnectedState)
	{
		// The connection attempt succeeded.
		// Transmit the players query packet to the server and wait for a reply.
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << (quint8)DtSceneServerPacket::PZ_PlayersQuery;
		out << (quint32)1;			// player id
		out << (quint32)7316411;	// a valid confirmation number (cobbed from a log file)
		AuUtil::WritePacketSize(tcpSocket, ba.size());
		tcpSocket.write(ba);
		tcpSocket.waitForBytesWritten(10000);

		// The server will send back a reply, good or bad.
		quint32 packetSize = 0;
		int packetSizeBytesLeft = 0;
		tcpSocket.waitForReadyRead(10000);
		for(qint64 leftOver = -1; AuUtil::KeepReading(tcpSocket, leftOver); )
		{
			// Pull in any data that is waiting for us.
			while(tcpSocket.bytesAvailable())
			{
				if(!packetSize || packetSizeBytesLeft)
				{
					AuUtil::ReadPacketSize(tcpSocket, packetSize, packetSizeBytesLeft);
					if(packetSizeBytesLeft)
						break;					// We don't have all of the packet size bytes yet.
				}

				// Wait until all of the bytes arrive.
				if(tcpSocket.bytesAvailable() < packetSize)
					break;

				// It is now safe to read our data packet from the socket buffer.
				QByteArray ba = tcpSocket.read(packetSize);
				packetSize = 0;

				// Read the contents of the packet.
				QDataStream block(ba);
				block.setVersion(QDataStream::Qt_4_1);

				// The first byte is always the packet type.
				quint8 ptype;
				block >> ptype;
				switch(ptype)
				{
				case DtSceneServerPacket::PZ_PlayersQuery:
					playersList << block;
					received = block.status() == QDataStream::Ok;
					break;

				default:
					qWarning("ReportPlayersOnline received unexpected packet type %d reply", ptype);
					break;
				}

				// Close the socket.
				if(tcpSocket.state() == QAbstractSocket::ConnectedState)
					tcpSocket.disconnectFromHost();
			}

			if(tcpSocket.state() == QAbstractSocket::ConnectedState)
				tcpSocket.waitForDisconnected(100);
		}
	}

	if(!received)
	{
		qWarning("Online avatar query failed or returned an invalid response.");
		return false;
	}

	QMultiMap<QString, AuPlayerOnlineStatus> playersOn;
	QSet<AuId> playersListed;
	for(AuPlayerOnlineStatusVector::const_iterator pli = playersList.constBegin(); pli != playersList.constEnd(); pli++)
	{
		if((*pli).m_Id.IsNull() || playersListed.contains((*pli).m_Id))
			continue;
		playersListed.insert((*pli).m_Id);
		if((*pli).IsIncognito() && (*pli).m_Id == AuId::Haxus())
			continue;
		playersOn.insert((*pli).m_Name.toUpper(), *pli);
	}

	QJsonArray avatars;
	for(QMultiMap<QString, AuPlayerOnlineStatus>::const_iterator poi = playersOn.constBegin(); poi != playersOn.constEnd(); poi++)
	{
		QJsonObject avatar;
		avatar.insert("name", (*poi).m_Name);
		avatar.insert("afk", (*poi).IsAFK());
		avatars.append(avatar);
	}
	QTextStream output(stdout);
	output.setCodec("UTF-8");
	output << QString::fromUtf8(QJsonDocument(avatars).toJson(QJsonDocument::Compact)) << '\n';
	return true;
}

void DoTest()
{
	QList<AuTime> posted;
	QList<quint8> galaxies;
	QStringList senders;
	QStringList msgs;

	posted << AuTime::Now();
	galaxies << VeilOfTargoss;
	senders << "Haxus";
	msgs << "Is there anybody out there?";

	posted << AuTime::Now();
	galaxies << FallenLegionsOfMuturon;
	senders << "Targoss";
	msgs << "No";

	ReportGalacticChat(posted, galaxies, senders, msgs);
}

bool ReportGalacticChat(const QList<AuTime>& posted, const QList<quint8>& galaxies, const QStringList& senders,
		const QStringList& msgs)
{
	if(posted.size() != galaxies.size() || posted.size() != senders.size() || posted.size() != msgs.size())
	{
		qWarning("Galactic chat response contains mismatched message lists.");
		return false;
	}
	QJsonArray messages;
	for(int i = 0; i < posted.size(); ++i)
	{
		QDateTime timestamp = posted.at(i).UTC().toUTC();
		if(!timestamp.isValid())
		{
			qWarning("Galactic chat response contains an invalid timestamp.");
			return false;
		}
		bool broadcast = galaxies.at(i) >= GALAXY_Count;
		QJsonObject message;
		message.insert("posted", timestamp.toString(Qt::ISODate));
		message.insert("galaxy", broadcast ? QString("System broadcast") : GalaxyName(GALAXY(galaxies.at(i))));
		message.insert("broadcast", broadcast);
		message.insert("sender", senders.at(i));
		message.insert("text", msgs.at(i));
		messages.append(message);
	}
	QTextStream output(stdout);
	output.setCodec("UTF-8");
	output << QString::fromUtf8(QJsonDocument(messages).toJson(QJsonDocument::Compact)) << '\n';
	return true;
}
