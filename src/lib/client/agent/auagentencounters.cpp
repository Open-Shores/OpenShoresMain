//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: auagentencounters.cpp,v 1.17 2022/02/19 18:03:44 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include "auagentencounters.h"
//
#include "auapp.h"
#include "auclientglobal.h"
#include "aucommpacket.h"
#include "auglobal.h"
#include "daperson.h"
#include "daworldll.h"
#include "dgdata.h"
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

AuAgentEncounters::AuAgentEncounters(QWidget* parent) : QWidget(parent)
{
	const DgData& gd = g_Au.LockDataForRead();
	bool isProgrammer = gd.ClientPlayerIsProgrammer();
	g_Au.UnlockData();

	QLabel* animalLabel = new QLabel("Creatures");

	QLabel* pirateLabel = 0;
	QPushButton* pbpirate = 0;
	QPushButton* pbogarbase = 0;
	QPushButton* pbtestdriver = 0;
	QPushButton* pbtestcome = 0;

	QPushButton* pbanimalenc = 0;
	QPushButton* pbaerialenc = 0;
	QPushButton* pbindigenous = 0;
	QPushButton* pbindmovem = 0;
	QPushButton* pbmonsterenc = 0;
	QPushButton* pbasteroid = 0;
	QLabel* lbvektar = 0;
	QPushButton* pbvektarprobe = 0;
	QPushButton* pbvektarswarm = 0;
	QPushButton* pbvektarzone = 0;
	QPushButton* pbvektardrone = 0;
	QPushButton* pbshroudhere = 0;
	QPushButton* pbshroudlevel = 0;
	QPushButton* pbshroudtick = 0;
	QPushButton* pbshroudnode = 0;
	if(isProgrammer)
	{
		pbanimalenc = new QPushButton("Animal Encounter");
		connect(pbanimalenc, SIGNAL(clicked()), SLOT(AnimalEncounter()));
		pbanimalenc->setToolTip(QString("<html><b>Animal Encounter</b><br>"
					"Triggers an animal encounter in your current terrain. "
					"Terrain must be habitable. Animal population limits are ignored.</html>"));

		pbaerialenc = new QPushButton("Aerial Animal Encounter");
		connect(pbaerialenc, SIGNAL(clicked()), SLOT(AerialEncounter()));
		pbaerialenc->setToolTip(QString("<html><b>Aerial Animal Encounter</b><br>"
					"Triggers an animal encounter in your current terrain with an aerial creature. "
					"Terrain must be habitable. Animal population limits are ignored.</html>"));

		if(!auApp->IsSingleUserDesignerMode())
		{
			pbmonsterenc = new QPushButton("Monster Encounter");
			connect(pbmonsterenc, SIGNAL(clicked()), SLOT(MonsterEncounter()));
			pbmonsterenc->setToolTip(QString("<html><b>Monster Encounter</b><br>"
						"Triggers a monster encounter in your current spacecraft."
						"</html>"));

			pbindigenous = new QPushButton("Indigenous Encounter");
			connect(pbindigenous, SIGNAL(clicked()), SLOT(IndigenousEncounter()));
			pbindigenous->setToolTip(QString("<html><b>Indigenous Encounter</b><br>"
						"Triggers an indigenous encounter in your current terrain. "
						"Terrain must be habitable. "
						"Existing village may be too far away.</html>"));

			pbindmovem = new QPushButton("Indigenous Encounter Force Move Village");
			connect(pbindmovem, SIGNAL(clicked()), SLOT(IndigenousEncounterForceMove()));
			pbindmovem->setToolTip(QString("<html><b>Indigenous Encounter Force Move Village</b><br>"
						"Triggers an indigenous encounter in your current terrain. "
						"Terrain must be habitable. "
						"Existing village will be moved if it is too far away.</html>"));

			pirateLabel = new QLabel("Pirates");

			pbpirate = new QPushButton("Pirate");
			connect(pbpirate, SIGNAL(clicked()), SLOT(PirateShip()));
			pbpirate->setToolTip(QString("<html>Triggers a pirate encounter. "
						"Result is reported as a thought message."
						"</html>"));

			lbvektar = new QLabel("Vek'Tar");

			pbvektarprobe = new QPushButton("Vek'Tar Probe");
			connect(pbvektarprobe, SIGNAL(clicked()), SLOT(VekTarProbe()));
			pbvektarprobe->setToolTip(QString("<html>Spawns a Vek'Tar Probe near your spacecraft, anywhere in the Shores of Hazeron. Result is reported as a thought message.</html>"));

			pbvektarswarm = new QPushButton("Vek'Tar Swarm");
			connect(pbvektarswarm, SIGNAL(clicked()), SLOT(VekTarSwarm()));
			pbvektarswarm->setToolTip(QString("<html>Spawns a Vek'Tar Swarm that attacks your spacecraft, anywhere in the "
						"Shores of Hazeron.</html>"));

			pbvektarzone = new QPushButton("Vek'Tar Zone Here");
			connect(pbvektarzone, SIGNAL(clicked()), SLOT(VekTarZone()));
			pbvektarzone->setToolTip(QString("<html>Reports the Vek'Tar zone of your sector and its encounter chance."
						"</html>"));

			pbvektardrone = new QPushButton("Spawn Vek'Tar Drone");
			connect(pbvektardrone, SIGNAL(clicked()), SLOT(VekTarDrone()));
			pbvektardrone->setToolTip(QString("<html>Spawns one Vek'Tar Drone on the ground in front of you. Result is reported as a thought message.</html>"));

			pbshroudhere = new QPushButton("Shroud Here");
			connect(pbshroudhere, SIGNAL(clicked()), SLOT(ShroudHere()));

			pbshroudlevel = new QPushButton("Set Shroud Level");
			connect(pbshroudlevel, SIGNAL(clicked()), SLOT(ShroudSetLevel()));

			pbshroudtick = new QPushButton("Shroud Tick Now");
			connect(pbshroudtick, SIGNAL(clicked()), SLOT(ShroudTickNow()));

			pbshroudnode = new QPushButton("Shroud Node Killed Here");
			connect(pbshroudnode, SIGNAL(clicked()), SLOT(ShroudNodeKilled()));

			pbogarbase = new QPushButton("Ogar Pirate Base Here");
			connect(pbogarbase, SIGNAL(clicked()), SLOT(OgarBase()));

			pbtestdriver = new QPushButton("Test Driver Here");
			connect(pbtestdriver, SIGNAL(clicked()), SLOT(TestDriver()));
			pbtestdriver->setToolTip(QString("<html>Spawns a vehicle with an NPC driver in front of you, for testing NPC driving.</html>"));

			pbtestcome = new QPushButton("Test Driver Come Here");
			connect(pbtestcome, SIGNAL(clicked()), SLOT(TestDriverCome()));
			pbtestcome->setToolTip(QString("<html>Every test driver on this planet drives to where you stand now, "
						"at up to 60 km/h.</html>"));
			pbogarbase->setToolTip(QString("<html>Builds an Ogar pirate base next to you, with buildings, roads, walls, "
						"flood lights, staffed posts and supplies. Only on a world with no buildings, base or claim."
						"</html>"));
		}

		pbasteroid = new QPushButton("Asteroid...");
		connect(pbasteroid, SIGNAL(clicked()), SLOT(Asteroid()));
		pbasteroid->setToolTip(QString("<html>Triggers a world killer asteroid targetted at your current world. "
					"</html>"));
	}

	QPushButton* pbkilldom = new QPushButton("Kill Domestic Animals...");
	pbkilldom->setToolTip("<html>Kills all domestic animals in your scene.</html>");
	connect(pbkilldom, SIGNAL(clicked()), SLOT(KillDomesticAnimals()));

	QPushButton* pbkillwild = new QPushButton("Kill Wild Animals...");
	pbkillwild->setToolTip("<html>Kills all wild animals in your scene.</html>");
	connect(pbkillwild, SIGNAL(clicked()), SLOT(KillWildAnimals()));

	QGridLayout* lay = new QGridLayout;
	int row=0;

	if(pirateLabel && pbpirate)
	{
		lay->addWidget(pirateLabel, row,0, 1,3);
		row++;

		lay->addWidget(pbpirate, row,1, 1,2);
		row++;

		if(pbogarbase)
		{
			lay->addWidget(pbogarbase, row,1, 1,2);
			row++;
		}
		if(lbvektar)
		{
			lay->addWidget(lbvektar, row,0, 1,3);
			row++;
			lay->addWidget(pbvektarprobe, row,1, 1,2);
			row++;
			lay->addWidget(pbvektarswarm, row,1, 1,2);
			row++;
			lay->addWidget(pbvektarzone, row,1, 1,2);
			row++;
			lay->addWidget(pbvektardrone, row,1, 1,2);
			row++;
			lay->addWidget(pbshroudhere, row,1, 1,2);
			row++;
			lay->addWidget(pbshroudlevel, row,1, 1,2);
			row++;
			lay->addWidget(pbshroudtick, row,1, 1,2);
			row++;
			lay->addWidget(pbshroudnode, row,1, 1,2);
			row++;
		}
		if(pbtestdriver && pbtestcome)
		{
			lay->addWidget(pbtestdriver, row,1, 1,2);
			row++;
			lay->addWidget(pbtestcome, row,1, 1,2);
			row++;
		}
	}

	lay->addWidget(animalLabel, row,0, 1,3);
	row++;

	if(pbanimalenc || pbaerialenc || pbmonsterenc || pbindigenous || pbindmovem)
	{
		if(pbanimalenc)
		{
			lay->addWidget(pbanimalenc, row,1, 1,2);
			row++;
		}
		if(pbaerialenc)
		{
			lay->addWidget(pbaerialenc, row,1, 1,2);
			row++;
		}
		if(pbmonsterenc)
		{
			lay->addWidget(pbmonsterenc, row,1, 1,2);
			row++;
		}
		if(pbindigenous)
		{
			lay->addWidget(pbindigenous, row,1, 1,2);
			row++;
		}
		if(pbindmovem)
		{
			lay->addWidget(pbindmovem, row,1, 1,2);
			row++;
		}
	}

	lay->addWidget(pbkilldom, row,1, 1,2);
	row++;
	lay->addWidget(pbkillwild, row,1, 1,2);
	row++;

	if(pbasteroid)
	{
		lay->addWidget(pbasteroid, row,1, 1,2);
		row++;
	}

	lay->setRowStretch(row,1);
	row++;

	lay->setMargin(2);
	lay->setSpacing(2);
	setLayout(lay);
}

AuAgentEncounters::~AuAgentEncounters()
{
}

void AuAgentEncounters::KillDomesticAnimals()
{
	int button = QMessageBox::question(this, g_Au.ApplicationName(),
		tr("<html>All domestic animals in your scene will be killed.<br><br>"
			"<b>Are you sure you want to do this?<b></html>"),
		QMessageBox::Ok, QMessageBox::Cancel);
	if(button == QMessageBox::Ok)
		auApp->AgentKillDomesticAnimals();
}

void AuAgentEncounters::KillWildAnimals()
{
	int button = QMessageBox::question(this, g_Au.ApplicationName(),
		tr("<html>All wild animals in your scene will be killed.<br><br>"
			"<b>Are you sure you want to do this?<b></html>"),
		QMessageBox::Ok, QMessageBox::Cancel);
	if(button == QMessageBox::Ok)
		auApp->AgentKillWildAnimals();
}

void AuAgentEncounters::AerialEncounter()
{
	auApp->AgentAerialEncounter();
}

void AuAgentEncounters::AnimalEncounter()
{
	auApp->AgentAnimalEncounter();
}

void AuAgentEncounters::MonsterEncounter()
{
	auApp->AgentMonsterEncounter();
}

void AuAgentEncounters::IndigenousEncounter()
{
	auApp->AgentIndigenousEncounter();
}

void AuAgentEncounters::IndigenousEncounterForceMove()
{
	int button = QMessageBox::question(this, g_Au.ApplicationName(),
		tr("<html>An indigenous encounter will be forced.<p>"
			"<b>Do you want your reputation reset also?<b></html>"),
		QMessageBox::Yes, QMessageBox::No, QMessageBox::Cancel);

	if(button == QMessageBox::Yes)
		auApp->AgentIndigenousEncounterForceMoveResetReputation();
	else if(button == QMessageBox::No)
		auApp->AgentIndigenousEncounterForceMove();
	else
		return;
}

void AuAgentEncounters::PirateShip()
{
	auApp->AgentEncounterPirateShip();
}

void AuAgentEncounters::OgarBase()
{
	auApp->AgentEncounterOgarBase();
}

void AuAgentEncounters::TestDriver()
{
	QStringList vehicles;
	vehicles << "SUV" << "Dirt Bike" << "APC" << "Farm Machinery" << "Commercial Ship" << "Helicopter";
	bool ok = false;
	QString pick = QInputDialog::getItem(this, tr("Test Driver Here"), tr("Vehicle:"), vehicles, 0, false, &ok);
	if(!ok)
		return;
	auApp->AgentEncounterTestDriver(14, (quint32)MAX(vehicles.indexOf(pick), 0));
}

void AuAgentEncounters::TestDriverCome()
{
	auApp->AgentEncounterTestDriver(15);
}

void AuAgentEncounters::VekTarProbe()
{
	auApp->AgentEncounterTestDriver(20, 0);
}

void AuAgentEncounters::VekTarSwarm()
{
	QStringList choices;
	choices << "Swarm Here" << "Buzzer" << "Mote" << "Lancer" << "Gunship" << "Carrier" << "Battleship" << "Dreadnought"
		<< "Zone Mix Here" << "Deep Core Mix" << "Inner Core Mix" << "Band Mix" << "Outer Mix" << "Rim Mix";
	bool ok = false;
	QString pick = QInputDialog::getItem(this, tr("Vek'Tar Swarm"), tr("Encounter:"), choices, 0, false, &ok);
	if(!ok)
		return;
	int choice = choices.indexOf(pick);
	auApp->AgentEncounterTestDriver(21, choice < 0 ? 0 : (quint32)choice);
}

void AuAgentEncounters::VekTarZone()
{
	auApp->AgentEncounterTestDriver(22, 0);
}

void AuAgentEncounters::VekTarDrone()
{
	auApp->AgentEncounterTestDriver(23, 0);
}

void AuAgentEncounters::ShroudHere()
{
	auApp->AgentEncounterTestDriver(24, 0);
}

void AuAgentEncounters::ShroudSetLevel()
{
	QStringList choices;
	choices << "0" << "1" << "2" << "3" << "4" << "5" << "Seeded";
	bool ok = false;
	QString pick = QInputDialog::getItem(this, tr("Set Shroud Level"), tr("Level:"), choices, 0, false, &ok);
	if(!ok)
		return;
	int choice = choices.indexOf(pick);
	auApp->AgentEncounterTestDriver(25, choice < 0 ? 0 : (quint32)choice);
}

void AuAgentEncounters::ShroudTickNow()
{
	auApp->AgentEncounterTestDriver(26, 0);
}

void AuAgentEncounters::ShroudNodeKilled()
{
	auApp->AgentEncounterTestDriver(27, 0);
}

void AuAgentEncounters::Asteroid()
{
	bool ok;
	quint32 minutesFromNow = (quint32)QInputDialog::getInt(this, tr("Asteroid..."),
			tr("Enter the number of minutes before the asteroid impacts your current world. "), 10, 1, 60*24*7, 1, &ok);
	if(!ok)
		return;

	auApp->AgentEncounterAsteroid(minutesFromNow);
}

