/*******************************************************************************
 * gui/NEMainpage.cpp                                                          *
 *                                                                             *
 * Copyright (C) 2026 RetroShare Team <retroshare.project@gmail.com>           *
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

#include "NEMainpage.h"
#include "../4connect/FourConnect.h"
#include "../backgammon/RetroChessBackgammon.h"
#include "RetroChessLeaderboard.h"
#include "ChessGameSetupDialog.h"
#include <QTableWidget>
#include <QLabel>
#include "ui_NEMainpage.h"

#include "services/p3RetroChess.h"
#include "interface/rsRetroChess.h"
#include "services/rsRetroChessItems.h"

#include <qjsondocument.h>

#include <QPointer>

#include <iostream>
#include <algorithm>
#include <string>
#include <QMenu>
#include <QMessageBox>
#include <QShortcut>
#include <QHash>
#include <QToolButton>
#include <QTimer>
#include <QBuffer>
#include <QShowEvent>
#include <QDateTime>
#include <QCoreApplication>
#include <QLocale>
#include <QHeaderView>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTreeWidgetItem>
#include <QFileDialog>
#include <QSaveFile>
#include <QInputDialog>
#include <QLineEdit>
#include <QPainter>
#include <QCheckBox>
#include <QSplitter>
#include <QSplitterHandle>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QDialogButtonBox>
#include <QWidgetAction>
#include <QSpacerItem>

#include "gui/common/FriendSelectionWidget.h"
#include "gui/RetroChessSettings.h"
#include "gui/RetroChessSessionService.h"
#include "gui/ChessGameHistory.h"
#include "gui/ChessGameReviewDialog.h"
#include "gui/RetroChessUserNotify.h"
#include "gui/gxs/GxsIdTreeWidgetItem.h"
#include "gui/settings/rsharesettings.h"
#include "gui/common/AvatarDefs.h"
#include "util/HandleRichText.h"

#include "gui/chat/ChatDialog.h"
#include <retroshare/rsidentity.h>
#include <retroshare/rsevents.h>
#include <retroshare/rschats.h>
#include "util/qtthreadsutils.h"


namespace {
class ChessPlayerItem : public QTreeWidgetItem
{
public:
    explicit ChessPlayerItem(QTreeWidget *tree) : QTreeWidgetItem(tree) {}

    void updatePlayer(const RsGxsId &id, const QString &name,
                      const QByteArray &avatarBytes,
                      const RetroChessLeaderboard::Player &profile)
    {
        const QString endpoint = QString::fromStdString(id.toStdString());
        const bool avatarChanged = mAvatar.isNull() || mAvatarBytes != avatarBytes
                || mEndpoint != endpoint;
        if (avatarChanged) {
            mAvatarBytes = avatarBytes;
            if (avatarBytes.isEmpty() || !GxsIdDetails::loadPixmapFromData(
                    reinterpret_cast<const unsigned char *>(avatarBytes.constData()),
                    avatarBytes.size(), mAvatar, GxsIdDetails::MEDIUM))
                mAvatar = GxsIdDetails::makeDefaultIcon(id, GxsIdDetails::MEDIUM);
            setIcon(0, QIcon(mAvatar));
        }
        if (avatarChanged || mName != name || mEndpoint != endpoint
                || mProfile.rating != profile.rating || mProfile.rd != profile.rd
                || mProfile.games() != profile.games())
            mToolTip.clear();
        mName = name;
        mEndpoint = endpoint;
        mProfile = profile;
    }

    QVariant data(int column, int role) const override
    {
        if (column == 0 && role == Qt::ToolTipRole) {
            if (mToolTip.isEmpty())
                mToolTip = RetroChessLeaderboard::playerTooltipHtml(mName, mEndpoint, mAvatar, mProfile);
            return mToolTip;
        }
        return QTreeWidgetItem::data(column, role);
    }
    bool operator<(const QTreeWidgetItem &other) const override
    {
        const int column = treeWidget()->sortColumn();
        if (column == 0) {
            const int cmp = QString::compare(text(0), other.text(0), Qt::CaseInsensitive);
            if (cmp != 0) return cmp < 0;
            return data(0, Qt::UserRole).toString() < other.data(0, Qt::UserRole).toString();
        }
        if (column == 1) {
            const int rank = data(1, Qt::UserRole).toInt();
            const int otherRank = other.data(1, Qt::UserRole).toInt();
            if (rank != otherRank) return rank < otherRank;
            return QString::compare(text(0), other.text(0), Qt::CaseInsensitive) < 0;
        }
        if (column == 3) {
            const int r1 = data(3, Qt::UserRole).toInt();
            const int r2 = other.data(3, Qt::UserRole).toInt();
            if (r1 != r2) return r1 < r2;
            const int rd1 = data(4, Qt::UserRole).toInt();
            const int rd2 = other.data(4, Qt::UserRole).toInt();
            if (rd1 != rd2) return rd1 < rd2;
            return QString::compare(text(0), other.text(0), Qt::CaseInsensitive) < 0;
        }
        if (column == 4 && treeWidget()->columnCount() >= 7) {
            const int rd1 = data(4, Qt::UserRole).toInt();
            const int rd2 = other.data(4, Qt::UserRole).toInt();
            if (rd1 != rd2) return rd1 < rd2;
            const int r1 = data(3, Qt::UserRole).toInt();
            const int r2 = other.data(3, Qt::UserRole).toInt();
            if (r1 != r2) return r1 < r2;
            return QString::compare(text(0), other.text(0), Qt::CaseInsensitive) < 0;
        }
        const bool isLastSeen = (treeWidget()->columnCount() == 3 && column == 2)
                             || (treeWidget()->columnCount() >= 7 && column == 5);
        if (isLastSeen) return data(column, Qt::UserRole).toLongLong() < other.data(column, Qt::UserRole).toLongLong();
        if (column == 7) {
            return data(7, Qt::UserRole).toInt() < other.data(7, Qt::UserRole).toInt();
        }
        return QTreeWidgetItem::operator<(other);
    }
private:
    QByteArray mAvatarBytes;
    QPixmap mAvatar;
    QString mName, mEndpoint;
    RetroChessLeaderboard::Player mProfile;
    mutable QString mToolTip;
};
}

NEMainpage::NEMainpage(QWidget *parent, RetroChessNotify *notify) :
	MainPage(parent),
	ui(new Ui::NEMainpage),
	mNotify(notify),
	mGameSessions(new RetroChessSessionService(this)),
	mOfficialLobbyDialog(nullptr),
	mLobbyUnreadCount(0),
	mEventHandlerId_identity(0),
	mEventHandlerId_chat(0)
{
	ui->setupUi(this);
	mLeaderboard = new RetroChessLeaderboard(this);
	mLeaderboardTable = ui->leaderboardTable;
	mLeaderboardInfo = ui->leaderboardInfo;
	connect(mLeaderboard, SIGNAL(changed()), this, SLOT(refreshLeaderboard()));
	// Backgammon has a leaderboard of its own: own results, file, messages and FIBS rating.
	mBackgammonLeaderboard = new RetroChessLeaderboard(this, RetroChessLeaderboard::Kind::Backgammon);
	connect(mBackgammonLeaderboard, SIGNAL(changed()), this, SLOT(refreshLeaderboard()));
	RetroChessBackgammon::onMatchFinished(this, [this](const RetroChessBackgammon::MatchResult &match) {
		mBackgammonLeaderboard->submitMatchResult(match.matchId, match.white, match.black,
		                                          match.result, match.length);
	});
	if (mNotify) {
		for (RetroChessLeaderboard *board : {mLeaderboard, mBackgammonLeaderboard}) {
			connect(mNotify, &RetroChessNotify::gxsTunnelReady, board, &RetroChessLeaderboard::handleTunnelReady);
			connect(mNotify, &RetroChessNotify::leaderboardDataGxs, board, &RetroChessLeaderboard::handleTunnelData);
		}
	}
	// Chess or Backgammon, remembered between sessions.
	ui->leaderboardGameCombo->setCurrentIndex(
	        qBound(0, Settings->valueFromGroup("RetroChess", "LeaderboardGame", 0).toInt(), 1));
	ui->leaderboardStack->setCurrentIndex(ui->leaderboardGameCombo->currentIndex());
	connect(ui->leaderboardGameCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
		ui->leaderboardStack->setCurrentIndex(index);
		Settings->setValueToGroup("RetroChess", "LeaderboardGame", index);
		refreshLeaderboard();
	});
	refreshLeaderboard();

    const QStringList savedContacts = Settings->valueFromGroup("RetroChess", "SavedChessContacts", QStringList()).toStringList();
    for (const QString &idStr : savedContacts) {
        rsRetroChess->addChessContact(RsGxsId(idStr.toStdString()));
    }
    // Import past opponents once; removed contacts must not return on restart.
    if (!Settings->valueFromGroup("RetroChess", "ChessContactsImported", false).toBool()) {
        for (const auto &game : ChessGameHistory::games()) {
            rsRetroChess->addChessContact(RsGxsId(game.whiteGxsId.toStdString()));
            rsRetroChess->addChessContact(RsGxsId(game.blackGxsId.toStdString()));
        }
        Settings->setValueToGroup("RetroChess", "ChessContactsImported", true);
        Settings->sync();
        saveContactsToSettings();
    }

	connect(ui->closeInfoFrameButton, &QToolButton::clicked,
	        ui->info_Frame, &QWidget::hide);
	ui->info_Frame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	ui->availablePlayersTabLayout->setStretch(0, 1);
	ui->availablePlayersTabLayout->setStretch(1, 0);
	setupMenuActions();
	connect(mGameSessions, &RetroChessSessionService::gameAdded,
	        this, [this](const QString &key) {
		for (int row = 0; row < ui->active_games->topLevelItemCount(); ++row)
			if (ui->active_games->topLevelItem(row)->data(0, Qt::UserRole).toString() == key)
				return;
		RetroChessWindow *window = mGameSessions->game(key);
		QTreeWidgetItem *item = new QTreeWidgetItem(ui->active_games);
		item->setText(0, window ? window->activeGameDescription() : key);
		const QString displayId = (window && !window->mGameId.isEmpty()) ? window->mGameId : key;
		item->setText(2, displayId);
		item->setToolTip(2, displayId);
		item->setData(0, Qt::UserRole, key);
		item->setData(0, Qt::UserRole + 1, "local");
		if (window) item->setToolTip(0, window->windowTitle());

		QPushButton *showBtn = new QPushButton(tr("Show"));
		showBtn->setToolTip(tr("Bring this active game window to the front"));
		showBtn->setStyleSheet("QPushButton { padding: 3px 10px; font-size: 11px; }");
		item->setToolTip(1, tr("Bring this active game window to the front"));
		connect(showBtn, &QPushButton::clicked, this, [this, key]() {
			if (RetroChessWindow *w = mGameSessions->game(key)) {
				w->raise();
				w->activateWindow();
			}
		});
		ui->active_games->setItemWidget(item, 1, showBtn);
	});
	connect(ui->active_games, &QTreeWidget::itemDoubleClicked,
	        this, [this](QTreeWidgetItem *item, int) {
		if (!item) return;
		if (item->data(0, Qt::UserRole + 1).toString() == "local") {
			const QString key = item->data(0, Qt::UserRole).toString();
			if (RetroChessWindow *window = mGameSessions->game(key)) {
				window->raise();
				window->activateWindow();
			}
		} else if (item->data(0, Qt::UserRole + 1).toString() == "contact") {
			watchSelectedActiveGame();
		} else if (item->data(0, Qt::UserRole + 1).toString() == "backgammon") {
			RetroChessBackgammon::showMatch(RsGxsId(item->data(0, Qt::UserRole + 2).toString().toStdString()));
		}
	});
	ui->active_games->setColumnCount(3);
	ui->active_games->setHeaderLabels(QStringList() << tr("Players") << tr("Action") << tr("Game ID"));
	ui->active_games->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(ui->active_games, &QTreeWidget::customContextMenuRequested,
	        this, [this](const QPoint &pos) {
		QTreeWidgetItem *item = ui->active_games->itemAt(pos);
		if (!item) return;
		QMenu menu(this);
		if (item->data(0, Qt::UserRole + 1).toString() == "contact") {
			QAction *watchAction = menu.addAction(tr("Watch Game"));
			watchAction->setToolTip(tr("Watch this live chess game as a spectator"));
			connect(watchAction, &QAction::triggered, this, &NEMainpage::watchSelectedActiveGame);
		} else if (item->data(0, Qt::UserRole + 1).toString() == "backgammon") {
			QAction *openAction = menu.addAction(tr("Show Game"));
			openAction->setToolTip(tr("Bring this Backgammon match to the front"));
			const RsGxsId peer(item->data(0, Qt::UserRole + 2).toString().toStdString());
			connect(openAction, &QAction::triggered, this, [peer]() { RetroChessBackgammon::showMatch(peer); });
		} else if (item->data(0, Qt::UserRole + 1).toString() == "local") {
			QAction *openAction = menu.addAction(tr("Show Game"));
			openAction->setToolTip(tr("Bring this active game window to the front"));
			connect(openAction, &QAction::triggered, this, [this, item]() {
				const QString key = item->data(0, Qt::UserRole).toString();
				if (RetroChessWindow *window = mGameSessions->game(key)) {
					window->raise();
					window->activateWindow();
				}
			});
		}
		menu.exec(ui->active_games->viewport()->mapToGlobal(pos));
	});
	ui->active_games->header()->setSectionResizeMode(QHeaderView::Interactive);
	ui->active_games->header()->setStretchLastSection(false);
	ui->active_games->setColumnWidth(0, 310);
	ui->active_games->setColumnWidth(1, 130);
	ui->active_games->setColumnWidth(2, 360);
	connect(mGameSessions, &RetroChessSessionService::gameRemoved,
	        this, [this](const QString &key) {
		removeActiveGameListing(key);
		if (!QCoreApplication::closingDown())
			rsRetroChess->unregisterGameSession(key);
	});
	connect(mGameSessions, &RetroChessSessionService::unroutableEvent,
	        this, [](const QString &key, const QString &eventType) {
		std::cerr << "RetroChess: Received " << eventType.toStdString()
		          << " but no active game exists for " << key.toStdString()
		          << std::endl;
	});
	connect(mGameSessions, &RetroChessSessionService::peerInviteReceived,
	        this, &NEMainpage::chessInvitePeer);
	connect(mGameSessions, &RetroChessSessionService::peerInviteAccepted,
	        this, &NEMainpage::chessAcceptedPeer);
	connect(mGameSessions, &RetroChessSessionService::peerRematchRequested,
	        this, &NEMainpage::chessRematchPeer);
	connect(mGameSessions, &RetroChessSessionService::invalidPeerPacket,
	        this, [](const RsPeerId &peer, const QString &reason) {
		std::cerr << "RetroChess: Invalid packet from " << peer.toStdString()
		          << ": " << reason.toStdString() << std::endl;
	});

	connect(mNotify, SIGNAL(NeMsgArrived(RsPeerId,QString)), this, SLOT(NeMsgArrived(RsPeerId,QString)));
	// Backgammon invitations are listed in "Available players" too, and a
	// running match makes us "playing" for others, like a chess game.
	RetroChessBackgammon::onChanged(this, [this] {
		// Others see the match in their "Active games" (presence other_* fields).
		const QList<RetroChessBackgammon::ActiveMatch> matches = RetroChessBackgammon::activeMatches();
		if (matches.isEmpty())
			rsRetroChess->setOtherGame(QString(), QString(), QString(), QString());
		else
			rsRetroChess->setOtherGame(QStringLiteral("backgammon"),
			        QString::fromStdString(matches.first().peer.toStdString()),
			        matches.first().matchId, matches.first().game);
		refreshBackgammonGames();
		scheduleRefreshAvailablePlayers();
	});
	connect(mNotify, SIGNAL(chessStart(RsPeerId)), this, SLOT(chessStart(RsPeerId)));
	connect(mNotify, SIGNAL(chessInvitedGxs(RsGxsId)), this, SLOT(chessInviteReceivedGxs(RsGxsId)));
	connect(mNotify, SIGNAL(gxsTunnelClosed(RsGxsId)), this, SLOT(chessTunnelClosed(RsGxsId)));
	// The inviter is White; the participant who accepts is Black.
	connect(mNotify, SIGNAL(chessStartGxs(RsGxsId)), this, SLOT(chessStartGxsAsBlack(RsGxsId)));
	connect(mNotify, SIGNAL(chessAcceptedGxs(RsGxsId)), this, SLOT(chessStartGxs(RsGxsId)));
	connect(mNotify, &RetroChessNotify::chessRejectedGxs, this,
	        [this](const RsGxsId &gxsId) {
		QMessageBox *message = new QMessageBox(QMessageBox::Information,
		        tr("Chess invitation"), tr("Invitation declined."),
		        QMessageBox::Ok, this);
		message->setInformativeText(QString::fromStdString(gxsId.toStdString()));
		message->setAttribute(Qt::WA_DeleteOnClose);
		message->show();
	});
	connect(mNotify, SIGNAL(chessMoveGxs(RsGxsId,int,int,int)), this, SLOT(chessMoveGxs(RsGxsId,int,int,int)));
	connect(mNotify, SIGNAL(chessPlayerLeftGxs(RsGxsId)), this, SLOT(chessPlayerLeftGxs(RsGxsId)));
	connect(mNotify, SIGNAL(chessRematchGxs(RsGxsId,int)), this, SLOT(chessRematchGxs(RsGxsId,int)));
	connect(mNotify, SIGNAL(chessGameActionGxs(RsGxsId,QString)), this, SLOT(chessGameActionGxs(RsGxsId,QString)));

	connect(mNotify, &RetroChessNotify::chessWatchState, this, &NEMainpage::chessWatchState, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::chessWatchAction, this, &NEMainpage::chessWatchAction, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::chessWatchEnd, this, &NEMainpage::chessWatchEnd, Qt::QueuedConnection);

	connect(mNotify, &RetroChessNotify::availablePeersChanged,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::gxsTunnelReady,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::gxsTunnelClosed,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::chessInvitedGxs,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::chessInviteClearedGxs,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);
	connect(mNotify, &RetroChessNotify::chessInviteClearedGxs,
	        this, &NEMainpage::chessTunnelClosed, Qt::QueuedConnection);
	connect(mGameSessions, &RetroChessSessionService::gameAdded,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);
	connect(mGameSessions, &RetroChessSessionService::gameRemoved,
	        this, &NEMainpage::scheduleRefreshAvailablePlayers, Qt::QueuedConnection);

	if (rsEvents) {
		mEventHandlerId_identity = 0;
		rsEvents->registerEventsHandler(
			[this](std::shared_ptr<const RsEvent> event) {
				RsQThreadUtils::postToObject([this, event]() {
					handleEvent_identity_main_thread(event);
				}, this);
			},
			mEventHandlerId_identity,
			RsEventType::GXS_IDENTITY
		);

		mEventHandlerId_chat = 0;
		rsEvents->registerEventsHandler(
			[this](std::shared_ptr<const RsEvent> event) {
				RsQThreadUtils::postToObject([this, event]() {
					handleEvent_chat_main_thread(event);
				}, this);
			},
			mEventHandlerId_chat,
			RsEventType::CHAT_SERVICE
		);
	}

	QTimer::singleShot(0, this, SLOT(autoJoinOfficialLobby()));
    const int iconHeight = QFontMetricsF(ui->availablePlayers->font()).height() * 1.5;
    ui->savedContacts->setIconSize(QSize(iconHeight, iconHeight));
    ui->availablePlayers->setIconSize(QSize(iconHeight, iconHeight));

    loadLayoutSettings();

    connect(ui->createLobbyGameButton, &QPushButton::clicked,
            this, &NEMainpage::onCreateLobbyGame);
    connect(mGameSessions, &RetroChessSessionService::gameAdded,
            this, &NEMainpage::updateLobbyGameButton);
    connect(mGameSessions, &RetroChessSessionService::gameRemoved,
            this, &NEMainpage::updateLobbyGameButton);

    setupPlayersTab();
    setOfficialLobbyTabVisible(false);
    ui->tabWidget->setCurrentWidget(ui->availablePlayersTab);
	connect(ui->tabWidget, &QTabWidget::currentChanged,
	        this, [this](int index) {
		refreshAvailablePlayers();
		if (ui->tabWidget->widget(index) == ui->gameHistoryTab) {
			refreshGameHistory();
		} else if (ui->tabWidget->widget(index) == ui->leaderboardTab) {
			refreshLeaderboard();
		}
	});
	QHeaderView *historyHeader = ui->gameHistory->header();
	historyHeader->setSectionResizeMode(QHeaderView::Interactive);
	historyHeader->setSectionsMovable(true);
	historyHeader->setMinimumSectionSize(45);
	const QByteArray historyHeaderState = Settings->valueFromGroup(
	        "RetroChess", "GameHistoryHeaderState", QByteArray()).toByteArray();
	if (!historyHeaderState.isEmpty() && historyHeader->restoreState(historyHeaderState)) {
		if (historyHeader->sectionSize(4) < 50) {
			historyHeader->resizeSection(4, 90);
		}
	} else {
		historyHeader->resizeSection(0, 165);
		historyHeader->resizeSection(1, 210);
		historyHeader->resizeSection(2, 210);
		historyHeader->resizeSection(3, 85);
		historyHeader->resizeSection(4, 90);
		historyHeader->resizeSection(5, 75);
		historyHeader->setSortIndicator(0, Qt::DescendingOrder);
	}
	// Apply the date-last layout after restoring older saved column orders.
	historyHeader->moveSection(historyHeader->visualIndex(0), historyHeader->count() - 1);
	historyHeader->setStretchLastSection(true);
	connect(historyHeader, &QHeaderView::sectionResized, this,
	        [historyHeader](int, int, int) {
		Settings->setValueToGroup(
		        "RetroChess", "GameHistoryHeaderState", historyHeader->saveState());
	});
	connect(historyHeader, &QHeaderView::sectionMoved, this,
	        [historyHeader](int, int, int) {
		Settings->setValueToGroup(
		        "RetroChess", "GameHistoryHeaderState", historyHeader->saveState());
	});
	connect(historyHeader, &QHeaderView::sortIndicatorChanged, this,
	        [historyHeader](int, Qt::SortOrder) {
		Settings->setValueToGroup(
		        "RetroChess", "GameHistoryHeaderState", historyHeader->saveState());
	});
	ui->gameHistory->setIconSize(QSize(32, 32));
	if (ui->gameHistory->headerItem()) {
		ui->gameHistory->headerItem()->setTextAlignment(4, Qt::AlignCenter);
		ui->gameHistory->headerItem()->setTextAlignment(5, Qt::AlignCenter);
	}
	ui->gameHistory->setSelectionMode(QAbstractItemView::ExtendedSelection);
	ui->gameHistory->setContextMenuPolicy(Qt::CustomContextMenu);

	QShortcut *deleteHistoryShortcut = new QShortcut(QKeySequence::Delete, ui->gameHistory);
	connect(deleteHistoryShortcut, &QShortcut::activated,
	        this, &NEMainpage::deleteSelectedGame);

	connect(ui->gameHistory, &QTreeWidget::itemSelectionChanged, this, [this]() {
		const int selectedCount = ui->gameHistory->selectedItems().size();
		ui->reviewGameButton->setEnabled(selectedCount == 1);
		ui->exportGameButton->setEnabled(selectedCount >= 1);
		ui->deleteGameButton->setEnabled(selectedCount >= 1);
	});

	connect(ui->reviewGameButton, &QPushButton::clicked,
	        this, &NEMainpage::reviewSelectedGame);
	connect(ui->exportGameButton, &QPushButton::clicked,
	        this, &NEMainpage::exportSelectedGame);
	connect(ui->deleteGameButton, &QPushButton::clicked,
	        this, &NEMainpage::deleteSelectedGame);
	connect(ui->gameHistory, &QTreeWidget::itemDoubleClicked,
	        this, [this](QTreeWidgetItem *, int) { reviewSelectedGame(); });
	connect(ui->gameHistory, &QTreeWidget::customContextMenuRequested,
	        this, [this](const QPoint &position) {
		QTreeWidgetItem *item = ui->gameHistory->itemAt(position);
		if (!item) return;
		if (!item->isSelected()) {
			ui->gameHistory->clearSelection();
			item->setSelected(true);
			ui->gameHistory->setCurrentItem(item);
		}
		const auto selectedGames = selectedHistoryGames();
		if (selectedGames.isEmpty()) return;

		QMenu menu(ui->gameHistory);
		QAction *review = menu.addAction(tr("Review"));
		review->setEnabled(selectedGames.size() == 1);
		QAction *exportPgn = menu.addAction(tr("Export PGN"));
		menu.addSeparator();
		QAction *remove = menu.addAction(
		        selectedGames.size() > 1
		                ? tr("Delete (%1 games)").arg(selectedGames.size())
		                : tr("Delete"));
		QAction *selected = menu.exec(ui->gameHistory->viewport()->mapToGlobal(position));
		if (selected == review) reviewSelectedGame();
		else if (selected == exportPgn) exportSelectedGame();
		else if (selected == remove) deleteSelectedGame();
	});
	refreshGameHistory();
	refreshAvailablePlayers();
	for (const RsRetroChessGameSession &session : rsRetroChess->gameSessions()) {
		if (session.gxs)
			create_chess_window_gxs(
			        RsGxsId(session.endpointId.toStdString()), session.localColor);
		else
			create_chess_window(session.endpointId.toStdString(), session.localColor);
		if (RetroChessWindow *window = mGameSessions->game(session.endpointId)) {
			if (!session.timeControl.unlimited)
				window->setTimeControl(session.timeControl);
			QString error;
			if (!session.fen.isEmpty()
			        && !window->restoreSessionPosition(
			                session.fen, session.moveSequence, session.moveHistory, &error))
				std::cerr << "RetroChess: Could not restore session "
				          << session.endpointId.toStdString() << ": "
				          << error.toStdString() << std::endl;
		}
	}
}

void NEMainpage::scheduleRefreshAvailablePlayers()
{
	// The service reports every presence reply, tunnel change and invitation
	// (with many contacts: several per second). Coalesce them into one
	// rebuild of both player lists; user actions still refresh immediately.
	if (!mRefreshPlayersTimer) {
		mRefreshPlayersTimer = new QTimer(this);
		mRefreshPlayersTimer->setSingleShot(true);
		mRefreshPlayersTimer->setInterval(300);
		connect(mRefreshPlayersTimer, &QTimer::timeout, this, &NEMainpage::refreshAvailablePlayers);
	}
	if (!mRefreshPlayersTimer->isActive()) mRefreshPlayersTimer->start();
}

void NEMainpage::refreshAvailablePlayers()
{
	if (mRefreshPlayersTimer) mRefreshPlayersTimer->stop();
    if (!ui->savedContacts || !ui->availablePlayers) return;
    updateLobbyGameButton();
    const auto peers = rsRetroChess->availableChessPeers();
    // Backgammon invitations by identity (backgammon/RetroChessBackgammon.h).
    QHash<QString, RetroChessBackgammon::Invitation> bgInvites;
    for (const RetroChessBackgammon::Invitation &invitation : RetroChessBackgammon::invitations())
        bgInvites.insert(QString::fromStdString(invitation.peer.toStdString()), invitation);
    for (QTreeWidget *tree : {ui->savedContacts, ui->availablePlayers}) {
        const bool isSavedContacts = (tree == ui->savedContacts);
        tree->setSortingEnabled(false);
        QMap<QString, QTreeWidgetItem *> rows;
        QSet<QString> retained;
        for (int row = 0; row < tree->topLevelItemCount(); ++row) {
            QTreeWidgetItem *item = tree->topLevelItem(row);
            rows.insert(item->data(0, Qt::UserRole).toString(), item);
        }
        for (const auto &peer : peers) {
            const RsGxsId id(peer.endpointId.toStdString());
            if (!peer.gxs || (rsIdentity && rsIdentity->isOwnId(id))) continue;
            const bool outgoing = rsRetroChess->hasInviteToGxs(id);
            const bool incoming = rsRetroChess->hasInviteFromGxs(id);
            const auto bgInvite = bgInvites.constFind(peer.endpointId);
            const bool bgIncoming = bgInvite != bgInvites.constEnd() && bgInvite->incoming;
            const bool bgOutgoing = bgInvite != bgInvites.constEnd() && !bgInvite->incoming;
            const QString bgGame = bgInvite != bgInvites.constEnd() ? bgInvite->game : QString();
            QString status = peer.status;
            const RetroChessWindow *game = mGameSessions->game(peer.endpointId);
            // A chess game or a Backgammon match with this player.
            if (((game && game->m_flag_finished == 0) || RetroChessBackgammon::isPlaying(id))
                    && (status == "available" || status == "busy" || status == "playing")) status = "playing";
            if (isSavedContacts ? !peer.savedContact
                    : (status != "available" && !outgoing && !incoming && !bgIncoming && !bgOutgoing)) continue;
            retained.insert(peer.endpointId);
            QTreeWidgetItem *item = rows.value(peer.endpointId);
            if (!item) item = new ChessPlayerItem(tree);
            RsIdentityDetails details;
            const bool known = rsIdentity && rsIdentity->getIdDetails(id, details);
            const QString name = known && !details.mNickname.empty()
                    ? QString::fromUtf8(details.mNickname.c_str()) : peer.endpointId;
            const QByteArray avatarBytes = known && details.mAvatar.mSize
                    ? QByteArray(reinterpret_cast<const char *>(details.mAvatar.mData),
                                 details.mAvatar.mSize) : QByteArray();
            item->setText(0, name);
            item->setData(0, Qt::UserRole, peer.endpointId);
            item->setData(0, Qt::UserRole + 1, peer.savedContact);
            int rank = 5;
            QColor color("#808080");
            QString label = tr("Unknown");
            if (status == "available") { rank = 0; color = QColor("#278342"); label = peer.seeking ? tr("Open game") : tr("Available"); }
            else if (status == "playing") { rank = 1; color = QColor("#327fc1"); label = tr("Playing"); }
            else if (status == "busy") { rank = 2; color = QColor("#b47b16"); label = tr("Busy"); }
            else if (status == "checking") { rank = 3; label = tr("Checking..."); }
            else if (status == "offline") { rank = 4; label = tr("Offline"); }
            // Only a handful of status colours: paint each dot once.
            static QHash<QRgb, QIcon> statusDots;
            auto dotIt = statusDots.constFind(color.rgba());
            if (dotIt == statusDots.constEnd()) {
                QPixmap dot(16, 16);
                dot.fill(Qt::transparent);
                QPainter painter(&dot);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                painter.drawEllipse(3, 3, 10, 10);
                painter.end();
                dotIt = statusDots.insert(color.rgba(), QIcon(dot));
            }
            item->setIcon(1, dotIt.value());
            item->setText(1, label);
            item->setData(1, Qt::UserRole, rank);
            item->setData(1, Qt::UserRole + 1, status);
            RetroChessLeaderboard::Player profile;
            if (mLeaderboard) mLeaderboard->getPlayer(id, profile);
            static_cast<ChessPlayerItem *>(item)->updatePlayer(id, name, avatarBytes, profile);
            const QString lastSeenText = peer.lastSeen
                    ? RetroChessSettings::formatDateTime(QDateTime::fromSecsSinceEpoch(peer.lastSeen))
                    : tr("Never");
            if (isSavedContacts) {
                item->setText(2, lastSeenText);
                item->setData(2, Qt::UserRole, static_cast<qlonglong>(peer.lastSeen));
            } else {
                int actionState = 0;
                if (incoming) {
                    actionState = 1; // Invited
                } else if (outgoing) {
                    actionState = 2; // Cancel
                } else if (bgIncoming) {
                    actionState = 4; // Backgammon: accept
                } else if (bgOutgoing) {
                    actionState = 5; // Backgammon: cancel
                } else if (status == "available" && (!game || game->m_flag_finished != 0)) {
                    actionState = 3; // Invite
                }

                if (actionState != 0) {
                    const QString seekKey = actionState >= 4 ? bgGame
                            : peer.seeking ? peer.timeControl.toNetString() : QString();
                    if (item->data(2, Qt::UserRole).toInt() != actionState
                            || item->data(2, Qt::UserRole + 1).toString() != seekKey
                            || !tree->itemWidget(item, 2)) {
                        QWidget *actionWidget = new QWidget(tree);
                        actionWidget->setObjectName("chessActionContainer");
                        actionWidget->setStyleSheet("QWidget#chessActionContainer { background: transparent; }");
                        QHBoxLayout *actionLayout = new QHBoxLayout(actionWidget);
                        actionLayout->setContentsMargins(2, 1, 2, 1);
                        actionLayout->setAlignment(Qt::AlignCenter);

                        QPushButton *actionBtn = new QPushButton(actionWidget);
                        actionBtn->setFont(tree->font());
                        actionBtn->setFixedHeight(22);

                        const QString endpoint = peer.endpointId;
                        if (actionState == 1 || actionState == 4) {
                            actionBtn->setText(tr("Accept"));
                            actionBtn->setToolTip(actionState == 4
                                    ? tr("Invited to play %1. Click to accept.").arg(bgGame)
                                    : tr("Invited by player. Click to accept and start the game."));
                            actionBtn->setStyleSheet(
                                "QPushButton {"
                                "  border: 1px solid #199909; color: white; padding: 1px 6px; border-radius: 4px;"
                                "  background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 0.67, stop: 0 #22c70d, stop: 1 #116a06);"
                                "}"
                                "QPushButton:hover { border-color: #35d51f; }"
                                "QPushButton:pressed { background-color: #116a06; }"
                            );
                            if (actionState == 4) {
                                connect(actionBtn, &QPushButton::clicked, this, [this, id]() {
                                    RetroChessBackgammon::acceptInvitation(id);
                                    refreshAvailablePlayers();
                                });
                            } else
                            connect(actionBtn, &QPushButton::clicked, this, [this, id]() {
                                if (rsRetroChess->hasInviteFromGxs(id)) {
                                    rsRetroChess->acceptedInviteGxs(id);
                                    mNotify->notifyChessStartGxs(id);
                                }
                                refreshAvailablePlayers();
                            });
                        } else if (actionState == 2 || actionState == 5) {
                            actionBtn->setText(tr("Pending..."));
                            actionBtn->setToolTip(actionState == 5
                                    ? tr("Backgammon invitation sent (%1). Click to cancel it.").arg(bgGame)
                                    : tr("Click to cancel invitation"));
                            actionBtn->setStyleSheet(
                                "QPushButton {"
                                "  border: 1px solid #991919; color: white; padding: 1px 6px; border-radius: 4px;"
                                "  background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 0.67, stop: 0 #c72222, stop: 1 #6a1111);"
                                "}"
                                "QPushButton:hover { border-color: #d53535; }"
                                "QPushButton:pressed { background-color: #6a1111; }"
                            );
                            if (actionState == 5) {
                                connect(actionBtn, &QPushButton::clicked, this, [this, id]() {
                                    RetroChessBackgammon::declineInvitation(id);
                                    refreshAvailablePlayers();
                                });
                            } else
                            connect(actionBtn, &QPushButton::clicked, this, [this, id]() {
                                if (rsRetroChess->hasInviteToGxs(id)) {
                                    if (!rsRetroChess->cancelInviteToGxs(id)) {
                                        QMessageBox::warning(this, tr("Chess invitation"), tr("The invitation could not be updated."));
                                    }
                                }
                                refreshAvailablePlayers();
                            });
                        } else if (actionState == 3) {
                            const bool hasSeek = peer.seeking;
                            if (hasSeek) {
                                actionBtn->setText(tr("Play").arg(peer.timeControl.toNetString()));
                                actionBtn->setToolTip(tr("Accept %1 challenge").arg(peer.timeControl.label()));
                            } else {
                                actionBtn->setText(tr("Invite"));
                                actionBtn->setToolTip(tr("Invite to chess"));
                            }
                            actionBtn->setStyleSheet(
                                "QPushButton {"
                                "  border: 1px solid #2365a6; color: white; padding: 1px 6px; border-radius: 4px;"
                                "  background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 0.67, stop: 0 #3488db, stop: 1 #1f5f99);"
                                "}"
                                "QPushButton:hover { border-color: #5dade2; }"
                                "QPushButton:pressed { background-color: #1f5f99; }"
                            );
                            const ChessTimeControl peerTc = peer.timeControl;
                            connect(actionBtn, &QPushButton::clicked, this, [this, id, peerTc, hasSeek]() {
                                if (rsRetroChess->preferredChessIdentity().isNull()) {
                                    QMessageBox::information(this, tr("Chess invitation"),
                                        tr("Please select your chess identity in Chess profile before inviting players."));
                                    auto *dialog = new RetroChessSettingsDialog(this, true);
                                    connect(dialog, &QDialog::finished, this, [this]() { refreshAvailablePlayers(); });
                                    dialog->show();
                                    return;
                                }
                                rsRetroChess->setTimeControlForPeer(id,
                                    hasSeek ? peerTc : ChessTimeControl{});
                                if (!rsRetroChess->sendInviteToGxs(id, hasSeek)) {
                                    QMessageBox::warning(this, tr("Chess invitation"), tr("The chess invitation could not be sent."));
                                }
                                refreshAvailablePlayers();
                            });
                        }

                        const QFontMetrics fm(tree->font());
                        const int textW = fm.horizontalAdvance(actionBtn->text());
                        const int btnWidth = std::max(96, textW + 20);
                        actionBtn->setFixedWidth(btnWidth);
                        if (tree->columnWidth(2) < btnWidth + 16) {
                            tree->setColumnWidth(2, btnWidth + 16);
                        }
                        actionLayout->addWidget(actionBtn);
                        tree->setItemWidget(item, 2, actionWidget);
                        actionWidget->setAutoFillBackground(false);
                        item->setData(2, Qt::UserRole, actionState);
                        item->setData(2, Qt::UserRole + 1, seekKey);
                    }
                } else {
                    if (tree->itemWidget(item, 2)) {
                        tree->removeItemWidget(item, 2);
                    }
                    item->setData(2, Qt::UserRole, 0);
                    item->setText(2, QString());
                }

                RetroChessLeaderboard::Player p;
                if (mLeaderboard && mLeaderboard->getPlayer(id, p)) {
                    item->setText(5, QString::number(qRound(p.rating)));
                    item->setData(5, Qt::UserRole, qRound(p.rating));
                    item->setText(6, QString::number(qRound(p.rd)));
                    item->setData(6, Qt::UserRole, qRound(p.rd));
                    item->setToolTip(5, tr("Rating: %1 (%2, %3 games)")
                            .arg(qRound(p.rating))
                            .arg(p.provisional() ? tr("Provisional") : tr("Rated"))
                            .arg(p.games()));
                    item->setToolTip(6, tr("Rating Deviation: %1 (lower means more reliable)")
                            .arg(qRound(p.rd)));
                } else {
                    item->setText(5, tr("1500"));
                    item->setData(5, Qt::UserRole, 1500);
                    item->setText(6, tr("350"));
                    item->setData(6, Qt::UserRole, 350);
                    item->setToolTip(5, tr("Default rating: 1500 (Provisional, no games recorded yet)"));
                    item->setToolTip(6, tr("Default RD: 350 (Provisional)"));
                }

                // Column 3 — Time control (seek)
                const QString timeLabel = peer.seeking
                    ? (peer.timeControl.unlimited ? tr("Unlimited") : peer.timeControl.toNetString()) : QString();
                item->setText(3, timeLabel);
                item->setData(3, Qt::UserRole, peer.timeControl.unlimited ? 0 : peer.timeControl.minutes);
                item->setForeground(3, QBrush());
                QFont timeFont = tree->font();
                item->setFont(3, timeFont);
                if (peer.seeking && !peer.timeControl.unlimited) {
                    const int s = peer.timeControl.estimatedSeconds();
                    QColor tc = s < 179  ? QColor("#c0392b")   // Bullet
                              : s < 479  ? QColor("#e67e22")   // Blitz
                              : s < 1499 ? QColor("#27ae60")   // Rapid
                              :            QColor("#2980b9");   // Classical
                    item->setForeground(3, tc);
                    item->setFont(3, [&]{ QFont f = item->font(3); f.setBold(true); return f; }());
                }

                // Column 4 — Mode (always Casual for now)
                item->setText(4, peer.seeking ? tr("Casual") : (bgIncoming || bgOutgoing) ? bgGame : QString());
                item->setData(4, Qt::UserRole, 0);

                item->setText(7, lastSeenText);
                item->setData(7, Qt::UserRole, static_cast<qlonglong>(peer.lastSeen));
                QString invitationText = outgoing && incoming ? tr("Sent / received") : outgoing ? tr("Sent")
                        : incoming ? tr("Received") : QString();
                if (bgIncoming || bgOutgoing) {
                    const QString bgText = bgIncoming ? tr("Backgammon received") : tr("Backgammon sent");
                    invitationText = invitationText.isEmpty() ? bgText : invitationText + QStringLiteral(", ") + bgText;
                }
                item->setText(8, invitationText);
                item->setToolTip(8, bgGame);

                if (incoming || bgIncoming) {
                    if (!tree->itemWidget(item, 9)) {
                        QWidget *rejectWidget = new QWidget(tree);
                        rejectWidget->setObjectName("chessActionContainer");
                        rejectWidget->setStyleSheet("QWidget#chessActionContainer { background: transparent; }");
                        QHBoxLayout *rejectLayout = new QHBoxLayout(rejectWidget);
                        rejectLayout->setContentsMargins(2, 1, 2, 1);
                        rejectLayout->setAlignment(Qt::AlignCenter);

                        QPushButton *rejectBtn = new QPushButton(rejectWidget);
                        rejectBtn->setFont(tree->font());
                        rejectBtn->setFixedHeight(22);
                        rejectBtn->setText(tr("Reject"));
                        rejectBtn->setToolTip(tr("Reject the invitation (chess first, then Backgammon)"));
                        rejectBtn->setStyleSheet(
                            "QPushButton {"
                            "  border: 1px solid #991919; color: white; padding: 1px 8px; border-radius: 4px;"
                            "  background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 0.67, stop: 0 #c72222, stop: 1 #6a1111);"
                            "}"
                            "QPushButton:hover { border-color: #d53535; }"
                            "QPushButton:pressed { background-color: #6a1111; }"
                        );

                        connect(rejectBtn, &QPushButton::clicked, this, [this, id]() {
                            if (rsRetroChess->hasInviteFromGxs(id)) {
                                if (!rsRetroChess->rejectedInviteGxs(id)) {
                                    QMessageBox::warning(this, tr("Chess invitation"),
                                            tr("The rejection could not be sent. Please try again."));
                                }
                            } else {
                                RetroChessBackgammon::declineInvitation(id);
                            }
                            refreshAvailablePlayers();
                        });
                        rejectLayout->addWidget(rejectBtn);
                        tree->setItemWidget(item, 9, rejectWidget);
                        rejectWidget->setAutoFillBackground(false);
                    }
                    item->setData(9, Qt::UserRole, 1);
                    item->setText(9, QString());
                } else {
                    if (tree->itemWidget(item, 9))
                        tree->removeItemWidget(item, 9);
                    item->setData(9, Qt::UserRole, 0);
                    item->setText(9, QString());
                }
            }
        }
        if (!isSavedContacts && m_seekActive) {
            const QString ownKey = QStringLiteral("local-open-game");
            retained.insert(ownKey);
            QTreeWidgetItem *item = rows.value(ownKey);
            if (!item) item = new ChessPlayerItem(tree);
            // This is a local listing, not a peer identity. Disable peer actions.
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            item->setData(0, Qt::UserRole, ownKey);
            item->setText(0, tr("Your open game"));
            const RsGxsId ownId = rsRetroChess->preferredChessIdentity();
            RsIdentityDetails ownDetails;
            QPixmap avatar;
            if (!rsIdentity || !rsIdentity->getIdDetails(ownId, ownDetails)
                    || !ownDetails.mAvatar.mSize || !GxsIdDetails::loadPixmapFromData(
                        ownDetails.mAvatar.mData, ownDetails.mAvatar.mSize, avatar, GxsIdDetails::MEDIUM))
                avatar = GxsIdDetails::makeDefaultIcon(ownId, GxsIdDetails::MEDIUM);
            item->setIcon(0, QIcon(avatar));
            item->setText(1, tr("Waiting for opponent"));
            item->setData(1, Qt::UserRole, -1);
            item->setText(3, m_pendingSeek.unlimited ? tr("Unlimited") : m_pendingSeek.toNetString());
            item->setText(4, tr("Casual"));
            if (!tree->itemWidget(item, 2)) {
                QWidget *actions = new QWidget(tree);
                actions->setObjectName("chessActionContainer");
                actions->setStyleSheet("QWidget#chessActionContainer { background: transparent; }");
                QHBoxLayout *layout = new QHBoxLayout(actions);
                layout->setContentsMargins(2, 1, 2, 1);
                layout->setAlignment(Qt::AlignCenter);
                QPushButton *cancel = new QPushButton(tr("Cancel"), actions);
                cancel->setToolTip(tr("Cancel game"));
                cancel->setFont(tree->font());
                cancel->setFixedSize(96, 22);
                connect(cancel, &QPushButton::clicked, this, &NEMainpage::cancelLobbyGame);
                layout->addWidget(cancel);
                tree->setItemWidget(item, 2, actions);
                actions->setAutoFillBackground(false);
            }
        }
        for (auto it = rows.constBegin(); it != rows.constEnd(); ++it)
            if (!retained.contains(it.key())) delete it.value();
        tree->setSortingEnabled(true);
        const int sortCol = tree->header()->sortIndicatorSection() >= 0
                ? tree->header()->sortIndicatorSection()
                : tree->sortColumn();
        tree->sortItems(sortCol, tree->header()->sortIndicatorOrder());
    }
    filterSavedContacts();
    ui->availablePlayersDescription->setText(tr("Saved chess contacts keeps all saved players, including offline contacts. Available or invited players shows players ready for a game and incoming or outgoing invitations. Right-click or double-click a player for actions."));
    refreshActiveContactGames(peers);
    emit lobbyUnreadCountChanged();
}

void NEMainpage::refreshActiveContactGames(const std::vector<RsRetroChessAvailablePeer> &peers)
{
	if (!ui->active_games) return;

	struct MatchInfo {
		QString nameA;
		QString idA;
		QString nameB;
		QString idB;
		QString gameId;
	};
	QMap<QString, MatchInfo> activeMatches;

	for (const auto &peer : peers) {
		if (peer.status != "playing" || peer.opponentId.isEmpty()) continue;
		const QString idA = peer.endpointId;
		const QString idB = peer.opponentId;

		// Ignore if this is our own identity or a local game we participate in
		if (mGameSessions->contains(idA) || mGameSessions->contains(idB)) continue;
		if (rsIdentity && (rsIdentity->isOwnId(RsGxsId(idA.toStdString())) || rsIdentity->isOwnId(RsGxsId(idB.toStdString()))))
			continue;

		// Canonical match key so A vs B and B vs A are merged
		const QString canonicalKey = "contact_game:" + (idA < idB ? (idA + "_" + idB) : (idB + "_" + idA));

		RsIdentityDetails detailsA;
		const bool knownA = rsIdentity && rsIdentity->getIdDetails(RsGxsId(idA.toStdString()), detailsA);
		const QString nameA = knownA && !detailsA.mNickname.empty()
		        ? QString::fromUtf8(detailsA.mNickname.c_str()) : idA.left(12);

		QString nameB = peer.opponentName;
		if (nameB.isEmpty()) {
			RsIdentityDetails detailsB;
			if (rsIdentity && rsIdentity->getIdDetails(RsGxsId(idB.toStdString()), detailsB) && !detailsB.mNickname.empty())
				nameB = QString::fromUtf8(detailsB.mNickname.c_str());
			else
				nameB = idB.left(12);
		}

		if (!activeMatches.contains(canonicalKey)) {
			activeMatches[canonicalKey] = {nameA, idA, nameB, idB, peer.gameId};
		} else {
			auto &existing = activeMatches[canonicalKey];
			if (existing.gameId.isEmpty() && !peer.gameId.isEmpty())
				existing.gameId = peer.gameId;
			if (existing.idA == idB && existing.nameA == idB.left(12) && !nameB.isEmpty() && nameB != idB.left(12))
				existing.nameA = nameB;
			if (existing.idB == idA && existing.nameB == idA.left(12) && !nameA.isEmpty() && nameA != idA.left(12))
				existing.nameB = nameA;
		}
	}

	auto formatGameId = [](const MatchInfo &m) -> QString {
		if (!m.gameId.isEmpty()) return m.gameId;
		return QString("%1_%2").arg(m.idA.left(8), m.idB.left(8));
	};

	auto setupWatchButton = [this](QTreeWidgetItem *item) {
		if (!ui->active_games->itemWidget(item, 1)) {
			QPushButton *watchBtn = new QPushButton(tr("Watch"));
			watchBtn->setToolTip(tr("Watch this live chess game as a spectator"));
			connect(watchBtn, &QPushButton::clicked, this, [this, item]() {
				ui->active_games->setCurrentItem(item);
				watchSelectedActiveGame();
			});
			ui->active_games->setItemWidget(item, 1, watchBtn);
		}
	};

	QSet<QString> retainedKeys;
	for (int row = ui->active_games->topLevelItemCount() - 1; row >= 0; --row) {
		QTreeWidgetItem *item = ui->active_games->topLevelItem(row);
		if (!item) continue;
		if (item->data(0, Qt::UserRole + 1).toString() == "contact") {
			const QString key = item->data(0, Qt::UserRole).toString();
			if (activeMatches.contains(key)) {
				retainedKeys.insert(key);
				const auto &m = activeMatches.value(key);
				item->setText(0, tr("%1 — %2 (Contact Match)").arg(m.nameA, m.nameB));
				const QString displayId = formatGameId(m);
				item->setText(2, displayId);
				item->setToolTip(2, displayId);
				item->setToolTip(0, tr("Active match between %1 (%2) and %3 (%4)").arg(m.nameA, m.idA, m.nameB, m.idB));
				item->setData(0, Qt::UserRole + 2, m.idA);
				item->setData(0, Qt::UserRole + 3, m.idB);
				item->setData(0, Qt::UserRole + 4, m.nameA);
				item->setData(0, Qt::UserRole + 5, m.nameB);
				item->setData(0, Qt::UserRole + 6, m.gameId);
				item->setToolTip(1, tr("Watch this live chess game as a spectator"));
				setupWatchButton(item);
			} else {
				delete ui->active_games->takeTopLevelItem(row);
			}
		}
	}

	// Backgammon matches of contacts (presence other_* fields): listed like
	// chess contact matches, without Watch (there is nothing to watch).
	struct OtherMatch { QString nameA, idA, nameB, idB, gameId, description; };
	QMap<QString, OtherMatch> otherMatches;
	auto nameOf = [](const QString &id) {
		RsIdentityDetails details;
		if (rsIdentity && rsIdentity->getIdDetails(RsGxsId(id.toStdString()), details) && !details.mNickname.empty())
			return QString::fromUtf8(details.mNickname.c_str());
		return id.left(12);
	};
	for (const auto &peer : peers) {
		if (peer.status != "playing" || peer.otherGame != "backgammon" || peer.otherOpponentId.isEmpty()) continue;
		const QString idA = peer.endpointId, idB = peer.otherOpponentId;
		// Our own matches are listed by refreshBackgammonGames().
		if (rsIdentity && (rsIdentity->isOwnId(RsGxsId(idA.toStdString())) || rsIdentity->isOwnId(RsGxsId(idB.toStdString()))))
			continue;
		const QString key = "contact_backgammon:" + (idA < idB ? (idA + "_" + idB) : (idB + "_" + idA));
		if (!otherMatches.contains(key))
			otherMatches[key] = {nameOf(idA), idA, nameOf(idB), idB, peer.otherGameId,
			                     peer.otherGameDescription.isEmpty() ? tr("Backgammon") : peer.otherGameDescription};
	}
	auto fillOther = [this](QTreeWidgetItem *item, const OtherMatch &m) {
		item->setText(0, tr("%1 — %2 (%3)").arg(m.nameA, m.nameB, m.description));
		item->setToolTip(0, tr("Backgammon match between %1 (%2) and %3 (%4)").arg(m.nameA, m.idA, m.nameB, m.idB));
		item->setText(1, tr("Backgammon"));
		item->setToolTip(1, tr("Backgammon matches cannot be watched"));
		const QString displayId = m.gameId.isEmpty() ? QString("%1_%2").arg(m.idA.left(8), m.idB.left(8)) : m.gameId;
		item->setText(2, displayId);
		item->setToolTip(2, displayId);
	};
	QSet<QString> listedOther;
	for (int row = ui->active_games->topLevelItemCount() - 1; row >= 0; --row) {
		QTreeWidgetItem *item = ui->active_games->topLevelItem(row);
		if (!item || item->data(0, Qt::UserRole + 1).toString() != "contact_backgammon") continue;
		const QString key = item->data(0, Qt::UserRole).toString();
		if (!otherMatches.contains(key)) {
			delete ui->active_games->takeTopLevelItem(row);
			continue;
		}
		fillOther(item, otherMatches.value(key));
		listedOther.insert(key);
	}
	for (auto it = otherMatches.constBegin(); it != otherMatches.constEnd(); ++it) {
		if (listedOther.contains(it.key())) continue;
		QTreeWidgetItem *item = new QTreeWidgetItem(ui->active_games);
		item->setData(0, Qt::UserRole, it.key());
		item->setData(0, Qt::UserRole + 1, "contact_backgammon");
		fillOther(item, it.value());
	}

	for (auto it = activeMatches.constBegin(); it != activeMatches.constEnd(); ++it) {
		if (!retainedKeys.contains(it.key())) {
			QTreeWidgetItem *item = new QTreeWidgetItem(ui->active_games);
			const auto &m = it.value();
			item->setText(0, tr("%1 — %2 (Contact Match)").arg(m.nameA, m.nameB));
			const QString displayId = formatGameId(m);
			item->setText(2, displayId);
			item->setToolTip(2, displayId);
			item->setData(0, Qt::UserRole, it.key());
			item->setData(0, Qt::UserRole + 1, "contact");
			item->setData(0, Qt::UserRole + 2, m.idA);
			item->setData(0, Qt::UserRole + 3, m.idB);
			item->setData(0, Qt::UserRole + 4, m.nameA);
			item->setData(0, Qt::UserRole + 5, m.nameB);
			item->setData(0, Qt::UserRole + 6, m.gameId);
			item->setToolTip(0, tr("Active match between %1 (%2) and %3 (%4)").arg(m.nameA, m.idA, m.nameB, m.idB));
			item->setToolTip(1, tr("Watch this live chess game as a spectator"));
			setupWatchButton(item);
		}
	}
}

void NEMainpage::refreshBackgammonGames()
{
	if (!ui->active_games) return;
	QMap<QString, RetroChessBackgammon::ActiveMatch> matches;
	for (const RetroChessBackgammon::ActiveMatch &match : RetroChessBackgammon::activeMatches())
		matches.insert("backgammon:" + QString::fromStdString(match.peer.toStdString()), match);

	auto fill = [this](QTreeWidgetItem *item, const RetroChessBackgammon::ActiveMatch &m) {
		item->setText(0, tr("White: %1 — Black: %2 (%3)").arg(m.whiteName, m.blackName, m.game));
		item->setToolTip(0, tr("Your Backgammon match: %1").arg(m.game));
		item->setText(2, m.matchId);
		item->setToolTip(2, m.matchId);
		item->setToolTip(1, tr("Bring this Backgammon match to the front"));
		if (!ui->active_games->itemWidget(item, 1)) {
			QPushButton *showBtn = new QPushButton(tr("Show"));
			showBtn->setToolTip(tr("Bring this Backgammon match to the front"));
			showBtn->setStyleSheet("QPushButton { padding: 3px 10px; font-size: 11px; }");
			const RsGxsId peer = m.peer;
			connect(showBtn, &QPushButton::clicked, this, [peer]() { RetroChessBackgammon::showMatch(peer); });
			ui->active_games->setItemWidget(item, 1, showBtn);
		}
	};

	QSet<QString> listed;
	for (int row = ui->active_games->topLevelItemCount() - 1; row >= 0; --row) {
		QTreeWidgetItem *item = ui->active_games->topLevelItem(row);
		if (!item || item->data(0, Qt::UserRole + 1).toString() != "backgammon") continue;
		const QString key = item->data(0, Qt::UserRole).toString();
		if (!matches.contains(key)) {
			delete ui->active_games->takeTopLevelItem(row);   // the match is over
			continue;
		}
		fill(item, matches.value(key));
		listed.insert(key);
	}
	for (auto it = matches.constBegin(); it != matches.constEnd(); ++it) {
		if (listed.contains(it.key())) continue;
		QTreeWidgetItem *item = new QTreeWidgetItem(ui->active_games);
		item->setData(0, Qt::UserRole, it.key());
		item->setData(0, Qt::UserRole + 1, "backgammon");
		item->setData(0, Qt::UserRole + 2, QString::fromStdString(it.value().peer.toStdString()));
		fill(item, it.value());
	}
}


NEMainpage::~NEMainpage()
{
	if (mSaveLayoutTimer) mSaveLayoutTimer->stop();
	saveLayoutSettingsNow();
	if (rsEvents) {
		if (mEventHandlerId_identity != 0)
			rsEvents->unregisterEventsHandler(mEventHandlerId_identity);
		if (mEventHandlerId_chat != 0)
			rsEvents->unregisterEventsHandler(mEventHandlerId_chat);
	}
	mGameSessions->closeAll();
	delete ui;
}

UserNotify *NEMainpage::createUserNotify(QObject *parent)
{
	return new RetroChessUserNotify(this, parent);
}

namespace
{
const ChatLobbyId OFFICIAL_RETROCHESS_LOBBY_ID = 0x0174BD3E49231CDAULL;
}

void NEMainpage::autoJoinOfficialLobby()
{
	if (!rsChats || !rsIdentity) {
		setOfficialLobbyTabVisible(false);
		return;
	}

	std::list<ChatLobbyId> subscribedLobbies;
	rsChats->getChatLobbyList(subscribedLobbies);
	if (std::find(subscribedLobbies.begin(), subscribedLobbies.end(),
	              OFFICIAL_RETROCHESS_LOBBY_ID) != subscribedLobbies.end()) {
        // The setter emits CHAT_LOBBY_LIST_CHANGED even if already enabled.
        // Writing it unconditionally creates an endless queued GUI event loop.
        if (!rsChats->getLobbyAutoSubscribe(OFFICIAL_RETROCHESS_LOBBY_ID))
            rsChats->setLobbyAutoSubscribe(OFFICIAL_RETROCHESS_LOBBY_ID, true);
		ui->officialLobbyStatus->setText(tr("Connected to the official RetroChess lobby."));
		showOfficialLobby();
		setOfficialLobbyTabVisible(true);
		return;
	}

	std::vector<VisibleChatLobbyRecord> visibleLobbies;
	rsChats->getListOfNearbyChatLobbies(visibleLobbies);
	bool found = false;
	for (const VisibleChatLobbyRecord &lobby : visibleLobbies)
		if (lobby.lobby_id == OFFICIAL_RETROCHESS_LOBBY_ID) {
			found = true;
			break;
		}

	if (!found) {
		ui->officialLobbyStatus->setText(
		        tr("Searching for official lobby 0174BD3E49231CDA…"));
		setOfficialLobbyTabVisible(false);
		return;
	}

	RsGxsId joinIdentity;
	rsChats->getDefaultIdentityForChatLobby(joinIdentity);
	RsIdentityDetails details;
	if (joinIdentity.isNull() || !rsIdentity->getIdDetails(joinIdentity, details)
	    || !(details.mFlags & RS_IDENTITY_FLAGS_PGP_LINKED)) {
		std::list<RsGxsId> ownIds;
		rsIdentity->getOwnIds(ownIds);
		for (const RsGxsId &id : ownIds)
			if (rsIdentity->getIdDetails(id, details)
			    && (details.mFlags & RS_IDENTITY_FLAGS_PGP_LINKED)) {
				joinIdentity = id;
				break;
			}
	}

	if (joinIdentity.isNull() || !(details.mFlags & RS_IDENTITY_FLAGS_PGP_LINKED)) {
		ui->officialLobbyStatus->setText(
		        tr("A PGP-linked GXS identity is required to join this lobby."));
		setOfficialLobbyTabVisible(false);
		return;
	}

	if (rsChats->joinVisibleChatLobby(OFFICIAL_RETROCHESS_LOBBY_ID, joinIdentity)) {
        // The setter emits CHAT_LOBBY_LIST_CHANGED even if already enabled.
        // Writing it unconditionally creates an endless queued GUI event loop.
        if (!rsChats->getLobbyAutoSubscribe(OFFICIAL_RETROCHESS_LOBBY_ID))
            rsChats->setLobbyAutoSubscribe(OFFICIAL_RETROCHESS_LOBBY_ID, true);
		ui->officialLobbyStatus->setText(tr("Connected to the official RetroChess lobby."));
		showOfficialLobby();
		setOfficialLobbyTabVisible(true);
	} else {
		ui->officialLobbyStatus->setText(tr("The official lobby was found, but joining failed. Retrying…"));
		setOfficialLobbyTabVisible(false);
	}
}

void NEMainpage::showOfficialLobby()
{
	if (mOfficialLobbyDialog)
		return;

	mOfficialLobbyDialog = ChatDialog::getChat(
	        ChatId(OFFICIAL_RETROCHESS_LOBBY_ID), RsChatFlags::RS_CHAT_OPEN);
	if (!mOfficialLobbyDialog) {
		ui->officialLobbyStatus->setText(tr("The official lobby could not be opened."));
		return;
	}

	mOfficialLobbyDialog->setParent(ui->embeddedLobbyContainer);
	ui->embeddedLobbyLayout->addWidget(mOfficialLobbyDialog);
	mOfficialLobbyDialog->addToParent(ui->embeddedLobbyContainer);
	mOfficialLobbyDialog->show();
	connect(mOfficialLobbyDialog->getChatWidget(), SIGNAL(newMessage(ChatWidget*)),
	        this, SLOT(officialLobbyNewMessage(ChatWidget*)), Qt::UniqueConnection);
	ui->officialLobbyTitle->hide();
	ui->officialLobbyDescription->hide();
	ui->officialLobbyStatus->hide();
	ui->officialLobbyTopSpacer->changeSize(0, 0, QSizePolicy::Minimum, QSizePolicy::Minimum);
	ui->officialLobbyBottomSpacer->changeSize(0, 0, QSizePolicy::Minimum, QSizePolicy::Minimum);
}

void NEMainpage::setOfficialLobbyTabVisible(bool visible)
{
	const int tabIndex = ui->tabWidget->indexOf(ui->tab);
	if (!visible) {
		if (tabIndex != -1) {
			const bool wasCurrent = (ui->tabWidget->currentWidget() == ui->tab);
			ui->tabWidget->removeTab(tabIndex);
			if (wasCurrent || ui->tabWidget->currentIndex() == -1) {
				ui->tabWidget->setCurrentWidget(ui->availablePlayersTab);
			}
		}
	} else {
		if (tabIndex == -1) {
			QWidget *current = ui->tabWidget->currentWidget();
			ui->tabWidget->insertTab(0, ui->tab, tr("Chess Room"));
			if (current && current != ui->tab) {
				ui->tabWidget->setCurrentWidget(current);
			}
		}
	}
}

void NEMainpage::officialLobbyNewMessage(ChatWidget *)
{
	if (isVisible())
		return;
	++mLobbyUnreadCount;
	emit lobbyUnreadCountChanged();
}

void NEMainpage::refreshLeaderboard()
{
	mLeaderboard->populate(mLeaderboardTable);
	if (mBackgammonLeaderboard)
		mBackgammonLeaderboard->populate(ui->backgammonLeaderboardTable);
	if (ui->leaderboardGameCombo->currentIndex() == 1)
		mLeaderboardInfo->setText(
		        tr("FIBS ratings for Backgammon and Long Nardy matches, synchronized via GXS tunnels. "
		           "Longer matches count more. A match counts after both players exchange matching signed receipts."));
	else
		mLeaderboardInfo->setText(
		        tr("Standard Glicko-2 ratings synchronized via GXS tunnels. Games count after both players exchange matching signed receipts."));
	refreshAvailablePlayers();
}

void NEMainpage::showEvent(QShowEvent *event)
{
	if (mLobbyUnreadCount) {
		mLobbyUnreadCount = 0;
		emit lobbyUnreadCountChanged();
	}
	MainPage::showEvent(event);
	if (mIdentityRefreshTimer) mIdentityRefreshTimer->stop();
	if (mIdentityRefreshPending) {
		mIdentityRefreshPending = false;
		refreshGameHistory();
	}
	refreshAvailablePlayers();
	refreshLeaderboard();
	autoJoinOfficialLobby();
}

void NEMainpage::chessStart(const RsPeerId &peer_id)
{
	// This signal is emitted on the participant who accepted the invitation.
	// The participant is Black; the inviter is White.
	create_chess_window(peer_id.toStdString(), 1);
}

void NEMainpage::chessStartGxs(const RsGxsId &gxs_id)
{
	// Use the negotiated side, with White as the legacy default.
	create_chess_window_gxs(gxs_id, rsRetroChess->gameSideForPeer(gxs_id, 0));
}

void NEMainpage::chessStartGxsAsBlack(const RsGxsId &gxs_id)
{
	// Lobby creators choose their side when accepting a join request.
	create_chess_window_gxs(gxs_id, rsRetroChess->gameSideForPeer(gxs_id, 1));
}

namespace
{
class ChessGameHistoryItem : public QTreeWidgetItem
{
public:
	explicit ChessGameHistoryItem()
	    : QTreeWidgetItem(), m_movesCount(0)
	{}

	QDateTime m_endedAt;
	int m_movesCount;

	bool operator<(const QTreeWidgetItem &other) const override
	{
		int column = 0;
		if (treeWidget()) {
			column = treeWidget()->sortColumn();
			if (column < 0 && treeWidget()->header())
				column = treeWidget()->header()->sortIndicatorSection();
		}
		if (column < 0) column = 0;

		const auto *otherItem = dynamic_cast<const ChessGameHistoryItem*>(&other);
		if (otherItem) {
			if (column == 0) {
				if (m_endedAt.isValid() && otherItem->m_endedAt.isValid()) {
					if (m_endedAt != otherItem->m_endedAt)
						return m_endedAt < otherItem->m_endedAt;
				} else if (m_endedAt.isValid() != otherItem->m_endedAt.isValid()) {
					return !m_endedAt.isValid();
				}
			} else if (column == 5) {
				if (m_movesCount != otherItem->m_movesCount)
					return m_movesCount < otherItem->m_movesCount;
				if (m_endedAt != otherItem->m_endedAt)
					return m_endedAt < otherItem->m_endedAt;
			} else if (column == 4) {
				if (m_endedAt != otherItem->m_endedAt)
					return m_endedAt < otherItem->m_endedAt;
			}
		}

		return text(column).localeAwareCompare(other.text(column)) < 0;
	}
};

}

void NEMainpage::chessInviteReceivedGxs(const RsGxsId &gxs_id)
{
	Q_UNUSED(gxs_id);
	refreshAvailablePlayers();
}

void NEMainpage::chessTunnelClosed(const RsGxsId &gxs_id)
{
	Q_UNUSED(gxs_id);
	refreshAvailablePlayers();
}

unsigned int NEMainpage::incomingInviteCount() const
{
	unsigned int count = 0;
	if (ui && ui->availablePlayers) {
		for (int i = 0; i < ui->availablePlayers->topLevelItemCount(); ++i) {
			QTreeWidgetItem *item = ui->availablePlayers->topLevelItem(i);
			// Column 9 holds the "incoming invitation" flag; column 7 is "last seen".
			if (item && item->data(9, Qt::UserRole).toInt() == 1) {
				++count;
			}
		}
	}
	return count;
}

void NEMainpage::chessMoveGxs(const RsGxsId &gxs_id, int col, int row, int count)
{
	mGameSessions->routeMove(
	        QString::fromStdString(gxs_id.toStdString()), col, row, count);
}

void NEMainpage::chessPlayerLeftGxs(const RsGxsId &gxs_id)
{
	mGameSessions->routePlayerLeft(
	        QString::fromStdString(gxs_id.toStdString()));
}

void NEMainpage::removeActiveGame(QString gameId)
{
	mGameSessions->unregisterGame(gameId);
}

void NEMainpage::removeActiveGameListing(QString gameId)
{
    updateLobbyGameButton();
	for (int row = ui->active_games->topLevelItemCount() - 1; row >= 0; --row) {
		if (ui->active_games->topLevelItem(row)->data(0, Qt::UserRole).toString() == gameId)
			delete ui->active_games->takeTopLevelItem(row);
	}
}

void NEMainpage::requestRematchGxs(const RsGxsId &gxs_id, int localColor)
{
	rsRetroChess->startNewGameIdForPeer(gxs_id);
	if (!rsRetroChess->sendRematchGxs(gxs_id, localColor))
		return;

	const QString key = QString::fromStdString(gxs_id.toStdString());
	if (RetroChessWindow *window = mGameSessions->game(key)) {
		window->m_rematchRequested = true;
		window->showGameStatus(tr("Waiting for opponent to accept rematch"));
	}
}

void NEMainpage::chessRematchGxs(const RsGxsId &gxs_id, int remoteColor)
{
	const QString key = QString::fromStdString(gxs_id.toStdString());
	if (!mGameSessions->contains(key)) {
		rsRetroChess->sendGameActionGxs(gxs_id, "rematch_decline");
		return;
	}
	QPointer<RetroChessWindow> window = mGameSessions->game(key);
	const bool alreadyRequested = window->m_rematchRequested;
	if (!alreadyRequested && QMessageBox::question(
	        window, tr("Rematch"), tr("Your opponent requests a rematch. Accept?")) != QMessageBox::Yes) {
		rsRetroChess->sendGameActionGxs(gxs_id, "rematch_decline");
		return;
	}
	// The question box spins a nested event loop: other network slots run
	// meanwhile and may have destroyed the window (e.g. a concurrent rematch
	// or close). Never touch it again without checking.
	if (!window)
		return;
	if (!alreadyRequested)
		rsRetroChess->sendRematchGxs(gxs_id, window->m_localplayer_turn);
	window->closeForRematch();
	// Rematch packets carry the opponent's OLD board color (0 Black, 1 White).
	// Take that color, converting to the window's player id (0 White, 1 Black).
	create_chess_window_gxs(gxs_id, remoteColor == 0 ? 1 : 0);
}

void NEMainpage::chessGameActionGxs(const RsGxsId &gxs_id, QString action)
{
	mGameSessions->routeAction(
	        QString::fromStdString(gxs_id.toStdString()), action);
}

void NEMainpage::watchSelectedActiveGame()
{
	QTreeWidgetItem *item = ui->active_games->currentItem();
	if (!item || item->data(0, Qt::UserRole + 1).toString() != "contact") return;
	const QString gameKey = item->data(0, Qt::UserRole).toString();
	const QString idA = item->data(0, Qt::UserRole + 2).toString();
	const QString idB = item->data(0, Qt::UserRole + 3).toString();

	if (mSpectatorWindows.contains(gameKey) && mSpectatorWindows[gameKey]) {
		mSpectatorWindows[gameKey]->raise();
		mSpectatorWindows[gameKey]->activateWindow();
		return;
	}

	if (!rsRetroChess) return;

	// Check active tunnels first
	QString activePeerId;
	const auto activeTunnels = rsRetroChess->activeGxsTunnels();
	for (const auto &peer : activeTunnels) {
		if (peer.toStdString() == idA.toStdString()) {
			activePeerId = idA; break;
		} else if (peer.toStdString() == idB.toStdString()) {
			activePeerId = idB; break;
		}
	}

	bool aIsContact = false;
	bool bIsContact = false;
	for (const auto &p : rsRetroChess->availableChessPeers()) {
		if (p.endpointId == idA && p.savedContact) aIsContact = true;
		if (p.endpointId == idB) bIsContact = true;
	}

	if (!activePeerId.isEmpty()) {
		rsRetroChess->sendWatchRequestGxs(RsGxsId(activePeerId.toStdString()), gameKey);
	} else if (aIsContact) {
		rsRetroChess->sendWatchRequestGxs(RsGxsId(idA.toStdString()), gameKey);
	} else if (bIsContact) {
		rsRetroChess->sendWatchRequestGxs(RsGxsId(idB.toStdString()), gameKey);
	} else {
		rsRetroChess->sendWatchRequestGxs(RsGxsId(idA.toStdString()), gameKey);
	}

	const QString nameA = item->data(0, Qt::UserRole + 4).toString();
	const QString nameB = item->data(0, Qt::UserRole + 5).toString();
	std::cout << "Chess: Sent watch request to host for game between "
	          << nameA.toStdString() << " and " << nameB.toStdString() << std::endl;
}

void NEMainpage::chessWatchState(const RsGxsId &hostId, const QString &gameKey,
                                 const QString &whiteId, const QString &whiteName,
                                 const QString &blackId, const QString &blackName,
                                 const QString &fen, int sequence,
                                 int lastFrom, int lastTo,
                                 const QStringList &moves)
{
	std::cout << "Chess: NEMainpage::chessWatchState opening/updating spectator window for gameKey "
	          << gameKey.toStdString() << " (FEN=" << fen.toStdString()
	          << ", lastMove=" << lastFrom << "->" << lastTo
	          << ", movesCount=" << moves.size() << ")" << std::endl;

	RetroChessWindow *targetWindow = nullptr;
	if (mSpectatorWindows.contains(gameKey) && mSpectatorWindows[gameKey]) {
		targetWindow = mSpectatorWindows[gameKey];
	} else {
		for (auto it = mSpectatorWindows.begin(); it != mSpectatorWindows.end(); ++it) {
			if (it.value() && (it.key() == gameKey || it.key().contains(gameKey) || gameKey.contains(it.key())
			        || (!whiteId.isEmpty() && !blackId.isEmpty() && it.key().contains(whiteId) && it.key().contains(blackId)))) {
				targetWindow = it.value();
				break;
			}
		}
	}

	if (targetWindow) {
		// Only restore FEN if position differs. If the move was already rendered via
		// live move action, re-restoring FEN would wipe out the move table and highlight!
		if (targetWindow->sessionFen() != fen) {
			targetWindow->restoreSessionPosition(fen, sequence, moves);
			if (lastFrom >= 0 && lastTo >= 0) {
				targetWindow->setLastMove(lastFrom, lastTo);
			}
		} else if (!moves.isEmpty() && targetWindow->moveHistory().size() < moves.size()) {
			targetWindow->setMoveHistory(moves);
		}
		targetWindow->show();
		targetWindow->raise();
		targetWindow->activateWindow();
		return;
	}

	RetroChessWindow *window = new RetroChessWindow(
	        hostId, gameKey, whiteId, whiteName, blackId, blackName, nullptr);
	window->setLeaderboard(mLeaderboard);
	window->restoreSessionPosition(fen, sequence, moves);
	if (!moves.isEmpty()) {
		window->setMoveHistory(moves);
	}
	if (lastFrom >= 0 && lastTo >= 0) {
		window->setLastMove(lastFrom, lastTo);
	}
	connect(window, &RetroChessWindow::spectatorClosed, this, &NEMainpage::onSpectatorClosed);
	mSpectatorWindows[gameKey] = window;
	window->show();
	window->raise();
	window->activateWindow();
}

void NEMainpage::chessWatchAction(const RsGxsId &hostId, const QString &gameKey, const QString &action)
{
	Q_UNUSED(hostId)
	for (auto it = mSpectatorWindows.begin(); it != mSpectatorWindows.end(); ++it) {
		if (it.value() && (it.key() == gameKey || it.key().contains(gameKey) || gameKey.contains(it.key()))) {
			it.value()->applyGameAction(action, true);
			return;
		}
	}
}

void NEMainpage::chessWatchEnd(const RsGxsId &hostId, const QString &gameKey, const QString &reason)
{
	Q_UNUSED(hostId)
	for (auto it = mSpectatorWindows.begin(); it != mSpectatorWindows.end(); ++it) {
		if (it.value() && (it.key() == gameKey || it.key().contains(gameKey) || gameKey.contains(it.key()))) {
			it.value()->showSpectatorResult("*", reason);
			return;
		}
	}
}

void NEMainpage::onSpectatorClosed(const RsGxsId &hostId, const QString &gameKey)
{
	if (rsRetroChess)
		rsRetroChess->sendWatchLeaveGxs(hostId, gameKey);
	mSpectatorWindows.remove(gameKey);
}

// decode received message here
void NEMainpage::NeMsgArrived(const RsPeerId &peer_id, QString str)
{
	mGameSessions->processPeerPacket(peer_id, str);
}

void NEMainpage::chessInvitePeer(const RsPeerId &peer_id)
{
	ChatDialog::chatFriend(ChatId(peer_id));
	rsRetroChess->gotInvite(peer_id);
	mNotify->notifyChessInvite(peer_id);
}

void NEMainpage::chessAcceptedPeer(const RsPeerId &peer_id)
{
	if (!rsRetroChess->hasInviteTo(peer_id)) return;
	rsRetroChess->clearInvite(peer_id);
	create_chess_window(peer_id.toStdString(), 0);
}

void NEMainpage::chessRematchPeer(const RsPeerId &peer_id, int remoteColor)
{
	const QString key = QString::fromStdString(peer_id.toStdString());
	QPointer<RetroChessWindow> window = mGameSessions->game(key);
	QVariantMap reply;
	if (!window) {
		reply.insert("type", "game_action");
		reply.insert("action", "rematch_decline");
		rsRetroChess->qvm_msg_peer(peer_id, reply);
		return;
	}
	const bool alreadyRequested = window->m_rematchRequested;
	if (!alreadyRequested && QMessageBox::question(
	        this, tr("Rematch"), tr("Your opponent requests a rematch. Accept?"))
	        != QMessageBox::Yes) {
		reply.insert("type", "game_action");
		reply.insert("action", "rematch_decline");
		rsRetroChess->qvm_msg_peer(peer_id, reply);
		return;
	}
	if (!window) return;
	if (!alreadyRequested) {
		reply.insert("type", "chess_rematch");
		reply.insert("color", window->m_localplayer_turn);
		rsRetroChess->qvm_msg_peer(peer_id, reply);
	}
	window->closeForRematch();
	// Take the opponent's old color; board colors and window player ids are inverse.
	create_chess_window(key.toStdString(), remoteColor == 0 ? 1 : 0);
}

void NEMainpage::create_chess_window(std::string peer_id, int player_id)
{
	const QString key = QString::fromStdString(peer_id);
	if (RetroChessWindow *existing = mGameSessions->game(key)) {
		if (existing->m_flag_finished == 0) {
			// A game with this opponent is already running. Overwriting the
			// map entry would orphan the old window (it stays open but stops
			// receiving moves) — just bring it to the front instead.
			existing->raise();
			existing->activateWindow();
			return;
		}
		// Finished game: close it silently before opening the new one.
		existing->closeForRematch();
	}

	RetroChessWindow *rcw = new RetroChessWindow(peer_id, player_id);
	connect(rcw, SIGNAL(rematchRequestedPeer(QString,int)),
	        this, SLOT(requestRematchPeer(QString,int)));
	connect(rcw, SIGNAL(gameClosed(QString)), this, SLOT(removeActiveGame(QString)));
	connect(rcw, SIGNAL(gameEnded(QString)), this, SLOT(removeActiveGameListing(QString)));
	connect(rcw, SIGNAL(gameReadyForHistory()), this, SLOT(archiveFinishedGame()));
	rcw->show();

	mGameSessions->registerGame(
	        key, RetroChessSessionService::PeerEndpoint, rcw);
	RsRetroChessGameSession session;
	session.endpointId = key;
	session.localColor = player_id;
	session.fen = rcw->sessionFen();
	session.lastFromTile = rcw->lastMoveFrom();
	session.lastToTile = rcw->lastMoveTo();
	session.moveHistory = rcw->moveHistory();
	session.gameId = rcw->mGameId;
	rsRetroChess->registerGameSession(session);
	connect(rcw, &RetroChessWindow::sessionStateChanged, this,
	        [key](const QString &fen, uint32_t sequence, int fromTile, int toTile, const QStringList &moves) {
		rsRetroChess->updateGameSession(key, fen, sequence, fromTile, toTile, moves);
	});
}

void NEMainpage::requestRematchPeer(QString peerId, int localColor)
{
	QVariantMap map;
	map.insert("type", "chess_rematch");
	map.insert("color", localColor);
	rsRetroChess->qvm_msg_peer(RsPeerId(peerId.toStdString()), map);

	if (RetroChessWindow *window = mGameSessions->game(peerId)) {
		window->m_rematchRequested = true;
		window->showGameStatus(tr("Waiting for opponent to accept rematch"));
	}
}

void NEMainpage::create_chess_window_gxs(const RsGxsId &gxs_id, int player_id)
{
	const QString key = QString::fromStdString(gxs_id.toStdString());
    if (RetroChessWindow *existing = mGameSessions->game(key)) {
        if (existing->m_flag_finished == 0) {
            // Same as create_chess_window(): never orphan a running game.
            existing->raise();
            existing->activateWindow();
            return;
        }
        existing->closeForRematch();
    }

    // Open the window with the GXS constructor
    RetroChessWindow *win = new RetroChessWindow(gxs_id, player_id);
    win->setLeaderboard(mLeaderboard);
    ChessTimeControl tc = rsRetroChess->timeControlForPeer(gxs_id);
    if (!tc.unlimited) {
        win->setTimeControl(tc);
    }
    if (m_seekActive) {
        m_seekActive = false;
        broadcastSeek(false, ChessTimeControl{});
        m_pendingSeek = ChessTimeControl{};
        ui->createLobbyGameButton->setText(tr("Create game"));
        refreshAvailablePlayers();
    }
    connect(win, &RetroChessWindow::ratedResult, mLeaderboard, &RetroChessLeaderboard::submitResult);
    connect(win, SIGNAL(rematchRequested(RsGxsId,int)),
            this, SLOT(requestRematchGxs(RsGxsId,int)));
    connect(win, SIGNAL(gameClosed(QString)), this, SLOT(removeActiveGame(QString)));
    connect(win, SIGNAL(gameEnded(QString)), this, SLOT(removeActiveGameListing(QString)));
	connect(win, SIGNAL(gameReadyForHistory()), this, SLOT(archiveFinishedGame()));
    win->show();

    // Track the game so GXS moves can be routed to it
	mGameSessions->registerGame(
	        key, RetroChessSessionService::GxsEndpoint, win);
	RsRetroChessGameSession session;
	session.endpointId = key;
	session.gxs = true;
	session.localIdentityId = QString::fromStdString(win->mOwnGxsId.toStdString());
	session.localColor = player_id;
	session.fen = win->sessionFen();
	session.lastFromTile = win->lastMoveFrom();
	session.lastToTile = win->lastMoveTo();
	session.moveHistory = win->moveHistory();
	session.gameId = win->mGameId;
	session.timeControl = tc;
	rsRetroChess->registerGameSession(session);
	connect(win, &RetroChessWindow::sessionStateChanged, this,
	        [key](const QString &fen, uint32_t sequence, int fromTile, int toTile, const QStringList &moves) {
		rsRetroChess->updateGameSession(key, fen, sequence, fromTile, toTile, moves);
	});
}

void NEMainpage::archiveFinishedGame()
{
	RetroChessWindow *window = qobject_cast<RetroChessWindow *>(sender());
	if (!window) return;
	ChessGameHistory::addGame(window->historyRecord());
    const QString endpoint = window->mIsGxs ? QString::fromStdString(window->mGxsId.toStdString())
            : QString::fromStdString(window->mPeerId);
    rsRetroChess->unregisterGameSession(endpoint);
	refreshGameHistory();
    refreshAvailablePlayers();
}

void NEMainpage::refreshGameHistory()
{
	ui->gameHistory->setSortingEnabled(false);
	ui->gameHistory->clear();
	const QVector<ChessGameRecord> games = ChessGameHistory::games();
	for (const ChessGameRecord &game : games) {
		ChessGameHistoryItem *item = new ChessGameHistoryItem();
		item->m_endedAt = game.endedAt;
		item->m_movesCount = game.moves.size();
		item->setData(0, Qt::UserRole, game.id);
		item->setText(0, RetroChessSettings::formatDateTime(
		        game.endedAt.toLocalTime()));
		item->setText(1, game.whitePlayer);
		item->setText(2, game.blackPlayer);
		auto setGxsIdentity = [item](
		        int column, const QString &idText, const QString &storedName) {
			if (idText.isEmpty()) return;
			const RsGxsId id(idText.toStdString());
			RsIdentityDetails details;
			QPixmap pixmap;
			QString name = storedName;
			const bool detailsAvailable = rsIdentity && rsIdentity->getIdDetails(id, details);
			if (detailsAvailable) {
				if (!details.mNickname.empty())
					name = QString::fromUtf8(details.mNickname.c_str());
				if (details.mAvatar.mSize == 0
				        || !GxsIdDetails::loadPixmapFromData(
				                details.mAvatar.mData, details.mAvatar.mSize,
				                pixmap, GxsIdDetails::MEDIUM))
					pixmap = GxsIdDetails::makeDefaultIcon(id, GxsIdDetails::MEDIUM);
			} else pixmap = GxsIdDetails::makeDefaultIcon(id, GxsIdDetails::MEDIUM);
			item->setText(column, name);
			item->setData(column, Qt::UserRole, idText);
			item->setIcon(column, QIcon(pixmap));

			QPixmap tooltipPixmap;
			if (!detailsAvailable || details.mAvatar.mSize == 0
			        || !GxsIdDetails::loadPixmapFromData(
			                details.mAvatar.mData, details.mAvatar.mSize,
			                tooltipPixmap, GxsIdDetails::LARGE))
				tooltipPixmap = GxsIdDetails::makeDefaultIcon(id, GxsIdDetails::LARGE);
			QString tooltip = detailsAvailable
			        ? GxsIdDetails::getComment(details) : QString();
			if (tooltip.isEmpty())
				tooltip = tr("Identity name: %1<br/>Identity Id: %2")
				        .arg(name.toHtmlEscaped(), idText.toHtmlEscaped());
			QString embeddedImage;
			if (RsHtml::makeEmbeddedImage(
			        tooltipPixmap.scaled(
			                QSize(96, 96), Qt::KeepAspectRatio,
			                Qt::SmoothTransformation).toImage(),
			        embeddedImage, -1))
				tooltip = QString("<table><tr><td>%1</td><td>%2</td></tr></table>")
				        .arg(embeddedImage, tooltip);
			item->setToolTip(column, tooltip);
		};
		setGxsIdentity(1, game.whiteGxsId, game.whitePlayer);
		setGxsIdentity(2, game.blackGxsId, game.blackPlayer);
		if (game.whiteGxsId.isEmpty() && !game.whitePeerId.isEmpty()) {
			QPixmap avatar;
			if (AvatarDefs::getAvatarFromSslId(
			        RsPeerId(game.whitePeerId.toStdString()), avatar) && !avatar.isNull())
				item->setIcon(1, QIcon(avatar));
		}
		if (game.blackGxsId.isEmpty() && !game.blackPeerId.isEmpty()) {
			QPixmap avatar;
			if (AvatarDefs::getAvatarFromSslId(
			        RsPeerId(game.blackPeerId.toStdString()), avatar) && !avatar.isNull())
				item->setIcon(2, QIcon(avatar));
		}
		item->setText(3, game.result);
		item->setText(4, QString());
		item->setText(5, QString::number(game.moves.size()));
		item->setTextAlignment(5, Qt::AlignCenter);
		item->setToolTip(3, game.reason);
		for (int column = 0; column < ui->gameHistory->columnCount(); ++column)
			item->setSizeHint(column, QSize(32, 40));
		ui->gameHistory->addTopLevelItem(item);

		QWidget *reviewWidget = new QWidget(ui->gameHistory);
		reviewWidget->setObjectName("chessActionContainer");
		reviewWidget->setStyleSheet("QWidget#chessActionContainer { background: transparent; }");
		reviewWidget->setAutoFillBackground(false);
		QHBoxLayout *reviewLayout = new QHBoxLayout(reviewWidget);
		reviewLayout->setContentsMargins(4, 2, 4, 2);
		reviewLayout->setAlignment(Qt::AlignCenter);

		QPushButton *reviewBtn = new QPushButton(tr("Review"), reviewWidget);
		reviewBtn->setFont(ui->gameHistory->font());
		reviewBtn->setFixedHeight(24);
		reviewBtn->setCursor(Qt::PointingHandCursor);
		reviewBtn->setToolTip(tr("Review and replay this game"));

		connect(reviewBtn, &QPushButton::clicked, this, [this, item, game]() {
			ui->gameHistory->clearSelection();
			item->setSelected(true);
			ui->gameHistory->setCurrentItem(item);
			ChessGameReviewDialog *dialog = new ChessGameReviewDialog(game, this);
			dialog->show();
			dialog->raise();
			dialog->activateWindow();
		});
		reviewLayout->addWidget(reviewBtn);
		ui->gameHistory->setItemWidget(item, 4, reviewWidget);
	}
	ui->gameHistory->setSortingEnabled(true);
	int sortCol = ui->gameHistory->header()->sortIndicatorSection();
	Qt::SortOrder sortOrder = ui->gameHistory->header()->sortIndicatorOrder();
	if (sortCol < 0) {
		sortCol = 0;
		sortOrder = Qt::DescendingOrder;
	}
	ui->gameHistory->sortByColumn(sortCol, sortOrder);

	const bool hasGames = !games.isEmpty();
	ui->gameHistoryDescription->setText(hasGames
	        ? tr("Double-click a saved game to replay every position.")
	        : tr("No saved games yet. Finished and interrupted games will appear here."));
	if (hasGames) {
		ui->gameHistory->setCurrentItem(ui->gameHistory->topLevelItem(0));
	} else {
		ui->reviewGameButton->setEnabled(false);
		ui->exportGameButton->setEnabled(false);
		ui->deleteGameButton->setEnabled(false);
	}
}

bool NEMainpage::selectedHistoryGame(ChessGameRecord &selected) const
{
	QTreeWidgetItem *item = ui->gameHistory->currentItem();
	if (!item && !ui->gameHistory->selectedItems().isEmpty())
		item = ui->gameHistory->selectedItems().first();
	if (!item) return false;
	const QString id = item->data(0, Qt::UserRole).toString();
	for (const ChessGameRecord &game : ChessGameHistory::games())
		if (game.id == id) {
			selected = game;
			return true;
		}
	return false;
}

QVector<ChessGameRecord> NEMainpage::selectedHistoryGames() const
{
	QList<QTreeWidgetItem *> items = ui->gameHistory->selectedItems();
	if (items.isEmpty() && ui->gameHistory->currentItem())
		items.append(ui->gameHistory->currentItem());
	if (items.isEmpty()) return {};
	QSet<QString> selectedIds;
	for (QTreeWidgetItem *item : items)
		selectedIds.insert(item->data(0, Qt::UserRole).toString());
	QVector<ChessGameRecord> selected;
	for (const ChessGameRecord &game : ChessGameHistory::games())
		if (selectedIds.contains(game.id))
			selected.append(game);
	return selected;
}

void NEMainpage::reviewSelectedGame()
{
	ChessGameRecord game;
	if (!selectedHistoryGame(game)) return;
	ChessGameReviewDialog *dialog = new ChessGameReviewDialog(game, this);
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
}

void NEMainpage::exportSelectedGame()
{
	const QVector<ChessGameRecord> games = selectedHistoryGames();
	if (games.isEmpty()) return;

	QString defaultFileName;
	if (games.size() == 1) {
		defaultFileName = QString("%1-vs-%2.pgn")
		        .arg(games.first().whitePlayer, games.first().blackPlayer);
	} else {
		defaultFileName = QString("chess-games-%1.pgn").arg(games.size());
	}

	const QString path = QFileDialog::getSaveFileName(
	        this, tr("Export chess game"),
	        defaultFileName,
	        tr("Portable Game Notation (*.pgn)"));
	if (path.isEmpty()) return;

	QString pgnContent;
	for (const ChessGameRecord &game : games) {
		if (!pgnContent.isEmpty()) pgnContent += "\n\n";
		pgnContent += ChessGameHistory::toPgn(game);
	}

	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly)
	        || file.write(pgnContent.toUtf8()) < 0
	        || !file.commit())
		QMessageBox::warning(
		        this, tr("Export chess game"),
		        tr("The PGN file could not be saved."));
}

void NEMainpage::deleteSelectedGame()
{
	const QVector<ChessGameRecord> games = selectedHistoryGames();
	if (games.isEmpty()) return;

	if (games.size() == 1) {
		const auto &game = games.first();
		if (QMessageBox::question(
		        this, tr("Delete saved game"),
		        tr("Delete the saved game between %1 and %2?")
		                .arg(game.whitePlayer, game.blackPlayer)) != QMessageBox::Yes)
			return;
	} else {
		if (QMessageBox::question(
		        this, tr("Delete saved games"),
		        tr("Delete the %1 selected saved games?")
		                .arg(games.size())) != QMessageBox::Yes)
			return;
	}

	QStringList ids;
	ids.reserve(games.size());
	for (const ChessGameRecord &game : games)
		ids.append(game.id);

	ChessGameHistory::removeGames(ids);
	refreshGameHistory();
}

void NEMainpage::setupMenuActions()
{
	// "Settings" next to "Profile" (button and actions in NEMainpage.ui):
	// a menu with the chess and the Backgammon settings.
	QMenu *settingsMenu = new QMenu(this);
	settingsMenu->addAction(ui->actionChessSettings);
	settingsMenu->addAction(ui->actionBackgammonSettings);
	ui->settingsButton->setMenu(settingsMenu);
	connect(ui->actionBackgammonSettings, &QAction::triggered, this, [this]() {
		RetroChessBackgammon::showSettings(this);
	});
	connect(ui->actionChessSettings, &QAction::triggered, this, [this]() {
		auto *dialog = new RetroChessSettingsDialog(this);
		connect(dialog, &QDialog::accepted, this, [this]() {
			for (RetroChessWindow *window : mGameSessions->games())
				if (window) window->refreshBoardTheme();
			refreshAvailablePlayers();
			refreshLeaderboard();
			refreshGameHistory();
		});
		dialog->show();
	});

}

void NEMainpage::handleEvent_identity_main_thread(std::shared_ptr<const RsEvent> event)
{
	if (!event || event->mType != RsEventType::GXS_IDENTITY) return;
	const RsGxsIdentityEvent *idEvent = dynamic_cast<const RsGxsIdentityEvent*>(event.get());
	if (!idEvent) return;

	switch (idEvent->mIdentityEventCode) {
	case RsGxsIdentityEventCode::NEW_IDENTITY:
	case RsGxsIdentityEventCode::UPDATED_IDENTITY:
	case RsGxsIdentityEventCode::DELETED_IDENTITY:
		// Identity events come in bursts (hundreds after startup or a GXS
		// sync). Rebuild the three lists once per burst, and not at all
		// while the page is hidden: showEvent() catches up.
		mIdentityRefreshPending = true;
		if (!isVisible()) break;
		if (!mIdentityRefreshTimer) {
			mIdentityRefreshTimer = new QTimer(this);
			mIdentityRefreshTimer->setSingleShot(true);
			mIdentityRefreshTimer->setInterval(500);
			connect(mIdentityRefreshTimer, &QTimer::timeout,
			        this, &NEMainpage::refreshAfterIdentityChanges);
		}
		if (!mIdentityRefreshTimer->isActive()) mIdentityRefreshTimer->start();
		break;
	default:
		break;
	}
}

void NEMainpage::refreshAfterIdentityChanges()
{
	if (!mIdentityRefreshPending) return;
	mIdentityRefreshPending = false;
	refreshLeaderboard(); // also refreshes the player lists
	refreshGameHistory();
}

void NEMainpage::handleEvent_chat_main_thread(std::shared_ptr<const RsEvent> event)
{
	if (!event || event->mType != RsEventType::CHAT_SERVICE) return;
	const RsChatLobbyEvent *lobbyEvent = dynamic_cast<const RsChatLobbyEvent*>(event.get());
	if (!lobbyEvent) return;

	switch (lobbyEvent->mEventCode) {
	case RsChatLobbyEventCode::CHAT_LOBBY_LIST_CHANGED:
	case RsChatLobbyEventCode::CHAT_LOBBY_INVITE_RECEIVED:
		autoJoinOfficialLobby();
		break;
	default:
		break;
	}
}

void NEMainpage::saveContactsToSettings()
{
	QStringList ids;
	const auto peers = rsRetroChess->availableChessPeers();
	for (const auto &peer : peers) {
		if (peer.savedContact) ids << peer.endpointId;
	}
	Settings->setValueToGroup("RetroChess", "SavedChessContacts", ids);
	Settings->sync();
}

void NEMainpage::filterSavedContacts()
{
	if (!ui || !ui->savedContacts) return;
	const QString contactQuery = ui->contactSearchEdit ? ui->contactSearchEdit->text().trimmed() : QString();
	const bool onlyOnline = ui->showOnlineplayersButton && ui->showOnlineplayersButton->isChecked();

	for (int i = 0; i < ui->savedContacts->topLevelItemCount(); ++i) {
		QTreeWidgetItem *item = ui->savedContacts->topLevelItem(i);
		if (!item) continue;
		const bool matchQuery = contactQuery.isEmpty()
		        || item->text(0).contains(contactQuery, Qt::CaseInsensitive)
		        || item->data(0, Qt::UserRole).toString().contains(contactQuery, Qt::CaseInsensitive);
		const QString status = item->data(1, Qt::UserRole + 1).toString();
		const bool isOnline = (status == "available" || status == "playing" || status == "busy");
		const bool match = matchQuery && (!onlyOnline || isOnline);
		item->setHidden(!match);
	}
}

void NEMainpage::loadLayoutSettings()
{
	ui->savedContacts->header()->setSectionResizeMode(QHeaderView::Interactive);
	ui->savedContacts->header()->setStretchLastSection(false);

	const QByteArray savedHeader = Settings->valueFromGroup("RetroChess", "SavedContactsHeaderState", QByteArray()).toByteArray();
	bool restoredSaved = false;
	if (!savedHeader.isEmpty()) {
		restoredSaved = ui->savedContacts->header()->restoreState(savedHeader);
	}
	if (!restoredSaved) {
		const QVariantList savedWidths = Settings->valueFromGroup("RetroChess", "SavedContactsColumnWidths", QVariantList()).toList();
		if (savedWidths.size() == ui->savedContacts->columnCount()) {
			for (int col = 0; col < savedWidths.size(); ++col) {
				ui->savedContacts->setColumnWidth(col, savedWidths[col].toInt());
			}
		} else {
			ui->savedContacts->setColumnWidth(0, 150);
			ui->savedContacts->setColumnWidth(1, 130);
			ui->savedContacts->setColumnWidth(2, 140);
		}
	}

	int savedSortCol = Settings->valueFromGroup("RetroChess", "SavedContacts_SortColumn", -1).toInt();
	int savedSortOrder = Settings->valueFromGroup("RetroChess", "SavedContacts_SortOrder", -1).toInt();
	if (savedSortCol < 0 || savedSortCol >= ui->savedContacts->columnCount()) {
		savedSortCol = restoredSaved ? ui->savedContacts->header()->sortIndicatorSection() : 0;
		savedSortOrder = restoredSaved ? static_cast<int>(ui->savedContacts->header()->sortIndicatorOrder()) : static_cast<int>(Qt::AscendingOrder);
	}
	if (savedSortCol < 0 || savedSortCol >= ui->savedContacts->columnCount()) savedSortCol = 0;
	if (savedSortOrder != Qt::AscendingOrder && savedSortOrder != Qt::DescendingOrder) savedSortOrder = Qt::AscendingOrder;
	ui->savedContacts->header()->setSortIndicator(savedSortCol, static_cast<Qt::SortOrder>(savedSortOrder));
	ui->savedContacts->sortItems(savedSortCol, static_cast<Qt::SortOrder>(savedSortOrder));

	ui->savedContacts->setColumnHidden(1, false);
	const bool hideLastSeen = Settings->valueFromGroup("RetroChess", "SavedContacts_HideLastSeen", false).toBool();
	ui->savedContacts->setColumnHidden(2, hideLastSeen);
	if (ui->savedContacts->columnWidth(1) < 125) {
		ui->savedContacts->setColumnWidth(1, 130);
	}
	if (!hideLastSeen && ui->savedContacts->columnWidth(2) < 120) {
		ui->savedContacts->setColumnWidth(2, 140);
	}

	const bool hideHeader = Settings->valueFromGroup("RetroChess", "SavedContacts_HideHeader", false).toBool();
	ui->savedContacts->header()->setHidden(hideHeader);

	int columnsTotal = ui->savedContacts->columnWidth(0) + ui->savedContacts->columnWidth(1);
	if (!hideLastSeen) {
		columnsTotal += ui->savedContacts->columnWidth(2);
	}
	const int idealLeftWidth = columnsTotal + 24;

	ui->playersSplitter->setChildrenCollapsible(false);
	ui->playersSplitter->setStretchFactor(0, 0);
	ui->playersSplitter->setStretchFactor(1, 1);

	const QByteArray splitterState = Settings->valueFromGroup("RetroChess", "PlayersSplitterState", QByteArray()).toByteArray();
	bool restoredSplitter = false;
	if (!splitterState.isEmpty()) {
		restoredSplitter = ui->playersSplitter->restoreState(splitterState);
	}
	const QList<int> splitterSizes = ui->playersSplitter->sizes();
	if (!restoredSplitter || splitterSizes.size() < 2
	        || splitterSizes[0] > (idealLeftWidth + 30)
	        || splitterSizes[0] < (idealLeftWidth - 40)) {
		const int rightWidth = (splitterSizes.size() >= 2 && splitterSizes[1] > 200) ? splitterSizes[1] : 600;
		ui->playersSplitter->setSizes({idealLeftWidth, rightWidth});
	}

	if (QSplitterHandle *handle = ui->playersSplitter->handle(1)) {
		handle->installEventFilter(this);
	}

	ui->availablePlayers->header()->setSectionResizeMode(QHeaderView::Interactive);
	ui->availablePlayers->header()->setStretchLastSection(false);

	const QByteArray availableHeader = Settings->valueFromGroup("RetroChess", "AvailablePlayersHeaderState", QByteArray()).toByteArray();
	bool restoredAvailable = false;
	const QVariantList availableWidths = Settings->valueFromGroup("RetroChess", "AvailablePlayersColumnWidths", QVariantList()).toList();
	if (!availableHeader.isEmpty() && availableWidths.size() == ui->availablePlayers->columnCount()) {
		restoredAvailable = ui->availablePlayers->header()->restoreState(availableHeader);
	}
	if (!restoredAvailable) {
		if (availableWidths.size() == ui->availablePlayers->columnCount()) {
			for (int col = 0; col < availableWidths.size(); ++col) {
				ui->availablePlayers->setColumnWidth(col, availableWidths[col].toInt());
			}
		} else {
			ui->availablePlayers->setColumnWidth(0, 180);
			ui->availablePlayers->setColumnWidth(1, 130);
			ui->availablePlayers->setColumnWidth(2, 120);
			ui->availablePlayers->setColumnWidth(3, 75);
			ui->availablePlayers->setColumnWidth(4, 75);
			ui->availablePlayers->setColumnWidth(5, 70);
			ui->availablePlayers->setColumnWidth(6, 60);
			ui->availablePlayers->setColumnWidth(7, 120);
			ui->availablePlayers->setColumnWidth(8, 100);
			ui->availablePlayers->setColumnWidth(9, 85);
		}
	}
	if (ui->availablePlayers->columnWidth(1) < 130) ui->availablePlayers->setColumnWidth(1, 130);
	if (ui->availablePlayers->columnWidth(2) < 120) ui->availablePlayers->setColumnWidth(2, 120);

	// Display Rating, RD, Time, Mode after Action, including for saved layouts.
	// Move header sections so data, widths and saved sorting retain their logical columns.
	QHeaderView *availablePlayersHeader = ui->availablePlayers->header();
	const int detailColumns[] = {5, 6, 3, 4};
	for (int i = 0; i < 4; ++i)
		availablePlayersHeader->moveSection(availablePlayersHeader->visualIndex(detailColumns[i]), 3 + i);

	int availSortCol = Settings->valueFromGroup("RetroChess", "AvailablePlayers_SortColumn", -1).toInt();
	int availSortOrder = Settings->valueFromGroup("RetroChess", "AvailablePlayers_SortOrder", -1).toInt();
	if (availSortCol < 0 || availSortCol >= ui->availablePlayers->columnCount()) {
		availSortCol = restoredAvailable ? ui->availablePlayers->header()->sortIndicatorSection() : 1;
		availSortOrder = restoredAvailable ? static_cast<int>(ui->availablePlayers->header()->sortIndicatorOrder()) : static_cast<int>(Qt::AscendingOrder);
	}
	if (availSortCol < 0 || availSortCol >= ui->availablePlayers->columnCount()) availSortCol = 1;
	if (availSortOrder != Qt::AscendingOrder && availSortOrder != Qt::DescendingOrder) availSortOrder = Qt::AscendingOrder;
	ui->availablePlayers->header()->setSortIndicator(availSortCol, static_cast<Qt::SortOrder>(availSortOrder));
	ui->availablePlayers->sortItems(availSortCol, static_cast<Qt::SortOrder>(availSortOrder));

	const bool onlyOnline = Settings->valueFromGroup("RetroChess", "ShowOnlyOnlineContacts", false).toBool();
	ui->showOnlineplayersButton->setChecked(onlyOnline);
	ui->showOnlineplayersButton->setToolTip(onlyOnline
	        ? tr("Show all chess players")
	        : tr("Show only online chess players"));

	ui->active_games->header()->setSectionResizeMode(QHeaderView::Interactive);
	ui->active_games->header()->setStretchLastSection(false);

	const QByteArray activeGamesHeader = Settings->valueFromGroup("RetroChess", "ActiveGamesHeaderState", QByteArray()).toByteArray();
	bool restoredActiveGames = false;
	const QVariantList activeGamesWidths = Settings->valueFromGroup("RetroChess", "ActiveGamesColumnWidths", QVariantList()).toList();
	if (!activeGamesHeader.isEmpty() && activeGamesWidths.size() == ui->active_games->columnCount()) {
		restoredActiveGames = ui->active_games->header()->restoreState(activeGamesHeader);
	}
	if (!restoredActiveGames) {
		if (activeGamesWidths.size() == ui->active_games->columnCount()) {
			for (int col = 0; col < activeGamesWidths.size(); ++col) {
				ui->active_games->setColumnWidth(col, activeGamesWidths[col].toInt());
			}
		} else {
			ui->active_games->setColumnWidth(0, 290);
			ui->active_games->setColumnWidth(1, 130);
			ui->active_games->setColumnWidth(2, 360);
		}
	}

	int activeSortCol = Settings->valueFromGroup("RetroChess", "ActiveGames_SortColumn", -1).toInt();
	int activeSortOrder = Settings->valueFromGroup("RetroChess", "ActiveGames_SortOrder", -1).toInt();
	if (activeSortCol >= 0 && activeSortCol < ui->active_games->columnCount()) {
		if (activeSortOrder != Qt::AscendingOrder && activeSortOrder != Qt::DescendingOrder) activeSortOrder = Qt::AscendingOrder;
		ui->active_games->header()->setSortIndicator(activeSortCol, static_cast<Qt::SortOrder>(activeSortOrder));
		ui->active_games->sortItems(activeSortCol, static_cast<Qt::SortOrder>(activeSortOrder));
	}

	ui->leaderboardTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
	const QByteArray leaderboardHeader = Settings->valueFromGroup("RetroChess", "LeaderboardHeaderState", QByteArray()).toByteArray();
	if (!leaderboardHeader.isEmpty()) {
		ui->leaderboardTable->horizontalHeader()->restoreState(leaderboardHeader);
	}
	int lbSortCol = Settings->valueFromGroup("RetroChess", "Leaderboard_SortColumn", -1).toInt();
	int lbSortOrder = Settings->valueFromGroup("RetroChess", "Leaderboard_SortOrder", -1).toInt();
	if (lbSortCol >= 0 && lbSortCol < ui->leaderboardTable->columnCount()) {
		if (lbSortOrder != Qt::AscendingOrder && lbSortOrder != Qt::DescendingOrder) lbSortOrder = Qt::DescendingOrder;
		ui->leaderboardTable->horizontalHeader()->setSortIndicator(lbSortCol, static_cast<Qt::SortOrder>(lbSortOrder));
	} else if (leaderboardHeader.isEmpty()) {
		ui->leaderboardTable->horizontalHeader()->setSortIndicator(2, Qt::DescendingOrder);
	}

	for (QHeaderView *hdr : {ui->savedContacts->header(), ui->availablePlayers->header(),
	                         ui->active_games->header(), ui->leaderboardTable->horizontalHeader()}) {
		connect(hdr, &QHeaderView::sectionResized, this, &NEMainpage::saveLayoutSettings);
		connect(hdr, &QHeaderView::sectionMoved, this, &NEMainpage::saveLayoutSettings);
		connect(hdr, &QHeaderView::sortIndicatorChanged, this, &NEMainpage::saveLayoutSettings);
	}
	connect(ui->playersSplitter, &QSplitter::splitterMoved,
	        this, &NEMainpage::saveLayoutSettings);
}

// Header signals fire once per column on every programmatic resize (e.g. the
// leaderboard repopulating on each GXS identity event), so coalesce them into
// one delayed write instead of rewriting the settings file each time.
void NEMainpage::saveLayoutSettings()
{
	if (!mSaveLayoutTimer) {
		mSaveLayoutTimer = new QTimer(this);
		mSaveLayoutTimer->setSingleShot(true);
		mSaveLayoutTimer->setInterval(1000);
		connect(mSaveLayoutTimer, &QTimer::timeout, this, &NEMainpage::saveLayoutSettingsNow);
	}
	mSaveLayoutTimer->start();
}

void NEMainpage::saveLayoutSettingsNow()
{
	Settings->setValueToGroup("RetroChess", "PlayersSplitterState", ui->playersSplitter->saveState());

	Settings->setValueToGroup("RetroChess", "SavedContactsHeaderState", ui->savedContacts->header()->saveState());
	Settings->setValueToGroup("RetroChess", "SavedContacts_SortColumn", ui->savedContacts->header()->sortIndicatorSection());
	Settings->setValueToGroup("RetroChess", "SavedContacts_SortOrder", static_cast<int>(ui->savedContacts->header()->sortIndicatorOrder()));

	Settings->setValueToGroup("RetroChess", "AvailablePlayersHeaderState", ui->availablePlayers->header()->saveState());
	Settings->setValueToGroup("RetroChess", "AvailablePlayers_SortColumn", ui->availablePlayers->header()->sortIndicatorSection());
	Settings->setValueToGroup("RetroChess", "AvailablePlayers_SortOrder", static_cast<int>(ui->availablePlayers->header()->sortIndicatorOrder()));

	Settings->setValueToGroup("RetroChess", "ActiveGamesHeaderState", ui->active_games->header()->saveState());
	Settings->setValueToGroup("RetroChess", "ActiveGames_SortColumn", ui->active_games->header()->sortIndicatorSection());
	Settings->setValueToGroup("RetroChess", "ActiveGames_SortOrder", static_cast<int>(ui->active_games->header()->sortIndicatorOrder()));

	Settings->setValueToGroup("RetroChess", "LeaderboardHeaderState", ui->leaderboardTable->horizontalHeader()->saveState());
	Settings->setValueToGroup("RetroChess", "Leaderboard_SortColumn", ui->leaderboardTable->horizontalHeader()->sortIndicatorSection());
	Settings->setValueToGroup("RetroChess", "Leaderboard_SortOrder", static_cast<int>(ui->leaderboardTable->horizontalHeader()->sortIndicatorOrder()));

	Settings->setValueToGroup("RetroChess", "GameHistoryHeaderState", ui->gameHistory->header()->saveState());
	Settings->setValueToGroup("RetroChess", "GameHistory_SortColumn", ui->gameHistory->header()->sortIndicatorSection());
	Settings->setValueToGroup("RetroChess", "GameHistory_SortOrder", static_cast<int>(ui->gameHistory->header()->sortIndicatorOrder()));

	Settings->setValueToGroup("RetroChess", "ShowOnlyOnlineContacts", ui->showOnlineplayersButton->isChecked());
	Settings->setValueToGroup("RetroChess", "SavedContacts_HideLastSeen", ui->savedContacts->isColumnHidden(2));
	Settings->setValueToGroup("RetroChess", "SavedContacts_HideHeader", ui->savedContacts->header()->isHidden());

	QVariantList savedWidths;
	for (int col = 0; col < ui->savedContacts->columnCount(); ++col) {
		savedWidths.append(ui->savedContacts->columnWidth(col));
	}
	Settings->setValueToGroup("RetroChess", "SavedContactsColumnWidths", savedWidths);

	QVariantList availableWidths;
	for (int col = 0; col < ui->availablePlayers->columnCount(); ++col) {
		availableWidths.append(ui->availablePlayers->columnWidth(col));
	}
	Settings->setValueToGroup("RetroChess", "AvailablePlayersColumnWidths", availableWidths);

	QVariantList activeGamesWidths;
	for (int col = 0; col < ui->active_games->columnCount(); ++col) {
		activeGamesWidths.append(ui->active_games->columnWidth(col));
	}
	Settings->setValueToGroup("RetroChess", "ActiveGamesColumnWidths", activeGamesWidths);
}

QMenu *NEMainpage::createSavedContactsContextMenu(QMenu *contextMenu)
{
	if (!contextMenu) {
		contextMenu = new QMenu(this);
	} else if (!contextMenu->isEmpty()) {
		contextMenu->addSeparator();
	}

	QFrame *widget = new QFrame(contextMenu);
	widget->setObjectName("gradFrame");

	QHBoxLayout *hbox = new QHBoxLayout(widget);
	hbox->setContentsMargins(6, 2, 6, 2);
	hbox->setSpacing(6);

	QLabel *iconLabel = new QLabel(widget);
	iconLabel->setObjectName("trans_Icon");
	QPixmap pix(":/icons/png/options2.png");
	if (pix.isNull()) {
		pix = QPixmap(":/icons/settings.png");
	}
	if (!pix.isNull()) {
		pix = pix.scaledToHeight(QFontMetricsF(iconLabel->font()).height() * 1.5, Qt::SmoothTransformation);
		iconLabel->setPixmap(pix);
		iconLabel->setMaximumSize(iconLabel->frameSize().height() + pix.height(), pix.width());
	}
	hbox->addWidget(iconLabel);

	QLabel *textLabel = new QLabel("<strong>" + tr("Tree View Options") + "</strong>", widget);
	textLabel->setObjectName("trans_Text");
	hbox->addWidget(textLabel);

	QSpacerItem *spacerItem = new QSpacerItem(40, 24, QSizePolicy::Expanding, QSizePolicy::Minimum);
	hbox->addItem(spacerItem);

	widget->setLayout(hbox);

	QWidgetAction *widgetAction = new QWidgetAction(contextMenu);
	widgetAction->setDefaultWidget(widget);
	contextMenu->addAction(widgetAction);

	QAction *actShowHeader = contextMenu->addAction(tr("Show Header"));
	actShowHeader->setCheckable(true);
	actShowHeader->setChecked(!ui->savedContacts->header()->isHidden());
	connect(actShowHeader, &QAction::toggled, this, [this](bool checked) {
		ui->savedContacts->header()->setHidden(!checked);
		saveLayoutSettings();
	});

	QMenu *headerMenuShowCol = contextMenu->addMenu(tr("Show column …"));
	QTreeWidgetItem *headerItem = ui->savedContacts->headerItem();
	const int col = 2;
	QString txt = headerItem ? headerItem->text(col) : QString();
	if (txt.isEmpty()) {
		txt = tr("Last seen");
	}
	QAction *action = headerMenuShowCol->addAction(txt);
	action->setCheckable(true);
	action->setChecked(!ui->savedContacts->isColumnHidden(col));
	connect(action, &QAction::toggled, this, [this, col](bool checked) {
		ui->savedContacts->setColumnHidden(col, !checked);
		if (checked && ui->savedContacts->columnWidth(col) < 50) {
			ui->savedContacts->setColumnWidth(col, 140);
		}
		int columnsTotal = ui->savedContacts->columnWidth(0) + ui->savedContacts->columnWidth(1);
		if (checked) {
			columnsTotal += ui->savedContacts->columnWidth(col);
		}
		const int idealLeftWidth = columnsTotal + 24;
		const QList<int> currentSizes = ui->playersSplitter->sizes();
		int totalWidth = 0;
		for (int s : currentSizes) {
			totalWidth += s;
		}
		if (totalWidth > idealLeftWidth + 100) {
			ui->playersSplitter->setSizes({idealLeftWidth, totalWidth - idealLeftWidth});
		}
		saveLayoutSettings();
	});

	QAction *actFitSplitter = contextMenu->addAction(tr("Fit Splitter to Columns"));
	connect(actFitSplitter, &QAction::triggered, this, [this]() {
		int columnsTotal = ui->savedContacts->columnWidth(0) + ui->savedContacts->columnWidth(1);
		if (!ui->savedContacts->isColumnHidden(2)) {
			columnsTotal += ui->savedContacts->columnWidth(2);
		}
		const int idealLeftWidth = columnsTotal + 24;
		const QList<int> currentSizes = ui->playersSplitter->sizes();
		int totalWidth = 0;
		for (int s : currentSizes) {
			totalWidth += s;
		}
		if (totalWidth < idealLeftWidth + 200) {
			totalWidth = idealLeftWidth + 400;
		}
		ui->playersSplitter->setSizes({idealLeftWidth, totalWidth - idealLeftWidth});
		saveLayoutSettings();
	});

	return contextMenu;
}

void NEMainpage::showSavedContactsHeaderContextMenu(const QPoint &globalPos)
{
	QMenu *contextMenu = createSavedContactsContextMenu(nullptr);
	if (!contextMenu) return;
	contextMenu->exec(globalPos);
	delete contextMenu;
}

void NEMainpage::setupPlayersTab()
{
	ui->savedContacts->header()->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(ui->savedContacts->header(), &QHeaderView::customContextMenuRequested,
	        this, [this](const QPoint &pos) {
		showSavedContactsHeaderContextMenu(ui->savedContacts->header()->mapToGlobal(pos));
	});

	ui->savedContacts->sortItems(
	        ui->savedContacts->header()->sortIndicatorSection(),
	        ui->savedContacts->header()->sortIndicatorOrder());
	ui->availablePlayers->sortItems(
	        ui->availablePlayers->header()->sortIndicatorSection(),
	        ui->availablePlayers->header()->sortIndicatorOrder());
	for (QTreeWidget *tree : {ui->savedContacts, ui->availablePlayers}) {
		tree->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(tree, &QTreeWidget::customContextMenuRequested,
		        this, [this, tree](const QPoint &position) {
			const QTreeWidgetItem *item = tree->itemAt(position);
			if (!item) {
				if (tree == ui->savedContacts) {
					showSavedContactsHeaderContextMenu(tree->viewport()->mapToGlobal(position));
				}
				return;
			}
			const QString endpoint = item->data(0, Qt::UserRole).toString();
			if (endpoint == QLatin1String("local-open-game")) {
				QMenu menu(this);
				QAction *cancel = menu.addAction(tr("Cancel game"));
				if (menu.exec(tree->viewport()->mapToGlobal(position)) == cancel)
					cancelLobbyGame();
				return;
			}
			const RsGxsId id(endpoint.toStdString());
			const bool saved = item->data(0, Qt::UserRole + 1).toBool();
			const bool outgoing = rsRetroChess->hasInviteToGxs(id);
			const bool incoming = rsRetroChess->hasInviteFromGxs(id);
			QMenu menu(this);
			QAction *invite = menu.addAction(outgoing ? tr("Cancel invitation") : tr("Invite to chess"));
			invite->setEnabled(outgoing || (!incoming && item->data(1, Qt::UserRole + 1).toString() == "available"
			        && (!mGameSessions->game(endpoint) || mGameSessions->game(endpoint)->m_flag_finished != 0)
			        && !rsRetroChess->preferredChessIdentity().isNull()));
			QAction *accept = incoming ? menu.addAction(tr("Accept invitation")) : nullptr;
			const QString peerStatus = item->data(1, Qt::UserRole + 1).toString();
			const bool otherGames = peerStatus == "available" || peerStatus == "playing";
			FourConnect::addContactAction(menu, id, rsRetroChess->preferredChessIdentity(), otherGames);
			RetroChessBackgammon::addContactAction(menu, id, rsRetroChess->preferredChessIdentity(), otherGames);
			QAction *decline = incoming ? menu.addAction(tr("Decline invitation")) : nullptr;
			QAction *chatAction = nullptr;
			if (tree == ui->savedContacts) {
				chatAction = menu.addAction(QIcon(":/icons/png/chats.png"), tr("Start private chat"));
				chatAction->setEnabled(!id.isNull());
			}
			QAction *contact = nullptr;
			if (tree == ui->savedContacts) {
				menu.addSeparator();
				contact = menu.addAction(tr("Remove chess contact"));
				createSavedContactsContextMenu(&menu);
			} else if (!saved) {
				menu.addSeparator();
				contact = menu.addAction(tr("Save chess contact"));
			}
			QAction *chosen = menu.exec(tree->viewport()->mapToGlobal(position));
			if (!chosen) return;
			if (contact && chosen == contact) {
				if (tree == ui->savedContacts) rsRetroChess->removeChessContact(id);
				else rsRetroChess->addChessContact(id);
				saveContactsToSettings();
			} else if (chosen == accept && rsRetroChess->hasInviteFromGxs(id)) {
				rsRetroChess->acceptedInviteGxs(id);
				mNotify->notifyChessStartGxs(id);
			} else if (chosen == decline && rsRetroChess->hasInviteFromGxs(id)) {
				rsRetroChess->rejectedInviteGxs(id);
			} else if (chosen == invite) {
				const bool ok = outgoing ? rsRetroChess->cancelInviteToGxs(id) : rsRetroChess->sendInviteToGxs(id);
				if (!ok) QMessageBox::warning(this, tr("Chess invitation"), tr("The invitation could not be updated."));
			} else if (chatAction && chosen == chatAction) {
				RsGxsId own_id = rsRetroChess->preferredChessIdentity();
				if (own_id.isNull() && rsIdentity) {
					std::list<RsGxsId> own_ids;
					if (rsIdentity->getOwnIds(own_ids) && !own_ids.empty())
						own_id = own_ids.front();
				}
				if (own_id.isNull()) {
					QMessageBox::information(this, tr("Private chat"),
						tr("Please select or create an identity before starting a private chat."));
					return;
				}
				DistantChatPeerId dpid;
				uint32_t error_code = 0;
				if (!rsChats || !rsChats->initiateDistantChatConnexion(id, own_id, dpid, error_code)) {
					QString error_str;
					switch (error_code) {
						case RS_DISTANT_CHAT_ERROR_DECRYPTION_FAILED:  error_str = tr("Decryption failed."); break;
						case RS_DISTANT_CHAT_ERROR_SIGNATURE_MISMATCH: error_str = tr("Signature mismatch."); break;
						case RS_DISTANT_CHAT_ERROR_UNKNOWN_KEY:        error_str = tr("Unknown key."); break;
						case RS_DISTANT_CHAT_ERROR_UNKNOWN_HASH:       error_str = tr("Unknown hash."); break;
						default:                                       error_str = tr("Unknown error."); break;
					}
					QMessageBox::warning(this, tr("Cannot start private chat"),
						tr("Private chat could not be initiated: %1 (code %2)").arg(error_str).arg(error_code));
				} else {
					ChatDialog::chatFriend(ChatId(dpid), true);
				}
			}
			refreshAvailablePlayers();
		});
		connect(tree, &QTreeWidget::itemDoubleClicked,
		        this, [this](QTreeWidgetItem *item, int) {
			if (!item) return;
			const QString endpoint = item->data(0, Qt::UserRole).toString();
			if (endpoint == QLatin1String("local-open-game")) return;
			const RsGxsId id(endpoint.toStdString());
			const bool incoming = rsRetroChess->hasInviteFromGxs(id);
			if (incoming) {
				rsRetroChess->acceptedInviteGxs(id);
				mNotify->notifyChessStartGxs(id);
				refreshAvailablePlayers();
				return;
			}
			if (item->data(1, Qt::UserRole + 1).toString() == "available"
			        && !rsRetroChess->hasInviteToGxs(id)
			        && (!mGameSessions->game(endpoint) || mGameSessions->game(endpoint)->m_flag_finished != 0)
			        && !rsRetroChess->preferredChessIdentity().isNull()) {
				if (!rsRetroChess->sendInviteToGxs(id))
					QMessageBox::warning(this, tr("Chess invitation"), tr("The chess invitation could not be sent."));
				refreshAvailablePlayers();
			}
		});
	}

	ui->busyCheckBox->setChecked(rsRetroChess->chessBusy());
	connect(ui->busyCheckBox, &QCheckBox::toggled, this, [](bool value) { rsRetroChess->setChessBusy(value); });
	connect(ui->identitiesButton, &QPushButton::clicked, this, [this]() {
		auto *dialog = new RetroChessSettingsDialog(this, true);
		connect(dialog, &QDialog::accepted, this, [this]() {
			refreshAvailablePlayers();
			refreshLeaderboard();
			refreshGameHistory();
		});
		dialog->show();
	});
	ui->showOnlineplayersButton->setIcon(QIcon(":/images/chess-knight.svg"));
	ui->showOnlineplayersButton->setIconSize(QSize(24, 24));
	ui->showOnlineplayersButton->setCheckable(true);
	ui->showOnlineplayersButton->setAutoRaise(true);
	ui->showOnlineplayersButton->setToolTip(ui->showOnlineplayersButton->isChecked()
	        ? tr("Show all chess players")
	        : tr("Show only online chess players"));

	connect(ui->contactSearchEdit, &QLineEdit::textChanged, this, [this](const QString &) {
		filterSavedContacts();
	});
	connect(ui->showOnlineplayersButton, &QToolButton::toggled, this, [this](bool checked) {
		ui->showOnlineplayersButton->setToolTip(checked
		        ? tr("Show all chess players")
		        : tr("Show only online chess players"));
		filterSavedContacts();
		saveLayoutSettings();
	});
	connect(ui->recheckContactsButton, &QToolButton::clicked, this, [this]() {
		if (rsRetroChess) rsRetroChess->recheckChessContacts();
		refreshAvailablePlayers();
	});
	connect(ui->addChessPlayerButton, &QToolButton::clicked, this, [this]() {
		QDialog dialog(this);
		dialog.setWindowTitle(tr("Add Chess Player"));
		dialog.resize(500, 540);
		QVBoxLayout *layout = new QVBoxLayout(&dialog);

		FriendSelectionWidget *friendsWidget = new FriendSelectionWidget(&dialog);
		friendsWidget->setHeaderText(tr("Select GXS identities to add as chess contacts:"));
		friendsWidget->setModus(FriendSelectionWidget::MODUS_MULTI);
		friendsWidget->setShowType(FriendSelectionWidget::SHOW_GXS);
		friendsWidget->start();
		layout->addWidget(friendsWidget);

		QDialogButtonBox *buttonBox = new QDialogButtonBox(
		        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
		layout->addWidget(buttonBox);

		connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
		connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		connect(friendsWidget, &FriendSelectionWidget::doubleClicked,
		        &dialog, [&dialog, friendsWidget, this](int idType, const QString &id) {
			if (idType == FriendSelectionWidget::IDTYPE_GXS && !id.isEmpty()) {
				const RsGxsId gxsId(id.toStdString());
				if (!gxsId.isNull() && (!rsIdentity || !rsIdentity->isOwnId(gxsId))) {
					rsRetroChess->addChessContact(gxsId);
				}
			}
			dialog.accept();
		});

		if (dialog.exec() == QDialog::Accepted) {
			std::set<RsGxsId> selected;
			friendsWidget->selectedIds<RsGxsId, FriendSelectionWidget::IDTYPE_GXS>(selected, false);
			for (const auto &id : selected) {
				if (!id.isNull() && (!rsIdentity || !rsIdentity->isOwnId(id))) {
					rsRetroChess->addChessContact(id);
				}
			}
			saveContactsToSettings();
			refreshAvailablePlayers();
		}
	});
}

bool NEMainpage::eventFilter(QObject *watched, QEvent *event)
{
	if (watched && ui && watched == ui->playersSplitter->handle(1)) {
		if (event->type() == QEvent::MouseButtonDblClick) {
			int columnsTotal = ui->savedContacts->columnWidth(0) + ui->savedContacts->columnWidth(1);
			if (!ui->savedContacts->isColumnHidden(2)) {
				columnsTotal += ui->savedContacts->columnWidth(2);
			}
			const int idealLeftWidth = columnsTotal + 24;
			const QList<int> currentSizes = ui->playersSplitter->sizes();
			int totalWidth = 0;
			for (int s : currentSizes) {
				totalWidth += s;
			}
			if (totalWidth < idealLeftWidth + 200) {
				totalWidth = idealLeftWidth + 400;
			}
			ui->playersSplitter->setSizes({idealLeftWidth, totalWidth - idealLeftWidth});
			saveLayoutSettings();
			return true;
		}
	}
	return MainPage::eventFilter(watched, event);
}

void NEMainpage::onCreateLobbyGame()
{
    updateLobbyGameButton();
    if (!ui->createLobbyGameButton->isEnabled()) return;

    if (!rsRetroChess || rsRetroChess->preferredChessIdentity().isNull()) {
        QMessageBox::information(this, tr("Create lobby game"),
            tr("Please select your chess identity in Chess profile before creating a game."));
        return;
    }
    ChessGameSetupDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    updateLobbyGameButton();
    if (!ui->createLobbyGameButton->isEnabled()) return;

    const ChessTimeControl tc = dlg.selectedTimeControl();
    m_pendingSeek = tc;
    m_seekActive = true;
    rsRetroChess->setLobbySeek(true, tc, dlg.selectedSide());
    refreshAvailablePlayers();
}

void NEMainpage::cancelLobbyGame()
{
    if (!m_seekActive) return;
    m_seekActive = false;
    m_pendingSeek = ChessTimeControl{};
    broadcastSeek(false, m_pendingSeek);
    refreshAvailablePlayers();
}

void NEMainpage::updateLobbyGameButton()
{
    bool playing = false;
    for (const RetroChessWindow *window : mGameSessions->games())
        if (!window->m_isSpectator && window->m_flag_finished == 0) {
            playing = true;
            break;
        }
    ui->createLobbyGameButton->setText(tr("Create game"));
    ui->createLobbyGameButton->setEnabled(!m_seekActive && !playing);
}

void NEMainpage::broadcastSeek(bool active, const ChessTimeControl &tc)
{
    if (!rsRetroChess) return;
    rsRetroChess->setLobbySeek(active, tc);
}

