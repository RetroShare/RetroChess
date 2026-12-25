/*******************************************************************************
 * RetroChessPlugin.cpp                                                        *
 *                                                                             *
 * Copyright (C) 2020 RetroShare Team <retroshare.project@gmail.com>           *
 *                                                                             *
 * This program is free software: you can redistribute it and/or modify        *
 * it under the terms of the GNU Affero General Public License as              *
 * published by the Free Software Foundation, either version 3 of the          *
 * License, or (at your option) any later version.                             *
 *                                                                             *
 * This program is distributed in the hope that it will be useful,             *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of              *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                *
 * GNU Affero General Public License for more details.                         *
 *                                                                             *
 * You should have received a copy of the GNU Affero General Public License    *
 * along with this program. If not, see <https://www.gnu.org/licenses/>.       *
 *                                                                             *
 *******************************************************************************/

#include <QTranslator>
#include <QApplication>
#include <QString>
#include <QIcon>
#include <QMessageBox>

#include "gui/chat/ChatWidget.h"
#include "RetroChessPlugin.h"
#include "4connect/FourConnect.h"
#include "backgammon/RetroChessBackgammon.h"
#include "interface/rsRetroChess.h"
#include "gui/NEMainpage.h"
#include "gui/RetroChessNotify.h"
#include "gui/RetroChessSettings.h"
#include "gui/RetroChessChatWidgetHolder.h"
#include "gui/toaster/RetroChessToasterNotify.h"
#include <retroshare-gui/RsAutoUpdatePage.h>

#include <retroshare/rsgxstunnel.h>
#include <retroshare/rsplugin.h>
#include <retroshare/rsversion.h>

#include "retrochess_version.h"   // generated from retrochess_version.h.in

#define IMAGE_RetroChess ":/images/retrochess-logo-128.png"



extern "C" {

	// This is *the* functions required by RS plugin system to give RS access to the plugin.
	// Be careful to:
	// - always respect the C linkage convention
	// - always return an object of type RsPlugin*
	//
	void *RETROSHARE_PLUGIN_provide()
	{
		static RetroChessPlugin *p = new RetroChessPlugin() ;

		return (void*)p ;
	}

	// This symbol contains the svn revision number grabbed from the executable.
	// It will be tested by RS to load the plugin automatically, since it is safe to load plugins
	// with same revision numbers, assuming that the revision numbers are up-to-date.
	//
	uint32_t RETROSHARE_PLUGIN_revision = abs(atoi(RS_EXTRA_VERSION)) ;

	// This symbol contains the svn revision number grabbed from the executable.
	// It will be tested by RS to load the plugin automatically, since it is safe to load plugins
	// with same revision numbers, assuming that the revision numbers are up-to-date.
	//
	uint32_t RETROSHARE_PLUGIN_api = RS_PLUGIN_API_VERSION ;
}

// RetroChess' own version (retrochess_version.h.in), not the RetroShare
// version it was built against. svn_rev carries the first 7 hex digits of the
// git commit, so an update check can compare it with the repository.
// (RETROSHARE_PLUGIN_revision above stays the RetroShare one: it is the load
// compatibility check.)
void RetroChessPlugin::getPluginVersion(int& major, int& minor, int& build, int& svn_rev) const
{
	major = RETROCHESS_VERSION_MAJOR ;
	minor = RETROCHESS_VERSION_MINOR ;
	build = RETROCHESS_VERSION_BUILD ;
	svn_rev = RETROCHESS_GIT_REV_NUM ;
}

RetroChessPlugin::RetroChessPlugin()
{
	qRegisterMetaType<RsPeerId>("RsPeerId");
	qRegisterMetaType<RsGxsId>("RsGxsId");
	qRegisterMetaType<uint32_t>("uint32_t");
	mainpage = NULL ;
	mRetroChess = NULL ;
	mPlugInHandler = NULL;
	mPeers = NULL;
	config_page = NULL ;
	mIcon = NULL ;
	mGxsTunnels = NULL;
	mIdentity = NULL;
	mChats = NULL;
	mRetroChessToasterNotify = NULL;

	mRetroChessNotify = new RetroChessNotify;
}

RetroChessPlugin::~RetroChessPlugin()
{
	delete mRetroChessToasterNotify;
	delete mRetroChessNotify;
	delete mIcon;
}

void RetroChessPlugin::stop()
{
	// The service stays registered with GxsTunnel after the plugin is deleted
	// (it is never deleted itself, so that remains safe), but it must stop
	// touching mRetroChessNotify, deleted with the plugin.
	if (mRetroChess)
		mRetroChess->shutdown();
	RetroChessBackgammon::shutdown();
	FourConnect::shutdown();
}

void RetroChessPlugin::setInterfaces(RsPlugInInterfaces &interfaces)
{
	mPeers = interfaces.mPeers;
	mGxsTunnels = interfaces.mGxsTunnels;
	FourConnect::registerService(mGxsTunnels);
	RetroChessBackgammon::registerService(mGxsTunnels);
	mIdentity = interfaces.mIdentity;
	mChats = interfaces.mChats;

	if(mRetroChess)
	{
		mRetroChess->connectToGxsTunnelService(mGxsTunnels);
	}
}

/*ConfigPage *RetroChessPlugin::qt_config_page() const
{
	// The config pages are deleted when config is closed, so it's important not to static the
	// created object.
	//
	return new AudioInputConfig() ;
}*/

QDialog *RetroChessPlugin::qt_about_page() const
{
	static QMessageBox *about_dialog = NULL ;

	if(about_dialog == NULL)
	{
		about_dialog = new QMessageBox() ;

		QString text ;
		text += QObject::tr("<h3>RetroShare RetroChess plugin</h3>") ;
		text += QObject::tr("Version %1.%2.%3 (commit %4)<br/>")
		        .arg(RETROCHESS_VERSION_MAJOR).arg(RETROCHESS_VERSION_MINOR)
		        .arg(RETROCHESS_VERSION_BUILD)
		        .arg(RETROCHESS_GIT_REV_NUM, 7, 16, QChar('0')) ;
		text += QObject::tr("<br/>  *Contributors:  Chozabu,Texas-C,jolavillette<br/>") ;
		text += QObject::tr("<br/>The RetroChess plugin adds online chess and backgammon games to RetroShare.<UL>") ;

		about_dialog->setText(text) ;
		about_dialog->setStandardButtons(QMessageBox::Ok) ;
	}

	return about_dialog ;
}

ChatWidgetHolder *RetroChessPlugin::qt_get_chat_widget_holder(ChatWidget *chatWidget) const
{
	switch (chatWidget->chatType())
	{
	case ChatWidget::CHATTYPE_PRIVATE:
		return new RetroChessChatWidgetHolder(chatWidget, mRetroChessNotify);
	case ChatWidget::CHATTYPE_DISTANT:
		return new RetroChessChatWidgetHolder(chatWidget, mRetroChessNotify);
	case ChatWidget::CHATTYPE_UNKNOWN:
	case ChatWidget::CHATTYPE_LOBBY:
		break;
	}

	return NULL;
}

#include <mutex>

static std::once_flag mRetroChessInitOnce;

p3Service *RetroChessPlugin::p3_service() const
{
    std::call_once(mRetroChessInitOnce, [this]() {
        // Create the service
        rsRetroChess = mRetroChess = new p3RetroChess(mPlugInHandler, mRetroChessNotify);
        // Restore the debug log categories chosen in Settings -> Debug
        // (RETROCHESS_DEBUG=1 enables the tunnel log, =activity the chess
        // activity log, =all both).
        RetroChessSettings::applyDebugLogging();

        // Register it for GXS Tunnels immediately if the interface is available
        if (mGxsTunnels) {
            mRetroChess->connectToGxsTunnelService(mGxsTunnels);
        }
    });
    return mRetroChess;
}

p3Config *RetroChessPlugin::p3_config() const
{
    // The plugin manager discovers saved configuration through this hook,
    // independently of the network service. Ensure both hooks share one instance.
    p3_service();
    return mRetroChess;
}

void RetroChessPlugin::setPlugInHandler(RsPluginHandler *pgHandler)
{
    mPlugInHandler = pgHandler;
    // No need to register here if done in p3_service
}

QIcon *RetroChessPlugin::qt_icon() const
{
	if (mIcon == NULL)
	{
		Q_INIT_RESOURCE(RetroChess_images);

		mIcon = new QIcon(IMAGE_RetroChess);
	}

	return mIcon;
}
MainPage *RetroChessPlugin::qt_page() const
{
	// return chess game's main page here(which used for display)
	if(mainpage == NULL)
	{
		mainpage = new NEMainpage(0, mRetroChessNotify);//mPeers, mFiles) ;
		//tpage = new NEMainpage( );
		//mainpage = tpage;
	}

	return mainpage ;
}

std::string RetroChessPlugin::getShortPluginDescription() const
{
	return QObject::tr("RetroChess, play Chess with your Friends & Contacts.").toUtf8().constData();
}

std::string RetroChessPlugin::getPluginName() const
{
	return "RetroChess";
}

QTranslator* RetroChessPlugin::qt_translator(QApplication */*app*/, const QString& languageCode, const QString& externalDir) const
{
	// The texts are written in English.
	if (languageCode.isEmpty() || languageCode == "en")
		return NULL;

	// A RetroChess_<language>.qm in RetroShare's translation folder wins over
	// the one built into the plugin, so translators can try theirs without
	// rebuilding. A file without any translation is not installed.
	QTranslator *translator = new QTranslator();
	if ((translator->load(externalDir + "/RetroChess_" + languageCode + ".qm") && !translator->isEmpty())
	        || (translator->load(":/lang/RetroChess_" + languageCode + ".qm") && !translator->isEmpty()))
		return translator;

	delete translator;
	return NULL;
}

void RetroChessPlugin::qt_sound_events(SoundEvents &/*events*/) const
{
//	events.addEvent(QApplication::translate("RetroChess", "RetroChess"), QApplication::translate("RetroChess", "Incoming call"), RetroChess_SOUND_INCOMING_CALL);
}

ToasterNotify *RetroChessPlugin::qt_toasterNotify(){
	if (!mRetroChessToasterNotify) {
		mRetroChessToasterNotify = new RetroChessToasterNotify(mRetroChessNotify);
	}
	return mRetroChessToasterNotify;
}
