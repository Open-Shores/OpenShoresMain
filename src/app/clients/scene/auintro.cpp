//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: auintro.cpp,v 1.50 2022/04/12 18:37:04 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include "auintro.h"
//
#include "auapp.h"
#include "aucrypt.h"
#include "auglobal.h"
#include "aulogincomm.h"
#include "AuMsgDialog.h"
#include "dgdata.h"
#include "dicontrolinput.h"
#include "audialog.h"
#include "austylesheet.h"
#include <QCheckBox>
#include <QDesktopServices>
#include <QEventLoop>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QLabel>
#include <QDate>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedLayout>
#include <QToolButton>

namespace
{
	const char* const NEWS_FEED_URL = "https://openshores.net/api/whats-new";
	const int NEWS_TIMEOUT_MS = 5000;
	const qint64 NEWS_MAX_BYTES = 64*1024;
	const int NEWS_MAX_ITEMS = 20;
	const int NEWS_TITLE_MAX = 160;
	const int NEWS_ID_MAX = 200;

	struct AuNewsItem
	{
		QString m_Id;
		bool m_Poll;
		QString m_Title;
		QUrl m_Url;
		QDate m_Created;
	};

	const int NEWS_FIRST_DAYS = 15;

	QPointer<AuDialog> s_NewsDialog;

	bool IsNewsUrl(const QUrl& url)
	{
		return url.isValid() && url.scheme() == "https" &&
			(url.host() == "openshores.net" || url.host().endsWith(".openshores.net"));
	}

	bool ParseNews(const QByteArray& data, QList<AuNewsItem>& items)
	{
		QJsonParseError error;
		QJsonDocument doc = QJsonDocument::fromJson(data, &error);
		if(error.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value("items").isArray())
			return false;
		QJsonArray array = doc.object().value("items").toArray();
		for(int i = 0; i < array.size() && items.size() < NEWS_MAX_ITEMS; i++)
		{
			QJsonObject obj = array.at(i).toObject();
			QString kind = obj.value("kind").toString();
			AuNewsItem item;
			item.m_Id = obj.value("id").toString();
			item.m_Poll = (kind == "poll");
			item.m_Title = obj.value("title").toString().simplified().left(NEWS_TITLE_MAX);
			item.m_Url = QUrl(obj.value("url").toString(), QUrl::StrictMode);
			item.m_Created = QDate::fromString(obj.value("created").toString(), Qt::ISODate);
			if(item.m_Id.isEmpty() || item.m_Id.size() > NEWS_ID_MAX || item.m_Title.isEmpty() ||
					(kind != "roadmap" && kind != "poll") || !IsNewsUrl(item.m_Url))
				continue;
			items.append(item);
		}
		return true;
	}

	void ShowNewsDialog(QWidget* parent, const QList<AuNewsItem>& items)
	{
		AuDialog* dlg = new AuDialog(parent);
		s_NewsDialog = dlg;
		dlg->setAuDlgTitle(AuIntro::tr("What's new"));
		dlg->setWindowModality(Qt::WindowModal);

		QGridLayout* rows = new QGridLayout;
		rows->setHorizontalSpacing(12);
		rows->setVerticalSpacing(4);
		QStringList ids;
		for(int i = 0; i < items.size(); i++)
		{
			const AuNewsItem& item = items.at(i);
			ids.append(item.m_Id);

			QLabel* label = new QLabel(item.m_Poll ? AuIntro::tr("New poll: %1").arg(item.m_Title) :
					AuIntro::tr("New on the roadmap: %1").arg(item.m_Title), dlg);
			label->setTextFormat(Qt::PlainText);
			label->setWordWrap(true);

			QPushButton* open = new QPushButton(AuIntro::tr("Open"), dlg);
			open->setAutoDefault(false);
			QUrl url = item.m_Url;
			QObject::connect(open, &QPushButton::clicked, open, [url]()
			{
				QDesktopServices::openUrl(url);
			});

			rows->addWidget(label, i,0);
			rows->addWidget(open, i,1);
		}
		rows->setColumnStretch(0, 1);

		QCheckBox* dontShow = new QCheckBox(AuIntro::tr("Don't show me these anymore"), dlg);

		QPushButton* close = new QPushButton(AuIntro::tr("Close"), dlg);
		close->setDefault(true);
		QObject::connect(close, SIGNAL(clicked()), dlg, SLOT(reject()));

		QHBoxLayout* blay = new QHBoxLayout;
		blay->addWidget(dontShow);
		blay->addStretch();
		blay->addWidget(close);

		QVBoxLayout* lay = new QVBoxLayout;
		lay->addLayout(rows);
		lay->addSpacing(8);
		lay->addLayout(blay);
		lay->setMargin(12);
		lay->setSpacing(4);
		dlg->setAuDlgLayout(lay);
		dlg->setMinimumWidth(460);

		QObject::connect(dlg, &QDialog::finished, dlg, [dlg, dontShow, ids](int)
		{
			QStringList seen = g_Au.Settings().readStringListEntry("/Settings/NewsSeen");
			for(QStringList::const_iterator ii = ids.cbegin(); ii != ids.cend(); ii++)
				if(!seen.contains(*ii))
					seen.append(*ii);
			g_Au.Settings().writeEntry("/Settings/NewsSeen", seen);
			if(dontShow->isChecked())
				g_Au.Settings().writeEntry("/Settings/ShowNews", false);
			dlg->deleteLater();
		});

		dlg->show();
		dlg->raise();
		dlg->activateWindow();
	}

	void StartNewsCheck(AuIntro* owner)
	{
		if(!g_Au.Settings().readBoolEntry("/Settings/ShowNews", true) || s_NewsDialog)
			return;

		QNetworkAccessManager* net = new QNetworkAccessManager(owner);
		QNetworkRequest request((QUrl(NEWS_FEED_URL)));
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
		request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
		QNetworkReply* reply = net->get(request);
		QTimer::singleShot(NEWS_TIMEOUT_MS, reply, SLOT(abort()));
		QObject::connect(reply, SIGNAL(finished()), owner, SLOT(NewsReceived()));
	}
}

namespace
{
	struct AuControlsRow
	{
		const char* m_Keys;
		const char* m_Text;
	};

	const AuControlsRow s_ModernRows[] =
	{
		{QT_TRANSLATE_NOOP("AuIntro", "W A S D"), QT_TRANSLATE_NOOP("AuIntro", "Move")},
		{QT_TRANSLATE_NOOP("AuIntro", "Shift"), QT_TRANSLATE_NOOP("AuIntro", "Run")},
		{QT_TRANSLATE_NOOP("AuIntro", "Space"), QT_TRANSLATE_NOOP("AuIntro", "Jump, or up in water or zero-G")},
		{QT_TRANSLATE_NOOP("AuIntro", "C"), QT_TRANSLATE_NOOP("AuIntro", "Crouch, or down in water or zero-G")},
		{QT_TRANSLATE_NOOP("AuIntro", "Left click"), QT_TRANSLATE_NOOP("AuIntro", "Fire or use held item")},
		{QT_TRANSLATE_NOOP("AuIntro", "E"), QT_TRANSLATE_NOOP("AuIntro", "Use doors, consoles, ladders and vehicles, or forage")},
		{QT_TRANSLATE_NOOP("AuIntro", "F"), QT_TRANSLATE_NOOP("AuIntro", "Use item")},
		{QT_TRANSLATE_NOOP("AuIntro", "Hold G"), QT_TRANSLATE_NOOP("AuIntro", "Action menu")},
		{QT_TRANSLATE_NOOP("AuIntro", "Hold H"), QT_TRANSLATE_NOOP("AuIntro", "Key help")},
		{QT_TRANSLATE_NOOP("AuIntro", "Enter"), QT_TRANSLATE_NOOP("AuIntro", "Mouse look on or off")},
		{QT_TRANSLATE_NOOP("AuIntro", "Hold Alt"), QT_TRANSLATE_NOOP("AuIntro", "Show mouse pointer")},
	};

	const AuControlsRow s_ClassicRows[] =
	{
		{QT_TRANSLATE_NOOP("AuIntro", "W A S D"), QT_TRANSLATE_NOOP("AuIntro", "Move")},
		{QT_TRANSLATE_NOOP("AuIntro", "Shift"), QT_TRANSLATE_NOOP("AuIntro", "Run")},
		{QT_TRANSLATE_NOOP("AuIntro", "Q"), QT_TRANSLATE_NOOP("AuIntro", "Keep walking")},
		{QT_TRANSLATE_NOOP("AuIntro", "Enter"), QT_TRANSLATE_NOOP("AuIntro", "Mouse look on or off")},
		{QT_TRANSLATE_NOOP("AuIntro", "Space"), QT_TRANSLATE_NOOP("AuIntro", "Jump, or brake when flying")},
		{QT_TRANSLATE_NOOP("AuIntro", "Caps / X"), QT_TRANSLATE_NOOP("AuIntro", "Crouch or lie down")},
		{QT_TRANSLATE_NOOP("AuIntro", "C / Z"), QT_TRANSLATE_NOOP("AuIntro", "Up or down in water or zero-G")},
		{QT_TRANSLATE_NOOP("AuIntro", "F or left click"), QT_TRANSLATE_NOOP("AuIntro", "Fire or use item on target")},
		{QT_TRANSLATE_NOOP("AuIntro", "U"), QT_TRANSLATE_NOOP("AuIntro", "Use item")},
		{QT_TRANSLATE_NOOP("AuIntro", "E"), QT_TRANSLATE_NOOP("AuIntro", "Enter or leave consoles, ladders and vehicles")},
		{QT_TRANSLATE_NOOP("AuIntro", "O"), QT_TRANSLATE_NOOP("AuIntro", "Open door")},
	};

	QGridLayout* ControlsKeys(const AuControlsRow* rows, int count, QWidget* parent)
	{
		QString keyStyle = QString("color: %1;").arg(AuStyleSheet::HazeronButtonText().name());

		QGridLayout* grid = new QGridLayout;
		for(int i = 0; i < count; i++)
		{
			QLabel* lbkeys = new QLabel(AuIntro::tr(rows[i].m_Keys), parent);
			lbkeys->setStyleSheet(keyStyle);
			QLabel* lbtext = new QLabel(AuIntro::tr(rows[i].m_Text), parent);
			grid->addWidget(lbkeys, i,0, Qt::AlignTop);
			grid->addWidget(lbtext, i,1, Qt::AlignTop);
		}
		grid->setColumnStretch(1, 10);
		grid->setHorizontalSpacing(8);
		grid->setVerticalSpacing(2);
		return grid;
	}

	void ChooseControls(QWidget* parent)
	{
		AuDialog dlg(parent);
		dlg.setAuDlgTitle(AuIntro::tr("Controls"));
		dlg.setWindowModality(Qt::WindowModal);

		QRadioButton* modern = new QRadioButton(AuIntro::tr("Modern"), &dlg);
		modern->setChecked(true);
		QRadioButton* classic = new QRadioButton(AuIntro::tr("Classic"), &dlg);

		QPushButton* play = new QPushButton(AuIntro::tr("Play"), &dlg);
		play->setDefault(true);
		QObject::connect(play, SIGNAL(clicked()), &dlg, SLOT(accept()));

		QGridLayout* glay = new QGridLayout;
		glay->addWidget(modern, 0,0);
		glay->addWidget(classic, 0,1);
		glay->addLayout(ControlsKeys(s_ModernRows, int(sizeof(s_ModernRows)/sizeof(s_ModernRows[0])), &dlg), 1,0, Qt::AlignTop);
		glay->addLayout(ControlsKeys(s_ClassicRows, int(sizeof(s_ClassicRows)/sizeof(s_ClassicRows[0])), &dlg), 1,1, Qt::AlignTop);
		glay->setHorizontalSpacing(24);
		glay->setVerticalSpacing(6);

		QHBoxLayout* blay = new QHBoxLayout;
		blay->addStretch();
		blay->addWidget(play);

		QVBoxLayout* lay = new QVBoxLayout;
		lay->addLayout(glay);
		lay->addSpacing(8);
		lay->addLayout(blay);
		lay->setMargin(12);
		lay->setSpacing(4);
		dlg.setAuDlgLayout(lay);

		if(dlg.exec() == QDialog::Accepted)
			DiControlInputArray::SetPreset(modern->isChecked() ? DiControlInputArray::PRESET_Modern : DiControlInputArray::PRESET_Classic);
	}
}

AuIntro::AuIntro(QWidget* parent) : AuIntroBase(parent)
{
	SetSplashImage(QImage(":data/Splash.png"));
	//SetSplashMovie(QUrl("ShieldHits.mp4"));

	m_HasInfo = false;
	m_msgDialog = 0;
#if defined(INTRO_SOLO_TOO)
	m_Solo = false;
#endif
	m_WaitTime.start();

	m_Pages = new QStackedLayout();

	// Launch page
	m_LaunchPage = new AuIntroLaunch(this);
	connect(m_LaunchPage, SIGNAL(LaunchDesigner()), SIGNAL(LaunchDesigner()));
	connect(m_LaunchPage, SIGNAL(LaunchLogin()), SLOT(LaunchLogin()));
#if defined(INTRO_SOLO_TOO)
	connect(m_LaunchPage, SIGNAL(LaunchSolitaire()), SLOT(LaunchSolo()));
#endif

	// Login page
	m_LoginPage = new AuIntroLogin(this);
	connect(m_LoginPage, SIGNAL(LoginStarted()), SLOT(ShowLoginMsg()));
	connect(m_LoginPage, SIGNAL(LoginFailed()), SLOT(HideWaitInfoMsg()));
	connect(m_LoginPage, SIGNAL(LoginOk()), SLOT(LoggedIn()));
	connect(m_LoginPage, SIGNAL(Back()), SLOT(LoginBack()));

	// Avatar selection page
	m_ChooseAvatarPage = new AuIntroChooseAvatar(this);
	connect(m_ChooseAvatarPage, SIGNAL(FirstFrameDisplayed()), SLOT(ChooseAvatarShown()));
	connect(m_ChooseAvatarPage, SIGNAL(NewAvatarDNA3(int)), SLOT(NewAvatarDNA3(int)));
	connect(m_ChooseAvatarPage, SIGNAL(NewAvatarDNA4(int)), SLOT(NewAvatarDNA4(int)));
	connect(m_ChooseAvatarPage, SIGNAL(AvatarLogin(AuId)), SLOT(ExistingAvatarLogin(AuId)));
	connect(m_ChooseAvatarPage, SIGNAL(LogoutRequested()), SLOT(Logout()));

#if defined(INTRO_SOLO_TOO)
	// Solo avatar selection page
	m_SoloAvatarPage = new AuIntroSoloAvatar(this);
	connect(m_SoloAvatarPage, SIGNAL(NewAvatarDNA3(int)), SLOT(NewAvatarDNA3(int)));
	connect(m_SoloAvatarPage, SIGNAL(NewAvatarDNA4(int)), SLOT(NewAvatarDNA4(int)));
	connect(m_SoloAvatarPage, SIGNAL(AvatarLogin(AuId)), SLOT(ExistingAvatarLogin(AuId)));
#endif

	// Avatar creation page
	m_CreateAvatarPage = new AuIntroCreateAvatar(this);
	connect(m_CreateAvatarPage, SIGNAL(Back()), SLOT(NewAvatarBack()));
	connect(m_CreateAvatarPage, SIGNAL(NewAvatarLogin(int)), SLOT(NewAvatarLogin(int)));

	// Avatar creation page
	m_CreateAvatar4Page = new AuIntroCreateAvatar4(this);
	connect(m_CreateAvatar4Page, SIGNAL(Back()), SLOT(NewAvatarBack()));
	connect(m_CreateAvatar4Page, SIGNAL(NewAvatarLogin(int)), SLOT(NewAvatarLogin(int)));

	int idx = 0;
	m_Pages->addWidget(m_LaunchPage);
	m_LaunchIdx = idx++;
	m_Pages->addWidget(m_LoginPage);
	m_LoginIdx = idx++;
	m_Pages->addWidget(m_ChooseAvatarPage);
	m_ChooseAvatarIdx = idx++;
#if defined(INTRO_SOLO_TOO)
	m_Pages->addWidget(m_SoloAvatarPage);
	m_SoloAvatarIdx = idx++;
#endif
	m_Pages->addWidget(m_CreateAvatarPage);
	m_CreateAvatarIdx = idx++;
	m_Pages->addWidget(m_CreateAvatar4Page);
	m_CreateAvatar4Idx = idx++;

	m_Footer = new QWidget(this);

	QToolButton* hazeronButton = new QToolButton(m_Footer);
	hazeronButton->setAutoRaise(true);
	hazeronButton->setIcon(QIcon(QPixmap(":data/SoHLogo256.png").scaled(64,64,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
	hazeronButton->setIconSize(QSize(64,64));
	hazeronButton->setToolTip(QObject::tr("<html><b>About <i>%1</i>...</b><br>"
				"Shows information about the <i>%1</i> program."
				"</html>").arg(g_Au.ApplicationName()));
	connect(hazeronButton, SIGNAL(clicked()), SIGNAL(HelpAbout()));

	QToolButton* fullScreenButton = new QToolButton(m_Footer);
	fullScreenButton->setAutoRaise(true);
	fullScreenButton->setIcon(QIcon(QPixmap(":data/ToggleFull.png").scaled(16,16,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
	fullScreenButton->setIconSize(QSize(16,16));
	fullScreenButton->setToolTip(QObject::tr("<html><b>Toggle Full Screen Mode</b><br>"
				"Switches between <i>full screen</i> and <i>window</i> modes."
				"</html>"));
	connect(fullScreenButton, SIGNAL(clicked()), SIGNAL(ToggleFullScreen()));

	QToolButton* settingsButton = new QToolButton(m_Footer);
	settingsButton->setAutoRaise(true);
	settingsButton->setIcon(QIcon(QPixmap(":data/Settings.png").scaled(16,16,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
	settingsButton->setIconSize(QSize(16,16));
	settingsButton->setToolTip(QObject::tr("<html><b>Settings...</b><br>"
				"Shows the <i>Settings</i> window to change settings that affect the <i>%1</i> program."
				"</html>").arg(g_Au.ApplicationName()));
	connect(settingsButton, SIGNAL(clicked()), SIGNAL(ToggleSettingsUI()));

	QToolButton* exitButton = new QToolButton(m_Footer);
	exitButton->setAutoRaise(true);
	exitButton->setIcon(QIcon(QPixmap(":data/ExitGame.png").scaled(12,12,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
	exitButton->setIconSize(QSize(12,12));
	exitButton->setToolTip(QObject::tr("<b>Exit</b><br>"
				"Exits the <i>%1</i> program.").arg(g_Au.ApplicationName()));
	connect(exitButton, SIGNAL(clicked()), SIGNAL(ExitGame()));

	QHBoxLayout* alay = new QHBoxLayout;
	alay->addStretch();
	alay->addWidget(fullScreenButton);
	alay->addWidget(hazeronButton);
	alay->addWidget(settingsButton);
	alay->addStretch();

	QHBoxLayout* xlay = new QHBoxLayout;
	xlay->addStretch();
	xlay->addWidget(exitButton);
	xlay->addStretch();

	QVBoxLayout* flay = new QVBoxLayout(m_Footer);
	flay->addLayout(alay);
	flay->addLayout(xlay);

	connect(m_Pages, SIGNAL(currentChanged(int)), SLOT(PageChanged(int)));
	m_Footer->setVisible(m_Pages->currentIndex() == m_LaunchIdx || m_Pages->currentIndex() == m_LoginIdx);

	QVBoxLayout* lay = new QVBoxLayout();
	lay->addLayout(m_Pages, 1);
	lay->addWidget(m_Footer);
	lay->setMargin(0);
	lay->setSpacing(2);
	setLayout(lay);

	QTimer* timer = new QTimer(this);
	connect(timer, SIGNAL(timeout()), SLOT(TimerUpdate()));
	timer->start(66);
}

AuIntro::~AuIntro()
{
}

void AuIntro::keyPressEvent(QKeyEvent* e)
{
	if(e->key() == Qt::Key_Escape && m_Pages->currentIndex() == m_LoginIdx)
	{
		LoginBack();
		e->accept();
		return;
	}
	AuIntroBase::keyPressEvent(e);
}

void AuIntro::LoggedIn()
{
	ShowWaitMessage(tr("Getting Game Data"));
	emit LoginOk();
}

void AuIntro::Logout()
{
	if(m_Pages->currentIndex() != m_ChooseAvatarIdx || auApp->RunState() != AuApp::LoggedInInit || auApp->IsAwaitingEntry())
		return;

	auApp->Logout();
	m_HasInfo = false;
	HideWaitInfoMsg();
	m_LoginPage->ResetLogin();
	LaunchLogin();
}

void AuIntro::ChooseAvatarShown()
{
	if(m_Pages->currentIndex() == m_ChooseAvatarIdx && auApp->RunState() == AuApp::LoggedInInit)
		HideWaitInfoMsg();
}

void AuIntro::PageChanged(int index)
{
	m_Footer->setVisible(index == m_LaunchIdx || index == m_LoginIdx);
}

void AuIntro::SetAccountInfo()
{
	if(m_HasInfo)
		return;
	m_HasInfo = true;

	// Make the avatar selection page current.
	m_ChooseAvatarPage->SetAccountInfo();
	m_Pages->setCurrentIndex(m_ChooseAvatarIdx);

	StartNewsCheck(this);
}

void AuIntro::NewsReceived()
{
	QNetworkReply* reply = qobject_cast<QNetworkReply*>(sender());
	if(!reply)
		return;

	reply->manager()->deleteLater();
	if(reply->error() != QNetworkReply::NoError ||
			reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
		return;
	QByteArray data = reply->read(NEWS_MAX_BYTES + 1);
	QList<AuNewsItem> items;
	if(data.size() > NEWS_MAX_BYTES || !ParseNews(data, items))
		return;

	QSet<QString> listed;
	for(QList<AuNewsItem>::const_iterator ni = items.cbegin(); ni != items.cend(); ni++)
		listed.insert(ni->m_Id);
	QStringList seen = g_Au.Settings().readStringListEntry("/Settings/NewsSeen");
	QStringList kept;
	for(QStringList::const_iterator si = seen.cbegin(); si != seen.cend(); si++)
		if(listed.contains(*si) && !kept.contains(*si))
			kept.append(*si);
	if(!g_Au.Settings().readBoolEntry("/Settings/NewsFirstDone", false))
	{
		const QDate oldest = QDate::currentDate().addDays(-NEWS_FIRST_DAYS);
		for(QList<AuNewsItem>::const_iterator ni = items.cbegin(); ni != items.cend(); ni++)
			if(ni->m_Created.isValid() && ni->m_Created < oldest && !kept.contains(ni->m_Id))
				kept.append(ni->m_Id);
		g_Au.Settings().writeEntry("/Settings/NewsFirstDone", true);
	}
	if(kept != seen)
		g_Au.Settings().writeEntry("/Settings/NewsSeen", kept);

	QList<AuNewsItem> fresh;
	for(QList<AuNewsItem>::const_iterator ni = items.cbegin(); ni != items.cend(); ni++)
		if(!kept.contains(ni->m_Id))
			fresh.append(*ni);
	if(fresh.isEmpty() || s_NewsDialog)
		return;
	if(!isVisible() || m_Pages->currentIndex() != m_ChooseAvatarIdx || auApp->RunState() != AuApp::LoggedInInit)
		return;
	if(!g_Au.Settings().readBoolEntry("/Settings/ShowNews", true))
		return;
	ShowNewsDialog(this, fresh);
}

void AuIntro::ShowWaitInfoMsg()
{
	if(!m_msgDialog || m_msgDialog->isHidden())
		ShowWaitMessage(tr("Getting Game Data"));
}

void AuIntro::ShowWaitMessage(const QString& message)
{
	if(!m_msgDialog)
		m_msgDialog = new AuMsgDialog(this);
	m_msgDialog->SetMessage(0, message);
	m_msgDialog->show();
}

void AuIntro::ShowLoginMsg()
{
	ShowWaitMessage(tr("Logging In"));
	auApp->processEvents(QEventLoop::ExcludeUserInputEvents);
	m_msgDialog->repaint();
}

void AuIntro::HideWaitInfoMsg()
{
	if(m_msgDialog)
		m_msgDialog->hide();
}

void AuIntro::paintEvent(QPaintEvent* pe)
{
	if(m_msgDialog)
	{
		int iWaitTime = m_WaitTime.isValid() ? m_WaitTime.elapsed() : -1;
		if(iWaitTime < 0 || iWaitTime > 200)
		{
			m_WaitTime.restart();
			m_msgDialog->StepNext();
		}
	}
	AuIntroBase::paintEvent(pe);
}

void AuIntro::TimerUpdate()
{
	if(!isVisible())
	{
		// Insure the little message dialog does not remain visible.
		if(m_msgDialog)
			m_msgDialog->hide();
		return;
	}

	update();
	if(m_Pages->currentIndex() == m_ChooseAvatarIdx)
		m_ChooseAvatarPage->UpdateGL();
	else if(m_Pages->currentIndex() == m_CreateAvatarIdx)
		m_CreateAvatarPage->UpdateGL();
	else if(m_Pages->currentIndex() == m_CreateAvatar4Idx)
		m_CreateAvatar4Page->UpdateGL();
#if defined(INTRO_SOLO_TOO)
	else if(m_Pages->currentIndex() == m_SoloAvatarIdx)
		m_SoloAvatarPage->UpdateGL();
#endif
}

void AuIntro::LoginBack()
{
	m_Pages->setCurrentIndex(m_LaunchIdx);
}

void AuIntro::NewAvatarBack()
{
#if defined(INTRO_SOLO_TOO)
	if(m_Solo)
		m_Pages->setCurrentIndex(m_SoloAvatarIdx);
	else
#endif
		m_Pages->setCurrentIndex(m_ChooseAvatarIdx);
}

void AuIntro::NewAvatarDNA3(int index)
{
	m_Pages->setCurrentIndex(m_CreateAvatarIdx);
	m_CreateAvatarPage->SetAvatarIndex(index);
}

void AuIntro::NewAvatarDNA4(int index)
{
	m_Pages->setCurrentIndex(m_CreateAvatar4Idx);
	m_CreateAvatar4Page->SetAvatarIndex(index);
}

void AuIntro::NewAvatarLogin(int index)
{
	Q_UNUSED(index);
	ChooseControls(this);
#if defined(INTRO_SOLO_TOO)
	if(m_Solo)
	{
		// Create the new solitaire mode universe.
		EnterNewAvatar();
		const DgData& gd = g_Au.LockDataForRead();
        AuId idUnit = gd.ClientUnitId();    // Id of unit the player will be controlling.
        g_Au.UnlockData();
		emit AvatarSolo(idUnit);
	}
	else
#endif
		emit AvatarLogin(AuId(0));
}

void AuIntro::ExistingAvatarLogin(AuId avatarId)
{
	if(m_msgDialog)
	{
		m_msgDialog->SetMessage(1, tr("Entering OpenShores"));
		m_msgDialog->show();
	}
#if defined(INTRO_SOLO_TOO)
	if(m_Solo)
		emit AvatarSolo(avatarId);
	else
#endif
		emit AvatarLogin(avatarId);
}

void AuIntro::EnterNewAvatar()
{
	if(m_msgDialog)
	{
		m_msgDialog->SetMessage(1, tr("Entering OpenShores"));
		m_msgDialog->show();
	}
	if(m_Pages->currentIndex() == m_CreateAvatarIdx)
		m_CreateAvatarPage->EnterNewAvatar();
	else
		m_CreateAvatar4Page->EnterNewAvatar();
}

void AuIntro::EmpireDataReceived()
{
	emit m_CreateAvatarPage->EmpireDataReceived();
	emit m_CreateAvatar4Page->EmpireDataReceived();
}

void AuIntro::LaunchLogin()
{
#if defined(INTRO_SOLO_TOO)
	m_Solo = false;
#endif
	m_CreateAvatarPage->SetSolo(false);
	m_CreateAvatar4Page->SetSolo(false);
	m_Pages->setCurrentIndex(m_LoginIdx);
}

#if defined(INTRO_SOLO_TOO)
void AuIntro::LaunchSolo()
{
	m_Solo = true;
	g_Au.SetMode(AuGlobal::SceneSolo);	// So atoms will know we're solo when loading the ether from a file.
	m_CreateAvatarPage->SetSolo(true);
	m_CreateAvatar4Page->SetSolo(true);
	m_SoloAvatarPage->SetAccountInfo();
	m_Pages->setCurrentIndex(m_SoloAvatarIdx);
}
#endif

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

AuIntroLaunch::AuIntroLaunch(AuIntro* parent) : QWidget(parent)
{
	m_LoginButton = new QToolButton(this);
	m_LoginButton->setIcon(QIcon(QPixmap(":data/HazeronStart.png").scaled(256,144,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
	m_LoginButton->setIconSize(QSize(256,144));
	m_LoginButton->setToolTip(tr("<html><b>Play <i>%1</i>...</b><br>"
				"Plays <i>%1</i>, the MMO sandbox universe."
				"</html>").arg(g_Au.ApplicationName()));
	m_LoginButton->setFocusPolicy(Qt::NoFocus);
	connect(m_LoginButton, SIGNAL(clicked()), SIGNAL(LaunchLogin()));

	m_DesignerButton = new QToolButton(this);
	m_DesignerButton->setIcon(QIcon(":data/DesignerStart.png"));
	m_DesignerButton->setIconSize(QSize(128,72));
	m_DesignerButton->setToolTip(tr("<html><b>Design Studio...</b><br>"
				"Starts the <i>%1</i> design studio in solitaire architect mode. "
				"</html>").arg(g_Au.ApplicationName()));
	m_DesignerButton->setFocusPolicy(Qt::NoFocus);
	connect(m_DesignerButton, SIGNAL(clicked()), SIGNAL(LaunchDesigner()));

#if defined(INTRO_SOLO_TOO)
	m_SoloButton = new QToolButton(this);
	m_SoloButton->setIcon(QIcon(":data/HSSSmallCapsule.png"));
	m_SoloButton->setIconSize(QSize(231,87));
	m_SoloButton->setToolTip(QObject::tr("<html><b>Play <i>Hazeron Starship</i>...</b><br>"
				"Plays <i>Hazeron Starship</i>, the sandbox universe. "
				"</html>"));
	m_SoloButton->setFocusPolicy(Qt::NoFocus);
	connect(m_SoloButton, SIGNAL(clicked()), SIGNAL(LaunchSolitaire()));
#endif

	QVBoxLayout* glay = new QVBoxLayout;
	{
		QHBoxLayout* gl1 = new QHBoxLayout;
		gl1->addStretch();
		gl1->addWidget(m_LoginButton);
		gl1->addStretch();
		glay->addLayout(gl1);

#if defined(INTRO_SOLO_TOO)
		QHBoxLayout* gl2 = new QHBoxLayout;
		gl2->addStretch();
		gl2->addWidget(m_SoloButton);
		gl2->addStretch();
		glay->addLayout(gl2);
#endif

		QHBoxLayout* gl3 = new QHBoxLayout;
		gl3->addStretch();
		gl3->addWidget(m_DesignerButton);
		gl3->addStretch();
		glay->addLayout(gl3);
		glay->addStretch();
	}

	QVBoxLayout* lay = new QVBoxLayout;
	lay->addStretch(30);
	lay->addLayout(glay);
	lay->addStretch(10);
	setLayout(lay);
}

AuIntroLaunch::~AuIntroLaunch()
{
}

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

AuIntroLogin::AuIntroLogin(AuIntro* parent) : QWidget(parent)
{
	QString accountName = g_Au.Settings().readEntry("/Account/Name","");
	int savePassword = g_Au.Settings().readNumEntry("/Account/SavePass", 0);
	QString password;
	if(savePassword)
		g_Au.Settings().readEntry("/Account/Password", m_PassCrypt);

	m_AccountName = new QLineEdit(accountName, this);
	m_AccountName->setToolTip(QObject::tr("<html><b>Account Name</b><br>"
				"Enter the name of the login account you created on the <i>%1</i> web site.</html>").arg(g_Au.ApplicationName()));

	m_Password = new QLineEdit(this);
	m_Password->setEchoMode(QLineEdit::Password);
	m_Password->setToolTip(QObject::tr("<html><b>Account Password</b><br>"
				"Enter the password for the login account you created on the <i>%1</i> web site.</html>").arg(g_Au.ApplicationName()));
	if(!m_PassCrypt.isEmpty())
		m_Password->setText("*");	// Put something into the password box to indicate it was restored.
	connect(m_Password, SIGNAL(textEdited(const QString&)), SLOT(PasswordEdited(const QString&)));

	m_SavePassword = new QCheckBox(tr("Save Password"), this);
	m_SavePassword->setToolTip(QObject::tr("<html><b>Save Password</b><br>"
				"Chooses to remember or forget your password when the <b>Login</b> button is pressed.<br>"
				"%1 Check this control to store your password for fast login next time.<br>"
				"%1 Uncheck this control to erase your password from local storage."
				"</html>").arg(g_Au.MiddleDotSymbol()));
	if(savePassword)
		m_SavePassword->setChecked(true);

	m_Login = new QPushButton(tr("Login"), this);
	m_Login->setAutoDefault(true);
	m_Login->setDefault(true);
	m_Login->setToolTip(QObject::tr("<html><b>Login</b><br>"
				"Requests access to the <i>%1</i> game by sending the name and password to the server.</html>").arg(g_Au.ApplicationName()));
	connect(m_Login, SIGNAL(clicked()), SLOT(Login()));
	connect(m_AccountName, SIGNAL(returnPressed()), m_Login, SLOT(click()));
	connect(m_Password, SIGNAL(returnPressed()), m_Login, SLOT(click()));

	QToolButton* backButton = new QToolButton(this);
	backButton->setAutoRaise(true);
	backButton->setIcon(QIcon(QPixmap(":data/hazLeftArrow.png").scaled(12,12,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
	backButton->setIconSize(QSize(12,12));
	backButton->setToolTip(QObject::tr("<b>Back</b><br>"
				"Returns to the <i>%1</i> entry screen.").arg(g_Au.ApplicationName()));
	connect(backButton, SIGNAL(clicked()), SIGNAL(Back()));

	QHBoxLayout* play = new QHBoxLayout;
	play->addWidget(m_Password);
	play->addWidget(m_SavePassword);

	QHBoxLayout* blay = new QHBoxLayout;
	blay->addWidget(m_Login);
	blay->setMargin(0);
	blay->setSpacing(2);

	QVBoxLayout* glay = new QVBoxLayout;
	glay->addWidget(m_AccountName);
	glay->addLayout(play);
	glay->addLayout(blay);
	QGroupBox* group = new QGroupBox(tr("Login"));
	group->setLayout(glay);

	// Build the final layout.
	QGridLayout* lay = new QGridLayout;
	int row=1;
	lay->addWidget(backButton, row,2);
	row++;
	lay->addWidget(group, row,1, 1,2);
	row++;
	lay->setRowStretch(0, 15);
	lay->setRowStretch(row, 15);
	lay->setColumnStretch(0, 1);
	lay->setColumnStretch(3, 1);
	setLayout(lay);
}

AuIntroLogin::~AuIntroLogin()
{
}

void AuIntroLogin::ResetLogin()
{
	m_Login->setEnabled(true);
}

void AuIntroLogin::PasswordEdited(const QString& password)
{
	// Put password into a byte array.
	QByteArray passBytes;
	passBytes.append(password.toUtf8());

	// Create a SHA-1 hash from the password.
	QCryptographicHash passHash(QCryptographicHash::Sha1);
	passHash.addData(passBytes);
	m_PassCrypt = passHash.result();
}

void AuIntroLogin::Login()
{
	QString acctName = m_AccountName->text();
	if(g_Au.m_LogMessages & LOG_ConnectDisconnect)
		g_Au.Log(g_Au.CacheApp() + "/soh.txt", QString("Intro: Login '%1' passcrypt %2").arg(acctName).arg(m_PassCrypt.isEmpty()));
	if(acctName.isEmpty())
		return;	// Blank name is not allowed.

	if(m_PassCrypt.isEmpty())
		return;

	bool savePass = false;
	if(m_SavePassword && m_SavePassword->checkState() == Qt::Checked)
		savePass = true;

	// Save last attempted name.
	g_Au.Settings().writeEntry("/Account/Name", acctName);
	g_Au.Settings().writeEntry("/Account/SavePass", savePass?1:0);
	if(savePass)
		g_Au.Settings().writeEntry("/Account/Password", m_PassCrypt);
	else
	{
		QByteArray emptyArray;
		g_Au.Settings().writeEntry("/Account/Password", emptyArray);
	}

	// Disable controls while waiting to login.
	m_AccountName->setEnabled(false);
	m_Password->setEnabled(false);
	m_SavePassword->setEnabled(false);
	m_Login->setEnabled(false);

	emit LoginStarted();
	AuLoginComm logincomm;
	int result = logincomm.Login(acctName, m_PassCrypt);
	if(result != 0)
		emit LoginFailed();

	// Enable controls now that we have the login result.
	m_AccountName->setEnabled(true);
	m_Password->setEnabled(true);
	m_SavePassword->setEnabled(true);
	switch(result)
	{
	case 0:	// Login ok
		{
			//qDebug() << "AuIntroLogin::Login ok setting global mode to SceneClient";
			g_Au.SetMode(AuGlobal::SceneClient);	// Switch client mode to multi player.
			// We store the name and password locally for use in db lookups (contacts)
			DgData& gd = g_Au.LockDataForWrite();
			gd.SetAcctName(acctName);
			gd.SetAcctPassCrypt(m_PassCrypt);
			g_Au.UnlockData();
			emit LoginOk();
		}
		break;

	case 1:	// Error.
		// Servers down?
		{
			m_Login->setEnabled(true);
			QString msg = tr("<html><b>Login Error</b><p>"
					"An error occurred while attempting to log in.<p>"
					"Tips:<br>"
					"%1 Check your network connection.<br>"
					"%1 Check server status on our web site.<br>"
					"%1 Run the <i>OpenShores Launcher</i> to update your files.<br>"
					"%1 If that doesn't work, "
					"download and install the latest <i>OpenShores Launcher</i> and try again."
					"</html>")
				.arg(g_Au.MiddleDotSymbol());
			QMessageBox mb(QMessageBox::NoIcon, g_Au.ApplicationName(), msg, QMessageBox::Cancel, this);
			mb.setIconPixmap(QPixmap(auApp->Icon32()));
			QAbstractButton* openStatus = mb.addButton(tr("Open Server Status Web Page"),
					QMessageBox::ActionRole);
			QAbstractButton* openDownloads = mb.addButton(tr("Open Downloads Web Page"),
					QMessageBox::ActionRole);
			mb.exec();
			if(mb.clickedButton() == openStatus)
			{
				QUrl url("https://openshores.net");
				QDesktopServices::openUrl(url);
			}
			else if(mb.clickedButton() == openDownloads)
			{
				QUrl url("https://openshores.net");
				QDesktopServices::openUrl(url);
			}
		}
		break;

	case 2:	// Login failure probably due to bad password or disabled login account.
		{
			m_Login->setEnabled(true);
			QString msg = tr("<html><b>Login Failure</b><p>"
					"Login attempt failed. Please try again.<p>"
					"Tips:<br>"
					"%1 Double check your login account name and password.<br>"
					"%1 They are case sensitive; check <b>Caps Lock</b>.<br>"
					"%1 Your login account name is usually not the same as your avatar's screen name."
					"</html>")
				.arg(g_Au.MiddleDotSymbol());
			QMessageBox mb(QMessageBox::NoIcon, g_Au.ApplicationName(), msg, QMessageBox::Cancel, this);
			mb.setIconPixmap(QPixmap(auApp->Icon32()));
			mb.exec();
		}
		break;

	case 3:	// Incorrect software version.
		{
			QString msg = tr("<html><b>Version Mismatch</b><p>"
					"This program's version is incompatible with the server.<p>"
					"Update using the OpenShores launcher or by downloading the latest patch from the website."
					"</html>");
			QMessageBox mb(QMessageBox::NoIcon, g_Au.ApplicationName(), msg, QMessageBox::Cancel, this);
			mb.setIconPixmap(QPixmap(auApp->Icon32()));
			QAbstractButton* openDownloads = mb.addButton(tr("Open Downloads Web Page"),
					QMessageBox::ActionRole);
			mb.exec();
			if(mb.clickedButton() == openDownloads)
			{
				// Thanks Qt for making this one so easy.
				QUrl url("https://openshores.net");
				QDesktopServices::openUrl(url);
			}
		}
		break;

	case 6:	// Account locked
		{
			m_Login->setEnabled(true);
			QString msg = tr("<html><b>Account Locked</b><p>"
					"The account is locked. "
					"Contact the OpenShores team to unlock the account. "
					"</html>");
			QMessageBox mb(QMessageBox::NoIcon, g_Au.ApplicationName(), msg, QMessageBox::Cancel, this);
			mb.setIconPixmap(QPixmap(auApp->Icon32()));
			QAbstractButton* openLink = mb.addButton(tr("Open OpenShores Web Page"), QMessageBox::ActionRole);
			mb.exec();
			if(mb.clickedButton() == openLink)
			{
				// Thanks Qt for making this one so easy.
				QUrl url("https://openshores.net");
				QDesktopServices::openUrl(url);
			}
		}
		break;
	}
}
