#include "RetroChessUserNotify.h"

#include "NEMainpage.h"
#include "gui/MainWindow.h"

RetroChessUserNotify::RetroChessUserNotify(NEMainpage *page, QObject *parent)
	: UserNotify(parent), mPage(page)
{
	connect(page, &NEMainpage::lobbyUnreadCountChanged,
	        this, &UserNotify::updateIcon);
}

QIcon RetroChessUserNotify::getIcon()
{
	return QIcon(":/images/retrochess-logo-notify-128.png");
}

QIcon RetroChessUserNotify::getMainIcon(bool hasNew)
{
	return QIcon(hasNew ? ":/images/retrochess-logo-notify-128.png" : ":/images/retrochess-logo-128.png");
}

unsigned int RetroChessUserNotify::getNewCount()
{
	return mPage->notificationCount();
}

void RetroChessUserNotify::iconClicked()
{
	MainWindow::showWindow(mPage);
}
