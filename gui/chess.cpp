/*******************************************************************************
 * gui/chess.cpp                                                               *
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

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QHeaderView>
#include <QTableWidget>
#include <QStatusBar>
#include <QToolButton>
#include <QMediaPlayer>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioOutput>
#endif
#include <QMessageBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QEvent>
#include <QUrl>
#include <QVBoxLayout>
#include <QTimer>
#include <QPainter>
#include <QFontMetrics>

#include "chess.h"
#include "ui_chess.h"
#include "RetroChessSettings.h"
#include "ChessDebugWidget.h"
#include "ChessSpectatorsWidget.h"
#include "ChessBoard.h"
#include "ChessClockWidget.h"
#include "RetroChessLeaderboard.h"
#include "RetroChessSoundPlayer.h"

#include <QPointer>
#include <list>
#include <QIcon>

#include "gui/common/AvatarDefs.h"
#include "../services/p3RetroChess.h"
#include "services/RetroChessTunnelDebug.h"

// Debug log for this window: GAME for players, SPECTATE for watch windows.
#define CHESS_WINLOG(expr) \
	CHESS_DLOG(m_isSpectator ? RetroChessTunnelDebug::Spectate : RetroChessTunnelDebug::Game, \
	           (m_isSpectator ? "[watching host=" : "[vs ") << mGxsId << "] " << expr)

namespace
{
// Claiming the win against an opponent who is gone.
constexpr int CONNECTION_CHECK_MS = 2000;
constexpr qint64 SLEEP_GAP_MS = 30 * 1000;
constexpr qint64 CLAIM_AFTER_TIMED_MS = 5 * 60 * 1000;      // no connection, timed game
constexpr qint64 CLAIM_AFTER_UNLIMITED_MS = 30 * 60 * 1000; // no connection, unlimited game
constexpr qint64 FLAG_GRACE_MS = 30 * 1000;                 // clock at zero, but no "timeout"

void updatePlayerNameLabel(QLabel *label)
{
	const QString fullName = label->property("chessFullName").toString();
	const QString ratingText = label->property("chessRatingText").toString();
	const int availableWidth = qMax(0, label->contentsRect().width() - 2 * label->margin());

	QFont boldFont = label->font();
	boldFont.setBold(true);
	const QFontMetrics boldFm(boldFont);

	if (!ratingText.isEmpty()) {
		const QString ratingSuffix = QStringLiteral(" (%1)").arg(ratingText);
		const int suffixWidth = label->fontMetrics().horizontalAdvance(ratingSuffix);
		if (suffixWidth <= availableWidth) {
			const QString elidedName = boldFm.elidedText(
			        fullName, Qt::ElideRight, availableWidth - suffixWidth);
			label->setText(QStringLiteral("<b>%1</b>%2")
			        .arg(elidedName.toHtmlEscaped(), ratingSuffix.toHtmlEscaped()));
			return;
		}
		// Not even room for the bare rating suffix — drop it and just show the name.
	}

	const QString elidedName = boldFm.elidedText(fullName, Qt::ElideRight, availableWidth);
	label->setText(QStringLiteral("<b>%1</b>").arg(elidedName.toHtmlEscaped()));
}

QTableWidgetItem *createMoveTableItem(const QString &notation, bool isWhite)
{
	if (notation.isEmpty()) {
		return new QTableWidgetItem();
	}

	if (notation.startsWith(QLatin1String("O-O"))) {
		return new QTableWidgetItem(notation);
	}

	const QChar firstChar = notation.at(0);
	const QChar upper = firstChar.toUpper();
	if (upper == 'K' || upper == 'Q' || upper == 'R' || upper == 'B' || upper == 'N' || upper == 'H') {
		const QChar pieceCode = (upper == 'H') ? 'N' : upper;
		const QString iconPath = RetroChessSettings::pieceResource(isWhite ? 'w' : 'b', pieceCode);
		const QString displayText = notation.mid(1);
		return new QTableWidgetItem(QIcon(iconPath), displayText);
	}

	return new QTableWidgetItem(notation);
}
} // namespace

// NEW: Constructor for Distant GXS Identity
RetroChessWindow::RetroChessWindow(const RsGxsId &gxsId, int player, QWidget *parent) :
    QWidget(parent),
    m_ui(new Ui::RetroChessWindow),
    mGxsId(gxsId),
    mIsGxs(true),
    m_isSpectator(false),
    m_flipped(player != 0),
    m_suppressLeave(false),
    m_resultPopupShown(false),
    m_rematchRequested(false),
    m_resultSubmitted(false),
    m_capturedBlackLabel(nullptr),
    m_capturedWhiteLabel(nullptr),
    m_drawBadges{nullptr, nullptr},
    m_winnerBadge(nullptr),
    m_loserBadge(nullptr),
    m_resultBar(nullptr),
    m_resultTextLabel(nullptr),
    m_resultInfoIcon(nullptr),
    m_moveTable(nullptr),
	m_historyFirstButton(nullptr),
	m_historyPreviousButton(nullptr),
	m_historyNextButton(nullptr),
	m_historyLatestButton(nullptr),
	m_viewedHistoryPly(0),
    m_moveSound(nullptr),
    m_captureSound(nullptr),
    m_victorySound(nullptr),
    m_drawSound(nullptr),
    m_defeatSound(nullptr),
    m_gameStatusBar(nullptr),
    m_debugWidget(nullptr),
    m_chessBoard(nullptr),
    m_fullmoveNumber(1),
    m_desynchronized(false),
    m_gameStartedAt(QDateTime::currentDateTimeUtc()),
    m_gameArchived(false)
{
    QString player_str; 
    if (player == 1) {
        player_str = " (1)";
    } else if (player == 2) {
        player_str = " (2)";
    }

    m_ui->setupUi(this);
    setAttribute(Qt::WA_DeleteOnClose);
    mPeerId = gxsId.toStdString(); // Use string representation for internal tracking
	mOwnGxsId = rsRetroChess->ownGxsIdForPeer(gxsId);
	mGameId = rsRetroChess->gameIdForPeer(gxsId);

    m_ui->m_player1_result->hide();
    m_ui->m_player2_result->hide();
    m_ui->m_status_bar->hide();

    m_flag_finished = 0;	// set as unfinish
	m_checkedKingTile = -1;
	m_enPassantPawnTile = -1;
	m_pendingPromotionChoice = 0;
	m_kingMoved[0] = m_kingMoved[1] = false;
	m_rookMoved[0][0] = m_rookMoved[0][1] = false;
	m_rookMoved[1][0] = m_rookMoved[1][1] = false;
	m_halfmoveClock = 0;
	click1 = nullptr;

    //tile = { { NULL } };
    count=0;
    turn=1;	// white first
    max=0;
    texp = new int[60];

    if (player) { // local player as black
        // Note: For GXS we track identities rather than PeerIds
        player_str = " (1)";
        m_localplayer_turn = 0;
        mPlayer1GxsId = mOwnGxsId;
        mPlayer2GxsId = gxsId;

        // Use non-blocking lookup with fallback for unknown identities
        RsIdentityDetails d1, d2;
        if (rsIdentity && rsIdentity->getIdDetails(mOwnGxsId, d1)) {
            p1name = d1.mNickname;
        } else {
            p1name = mOwnGxsId.isNull() ? "Local GXS identity" : mOwnGxsId.toStdString().substr(0, 8) + "...";
        }
        if (rsIdentity && rsIdentity->getIdDetails(gxsId, d2)) {
            p2name = d2.mNickname;
        } else {
            p2name = gxsId.toStdString().substr(0, 8) + "...";
        }
    } else { // local player as white
        player_str = " (2)";
        m_localplayer_turn = 1;
        mPlayer1GxsId = gxsId;
        mPlayer2GxsId = mOwnGxsId;

        RsIdentityDetails d1, d2;
        if (rsIdentity && rsIdentity->getIdDetails(gxsId, d1)) {
            p1name = d1.mNickname;
        } else {
            p1name = gxsId.toStdString().substr(0, 8) + "...";
        }
        if (rsIdentity && rsIdentity->getIdDetails(mOwnGxsId, d2)) {
            p2name = d2.mNickname;
        } else {
            p2name = mOwnGxsId.isNull() ? "Local GXS identity" : mOwnGxsId.toStdString().substr(0, 8) + "...";
        }
    }

	const std::string &localName = m_localplayer_turn == 0 ? p1name : p2name;
	const std::string &opponentName = m_localplayer_turn == 0 ? p2name : p1name;
	QString title = QString::fromUtf8(localName.c_str()) + " Playing Chess against "
	        + QString::fromUtf8(opponentName.c_str()) + player_str;

    setWindowTitle(title);
    initAccessories();
    playerTurnNotice();
    initChessBoard();
    CHESS_WINLOG("START game=" << mGameId.toStdString() << " own=" << mOwnGxsId
                 << " we play " << (m_localplayer_turn == 1 ? "white" : "black"));
}

RetroChessWindow::RetroChessWindow(const RsGxsId &hostId, const QString &gameKey,
                                   const QString &whiteId, const QString &whiteName,
                                   const QString &blackId, const QString &blackName,
                                   QWidget *parent) :
    QWidget(parent),
    m_ui(new Ui::RetroChessWindow),
    mGxsId(hostId),
    mIsGxs(true),
    m_isSpectator(true),
    m_flipped(false),
    m_suppressLeave(true),
    m_resultPopupShown(false),
    m_rematchRequested(false),
    m_resultSubmitted(false),
    m_capturedBlackLabel(nullptr),
    m_capturedWhiteLabel(nullptr),
    m_drawBadges{nullptr, nullptr},
    m_winnerBadge(nullptr),
    m_loserBadge(nullptr),
    m_resultBar(nullptr),
    m_resultTextLabel(nullptr),
    m_resultInfoIcon(nullptr),
    m_moveTable(nullptr),
	m_historyFirstButton(nullptr),
	m_historyPreviousButton(nullptr),
	m_historyNextButton(nullptr),
	m_historyLatestButton(nullptr),
	m_viewedHistoryPly(0),
    m_moveSound(nullptr),
    m_captureSound(nullptr),
    m_victorySound(nullptr),
    m_drawSound(nullptr),
    m_defeatSound(nullptr),
    m_gameStatusBar(nullptr),
    m_debugWidget(nullptr),
    m_chessBoard(nullptr),
    m_fullmoveNumber(1),
    m_desynchronized(false),
    m_gameStartedAt(QDateTime::currentDateTimeUtc()),
    m_gameArchived(false)
{
    mSpectatorWhiteId = RsGxsId(whiteId.toStdString());
    mSpectatorBlackId = RsGxsId(blackId.toStdString());
    m_ui->setupUi(this);
    setAttribute(Qt::WA_DeleteOnClose);
    mPeerId = hostId.toStdString();
    mOwnGxsId = rsRetroChess ? rsRetroChess->ownGxsIdForPeer(hostId) : RsGxsId();
    mGameId = gameKey;

    m_ui->m_player1_result->hide();
    m_ui->m_player2_result->hide();
    m_ui->m_status_bar->hide();

    m_flag_finished = 0;
	m_checkedKingTile = -1;
	m_enPassantPawnTile = -1;
	m_pendingPromotionChoice = 0;
	m_kingMoved[0] = m_kingMoved[1] = false;
	m_rookMoved[0][0] = m_rookMoved[0][1] = false;
	m_rookMoved[1][0] = m_rookMoved[1][1] = false;
	m_halfmoveClock = 0;
	click1 = nullptr;

    count = 0;
    turn = 1;
    m_localplayer_turn = -1;
    max = 0;
    texp = new int[60];

    // Player 1 at top: Black. Player 2 at bottom: White.
    p1name = blackName.toUtf8().constData();
    p2name = whiteName.toUtf8().constData();
    mPlayer1GxsId = mSpectatorBlackId;
    mPlayer2GxsId = mSpectatorWhiteId;

    QString title = tr("Watching: %1 (White) vs %2 (Black) [Spectator Mode]")
            .arg(whiteName, blackName);
    setWindowTitle(title);

    initAccessories();
    playerTurnNotice();
    initChessBoard();
    CHESS_WINLOG("WATCH window opened game=" << mGameId.toStdString()
                 << " white=" << whiteId.toStdString() << " black=" << blackId.toStdString());
}

RetroChessWindow::RetroChessWindow(std::string peerid, int player, QWidget *parent) :
	QWidget(parent),
	m_ui( new Ui::RetroChessWindow() ),
	mPeerId(peerid),
	mIsGxs(false),
	m_isSpectator(false),
	m_flipped(player != 0),
	m_suppressLeave(false),
	m_resultPopupShown(false),
	m_rematchRequested(false),
	m_resultSubmitted(false),
	m_capturedBlackLabel(nullptr),
	m_capturedWhiteLabel(nullptr),
	m_drawBadges{nullptr, nullptr},
	m_winnerBadge(nullptr),
	m_loserBadge(nullptr),
	m_resultBar(nullptr),
	m_resultTextLabel(nullptr),
	m_resultInfoIcon(nullptr),
	m_moveTable(nullptr),
	m_historyFirstButton(nullptr),
	m_historyPreviousButton(nullptr),
	m_historyNextButton(nullptr),
	m_historyLatestButton(nullptr),
	m_viewedHistoryPly(0),
	m_moveSound(nullptr),
	m_captureSound(nullptr),
	m_victorySound(nullptr),
	m_drawSound(nullptr),
	m_defeatSound(nullptr),
	m_gameStatusBar(nullptr),
	m_debugWidget(nullptr),
	m_chessBoard(nullptr),
	m_fullmoveNumber(1),
	m_desynchronized(false),
	m_gameStartedAt(QDateTime::currentDateTimeUtc()),
	m_gameArchived(false)
	//ui(new Ui::RetroChessWindow)
{
	m_ui->setupUi( this );
	setAttribute(Qt::WA_DeleteOnClose);
    m_ui->m_player1_result->hide();
    m_ui->m_player2_result->hide();
    m_ui->m_status_bar->hide();

    m_flag_finished = 0;	// set as unfinish
	m_checkedKingTile = -1;
	m_enPassantPawnTile = -1;
	m_pendingPromotionChoice = 0;
	m_kingMoved[0] = m_kingMoved[1] = false;
	m_rookMoved[0][0] = m_rookMoved[0][1] = false;
	m_rookMoved[1][0] = m_rookMoved[1][1] = false;
	m_halfmoveClock = 0;
	click1 = nullptr;

	//tile = { { NULL } };
	count=0;
    turn=1;	// white first
	max=0;
	texp = new int[60];

	QString player_str;
    if (player )	// local player as black
	{
		p1id = rsPeers ? rsPeers->getOwnId() : RsPeerId();
		p2id = RsPeerId(peerid);
		player_str = " (1)";

        m_localplayer_turn = 0;
	}
    else	// local player as white
	{
		p1id = RsPeerId(peerid);
		p2id = rsPeers ? rsPeers->getOwnId() : RsPeerId();
		player_str = " (2)";

        m_localplayer_turn = 1;
    }

	p1name = rsPeers ? rsPeers->getPeerName(p1id) : "";
	p2name = rsPeers ? rsPeers->getPeerName(p2id) : "";

	const std::string &localName = m_localplayer_turn == 0 ? p1name : p2name;
	const std::string &opponentName = m_localplayer_turn == 0 ? p2name : p1name;
	QString title = QString::fromStdString(localName);
	title += " Playing Chess against ";
	title += QString::fromStdString(opponentName);
	title+=player_str;


	this->setWindowTitle(title);

	this->initAccessories();
	this->initChessBoard();

    this->playerTurnNotice();
}

RetroChessWindow::~RetroChessWindow()
{
	if (mIsGxs)
		CHESS_WINLOG((m_isSpectator ? "WATCH window closed" : "CLOSE game window")
		             << " game=" << mGameId.toStdString() << " moves=" << m_move_history.size());
	delete[] texp;
	delete m_ui;
}

static constexpr int TILE_SIZE = 64;
static constexpr int BORDER_SIZE = 20;
static constexpr int BOARD_FULL_SIZE = BORDER_SIZE * 2 + TILE_SIZE * 8; // 552
static constexpr int BOARD_INNER_SIZE = BOARD_FULL_SIZE - BORDER_SIZE; // 532
static constexpr int PLAYER_PANEL_WIDTH = 164;
static constexpr int MOVES_PANEL_WIDTH = 190;

class Border
{
public:
	Border();
	static void outline(QWidget *baseWidget, int xPos, int yPos, int Pos)
	{
		QLabel *outLabel = new QLabel(baseWidget);
		outLabel->setProperty("retroChessBoardBorder", true);
		if (!Pos)
			outLabel->setProperty("retroChessBorderSide", yPos == 0 ? "top" : "bottom");
		else
			outLabel->setProperty("retroChessBorderSide", xPos == 0 ? "left" : "right");

		if(!Pos)
			outLabel->setGeometry(xPos,yPos,BOARD_FULL_SIZE,BORDER_SIZE);        //Horizontal Borders

		else
			outLabel->setGeometry(xPos,yPos,BORDER_SIZE,BOARD_FULL_SIZE-2*BORDER_SIZE);        //Vertical Borders

		const QColor borderColor = RetroChessSettings::boardTheme().dark.lighter(135);
		outLabel->setStyleSheet(QString("QLabel { background-color: %1; color: black; }")
		                            .arg(borderColor.name()));
	}
};

void RetroChessWindow::initAccessories()
{
	QShortcut *closeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
	closeShortcut->setContext(Qt::WindowShortcut);
	closeShortcut->setAutoRepeat(false);
	connect(closeShortcut, &QShortcut::activated, this, [this]() {
		if (m_flag_finished)
			close();
	});

	m_ui->frame_3->setFixedWidth(PLAYER_PANEL_WIDTH);
	m_ui->moveHistoryFrame->setFixedWidth(MOVES_PANEL_WIDTH);
	m_ui->gameAreaLayout->setAlignment(Qt::AlignCenter);

	// display player's name
	m_ui->m_player1_name->setText( p1name.c_str() );
	m_ui->m_player2_name->setText( p2name.c_str() );
	for (QLabel *label : {m_ui->m_player1_name, m_ui->m_player2_name}) {
		label->setTextFormat(Qt::RichText);
		label->setProperty("chessFullName", label->text());
		label->setToolTip(label->text()); // simple fallback; refreshPlayerRatings() may upgrade this
		label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		label->setMinimumWidth(0);
		label->setIndent(0);
		label->installEventFilter(this);
		updatePlayerNameLabel(label);
	}

	m_ui->m_move_record->hide();
	m_ui->moveHistoryLayout->removeWidget(m_ui->m_move_record);
	m_ui->moveHistoryLayout->setContentsMargins(4, 4, 4, 4);
	m_ui->moveHistoryLayout->setSpacing(3);
	m_moveTable = new QTableWidget(0, 3, m_ui->moveHistoryFrame);
	m_moveTable->setHorizontalHeaderLabels(QStringList() << "#" << tr("White") << tr("Black"));
	m_moveTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	m_moveTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_moveTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
	m_moveTable->verticalHeader()->hide();
	m_moveTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_moveTable->setSelectionMode(QAbstractItemView::SingleSelection);
	m_moveTable->setSelectionBehavior(QAbstractItemView::SelectItems);
	m_moveTable->setShowGrid(false);
	m_moveTable->setAlternatingRowColors(true);
	m_moveTable->setIconSize(QSize(18, 18));
	m_ui->moveHistoryLayout->addWidget(m_moveTable, 1);

	// Game result summary bar (e.g. "1/2-1/2 (i)")
	m_resultBar = new QWidget(m_ui->moveHistoryFrame);
	QHBoxLayout *resultLayout = new QHBoxLayout(m_resultBar);
	resultLayout->setContentsMargins(4, 2, 4, 4);
	resultLayout->setSpacing(6);
	m_resultTextLabel = new QLabel(m_resultBar);
	m_resultTextLabel->setStyleSheet("QLabel { font-size: 13px; font-weight: bold; color: #444; }");
	m_resultInfoIcon = new QLabel(QStringLiteral("i"), m_resultBar);
	m_resultInfoIcon->setAlignment(Qt::AlignCenter);
	m_resultInfoIcon->setCursor(Qt::PointingHandCursor);
	m_resultInfoIcon->setStyleSheet(
	        "QLabel {"
	        "  background-color: #726f6a;"
	        "  color: #ffffff;"
	        "  font-weight: bold;"
	        "  font-size: 11px;"
	        "  font-family: sans-serif;"
	        "  border-radius: 8px;"
	        "  min-width: 16px;"
	        "  max-width: 16px;"
	        "  min-height: 16px;"
	        "  max-height: 16px;"
	        "}");
	resultLayout->addWidget(m_resultTextLabel);
	resultLayout->addWidget(m_resultInfoIcon);
	resultLayout->addStretch(1);
	m_resultBar->hide();
	m_ui->moveHistoryLayout->addWidget(m_resultBar);

	QHBoxLayout *historyControls = new QHBoxLayout;
	historyControls->setContentsMargins(2, 0, 2, 0);
	historyControls->setSpacing(2);
	m_historyFirstButton = new QPushButton(QIcon(":/images/skip-prev-solid.png"), QString(), m_ui->moveHistoryFrame);
	m_historyPreviousButton = new QPushButton(QIcon(":/images/chevron-left.png"), QString(), m_ui->moveHistoryFrame);
	m_historyNextButton = new QPushButton(QIcon(":/images/chevron-right.png"), QString(), m_ui->moveHistoryFrame);
	m_historyLatestButton = new QPushButton(QIcon(":/images/skip-next-solid.png"), QString(), m_ui->moveHistoryFrame);
	for (QPushButton *button : {m_historyFirstButton, m_historyPreviousButton,
	                            m_historyNextButton, m_historyLatestButton}) {
		button->setFlat(true);
		button->setMinimumWidth(34);
		button->setIconSize(QSize(20, 20));
		historyControls->addWidget(button);
	}
	m_historyFirstButton->setToolTip(tr("Initial position"));
	m_historyPreviousButton->setToolTip(tr("Previous move"));
	m_historyNextButton->setToolTip(tr("Next move"));
	m_historyLatestButton->setToolTip(tr("Latest position"));
	m_ui->moveHistoryLayout->addLayout(historyControls);
	connect(m_historyFirstButton, &QPushButton::clicked, this, [this]() { showHistoryPly(0); });
	connect(m_historyPreviousButton, &QPushButton::clicked, this, [this]() {
		showHistoryPly(m_viewedHistoryPly - 1);
	});
	connect(m_historyNextButton, &QPushButton::clicked, this, [this]() {
		showHistoryPly(m_viewedHistoryPly + 1);
	});
	connect(m_historyLatestButton, &QPushButton::clicked, this, [this]() { showLivePosition(); });
	connect(m_moveTable, &QTableWidget::cellClicked, this, [this](int row, int column) {
		if (column == 0) return;
		const int ply = row * 2 + column;
		if (ply < m_boardHistory.size()) showHistoryPly(ply);
	});
	updateHistoryControls();

	// Modern Chess.com-style captured-piece strips:
	// Opponent's captures above the moves and local player's below them.
	m_capturedBlackLabel = new QLabel(m_ui->moveHistoryFrame);
	m_capturedWhiteLabel = new QLabel(m_ui->moveHistoryFrame);
	for (QLabel *label : {m_capturedBlackLabel, m_capturedWhiteLabel}) {
		label->setFixedHeight(28);
		label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		label->setWordWrap(false);
		label->setStyleSheet("QLabel { background: transparent; padding: 0px; }");
	}
	m_capturedBlackLabel->setToolTip(tr("Pieces captured by opponent"));
	m_capturedWhiteLabel->setToolTip(tr("Pieces captured by you"));
	m_ui->moveHistoryLayout->insertWidget(0, m_capturedBlackLabel);
	m_ui->moveHistoryLayout->addWidget(m_capturedWhiteLabel);
	updateCapturedPiecesDisplay();

	// Keep turn information beside the moves. The upper label belongs to the
	// opponent and the lower label belongs to the local player, regardless of
	// which colour each player has in this game.
	QLabel *opponentStatus = m_localplayer_turn == 0
	        ? m_ui->m_player2_result : m_ui->m_player1_result;
	QLabel *localStatus = m_localplayer_turn == 0
	        ? m_ui->m_player1_result : m_ui->m_player2_result;
	m_ui->gridLayout_2->removeWidget(m_ui->m_player1_result);
	m_ui->gridLayout_3->removeWidget(m_ui->m_player2_result);
	opponentStatus->setParent(m_ui->moveHistoryFrame);
	localStatus->setParent(m_ui->moveHistoryFrame);
	for (QLabel *label : {opponentStatus, localStatus}) {
		label->setFixedHeight(25);
		QSizePolicy policy = label->sizePolicy();
		policy.setRetainSizeWhenHidden(true);
		label->setSizePolicy(policy);
		label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		label->setContentsMargins(4, 0, 4, 0);
	}
	QHBoxLayout *opponentStatusLayout = new QHBoxLayout;
	opponentStatusLayout->setContentsMargins(0, 0, 0, 0);
	opponentStatusLayout->setSpacing(2);
	opponentStatusLayout->addWidget(opponentStatus, 1);
	QToolButton *settingsButton = new QToolButton(m_ui->moveHistoryFrame);
	settingsButton->setIcon(QIcon(":/images/settings.png"));
	settingsButton->setToolTip(tr("RetroChess settings"));
	settingsButton->setAccessibleName(tr("RetroChess settings"));
	settingsButton->setAutoRaise(true);
	settingsButton->setStyleSheet(
	        "QToolButton { border: none; background: transparent; padding: 2px; }");
	settingsButton->setFocusPolicy(Qt::NoFocus);
	settingsButton->setFixedSize(25, 25);
	settingsButton->setIconSize(QSize(18, 18));
	opponentStatusLayout->addWidget(settingsButton);
	m_ui->moveHistoryLayout->insertLayout(0, opponentStatusLayout);
	m_ui->moveHistoryLayout->addWidget(localStatus);
	connect(settingsButton, &QToolButton::clicked, this, [this]() {
		auto *dialog = new RetroChessSettingsDialog(this);
		connect(dialog, &QDialog::accepted, this, [this]() { refreshBoardTheme(); });
		dialog->show();
	});

	QHBoxLayout *gameControls = new QHBoxLayout;
	gameControls->setContentsMargins(2, 2, 2, 2);
	gameControls->setSpacing(2);
	QPushButton *abortButton = new QPushButton(tr("Abort"), m_ui->moveHistoryFrame);
	m_abortButton = abortButton;
	QPushButton *drawButton = new QPushButton(QString::fromUtf8("½ ") + tr("Draw"), m_ui->moveHistoryFrame);
	QPushButton *resignButton = new QPushButton(tr("Resign"), m_ui->moveHistoryFrame);
	QPushButton *debugButton = new QPushButton(
	        QIcon(":/images/bug.png"), QString(), m_ui->moveHistoryFrame);
	debugButton->setToolTip(tr("Debug"));
	debugButton->setAccessibleName(tr("Debug"));
	debugButton->setIconSize(QSize(18, 18));
	for (QPushButton *button : {abortButton, drawButton, resignButton}) {
		button->setMinimumWidth(0);
		button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		button->setStyleSheet("QPushButton { padding: 4px 2px; font-size: 10px; }");
		gameControls->addWidget(button);
	}
	debugButton->setFixedSize(25, 25);
	debugButton->setFlat(true);
	debugButton->setFocusPolicy(Qt::NoFocus);
	debugButton->setStyleSheet(
	        "QPushButton { border: none; background: transparent; padding: 2px; }");
	gameControls->addWidget(debugButton);
	abortButton->setToolTip(tr("Abort game"));
	drawButton->setToolTip(tr("Offer a draw or claim a rule-based draw"));
	resignButton->setToolTip(tr("Resign the game"));
	if (m_isSpectator) {
		abortButton->hide();
		drawButton->hide();
		resignButton->hide();
		QPushButton *flipButton = new QPushButton(tr("Flip Board"), m_ui->moveHistoryFrame);
		flipButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		flipButton->setStyleSheet("QPushButton { padding: 4px 2px; font-size: 11px; }");
		flipButton->setToolTip(tr("Flip board view"));
		gameControls->insertWidget(0, flipButton);
		connect(flipButton, &QPushButton::clicked, this, [this]() {
			m_flipped = !m_flipped;
			layoutChessBoard();
		});
	}
	m_ui->moveHistoryLayout->addLayout(gameControls);

	if (mIsGxs && !m_isSpectator) {
		// Shown when the opponent is gone (see checkOpponentConnection()).
		m_claimWinButton = new QPushButton(tr("Claim win"), m_ui->moveHistoryFrame);
		m_claimWinButton->setToolTip(tr("Your opponent is not responding. You can claim the win or keep waiting."));
		m_claimWinButton->hide();
		m_ui->moveHistoryLayout->addWidget(m_claimWinButton);
		connect(m_claimWinButton, &QPushButton::clicked, this, &RetroChessWindow::claimWin);

		m_lastConnectionCheck = QDateTime::currentMSecsSinceEpoch();
		QTimer *connectionTimer = new QTimer(this);
		connect(connectionTimer, &QTimer::timeout, this, &RetroChessWindow::checkOpponentConnection);
		connectionTimer->start(CONNECTION_CHECK_MS);
	}

	connect(abortButton, &QPushButton::clicked, this, [this]() {
		if (m_flag_finished || bothPlayersMoved()) return;
		QPointer<RetroChessWindow> self(this);
		const bool abort = QMessageBox::question(
		        this, tr("Abort game"), tr("Abort this game?")) == QMessageBox::Yes;
		if (!self || !abort || m_flag_finished) return;
		if (bothPlayersMoved()) { // the opponent moved while we were asked
			showGameStatus(tr("You can only abort until both players have moved. Use Resign instead."));
			return;
		}
		sendGameAction("abort");
		applyGameAction("abort", false);
	});
	connect(resignButton, &QPushButton::clicked, this, [this]() {
		if (m_flag_finished || (RetroChessSettings::confirmResignOrDraw() && QMessageBox::question(
		        this, tr("Resign"), tr("Are you sure you want to resign?")) != QMessageBox::Yes))
			return;
		sendGameAction("resign");
		applyGameAction("resign", false);
	});
	connect(drawButton, &QPushButton::clicked, this, [this]() {
		if (m_flag_finished) return;
		if (RetroChessSettings::confirmResignOrDraw() && QMessageBox::question(
		        this, tr("Draw"), tr("Are you sure you want to offer a draw?")) != QMessageBox::Yes)
			return;
		if (turn == m_localplayer_turn && canClaimThreefoldRepetition()) {
			sendGameAction("draw_repetition");
			applyGameAction("draw_repetition", false);
			return;
		}
		if (turn == m_localplayer_turn && canClaimFiftyMoveRule()) {
			sendGameAction("draw_fifty_move");
			applyGameAction("draw_fifty_move", false);
			return;
		}
		m_drawOfferPending = true;
		sendGameAction("draw_offer");
		m_ui->m_status_bar->setText(tr("Draw offer sent"));
		m_ui->m_status_bar->show();
	});
	connect(debugButton, &QPushButton::clicked, this, &RetroChessWindow::showChessDebugWindow);
	m_debugWidget = new ChessDebugWidget(
	        windowTitle(), [this]() { return currentFen(); }, this);

	// Sound players are created on first use (see soundPlayer()): five
	// QMediaPlayer/QAudioOutput pairs per game window were a sizeable part of
	// its memory, and most games only ever play two of the sounds.

	// Use a real bottom status bar so messages reserve layout space and never
	// overlap the resizable chess board.
	m_ui->gridLayout_4->removeWidget(m_ui->m_status_bar);
	m_gameStatusBar = new QStatusBar(this);
	m_gameStatusBar->setSizeGripEnabled(false);
	m_gameStatusBar->setFixedHeight(24);
	if (mIsGxs && !m_isSpectator)
		m_gameStatusBar->addWidget(new ChessSpectatorsWidget(mGxsId, m_gameStatusBar));
	m_ui->m_status_bar->setAlignment(Qt::AlignCenter);
	m_gameStatusBar->addWidget(m_ui->m_status_bar, 1);
	m_ui->gridLayout->addWidget(m_gameStatusBar, 1, 0);
	m_ui->gridLayout->setRowStretch(0, 1);
	m_ui->gridLayout->setRowStretch(1, 0);

	if (!mIsGxs) {
		// Direct games need separate lookup paths: getAvatarFromSslId() is for
		// remote peers, while our own node avatar comes from getOwnAvatar().
		QPixmap p1avatar;
		QPixmap p2avatar;
		if (rsPeers && rsChats) {
			const RsPeerId ownId = rsPeers->getOwnId();
			auto loadPeerAvatar = [&ownId](const RsPeerId &id, QPixmap &avatar) {
				if (id != ownId) {
					AvatarDefs::getAvatarFromSslId(id, avatar);
					return;
				}

				unsigned char *avatarData = nullptr;
				int avatarSize = 0;
				rsChats->getOwnNodeAvatarData(avatarData, avatarSize);
				if (avatarData)
					free(avatarData);
				if (avatarSize > 0)
					AvatarDefs::getOwnAvatar(avatar);
				else
					// Generate the familiar per-peer coloured fallback instead of
					// RetroShare's static blue missing-avatar image.
					AvatarDefs::getAvatarFromSslId(ownId, avatar);
			};
			loadPeerAvatar(p1id, p1avatar);
			loadPeerAvatar(p2id, p2avatar);
		}

		const QSize avatarSize(128, 128);
		auto setPeerAvatar = [&avatarSize](QLabel *label, const QPixmap &avatar) {
			label->setFixedSize(avatarSize);
			label->setAlignment(Qt::AlignCenter);
			label->setScaledContents(false);
			if (!avatar.isNull())
				label->setPixmap(avatar.scaled(
				        avatarSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
		};
		setPeerAvatar(m_ui->m_player1_avatar, p1avatar);
		setPeerAvatar(m_ui->m_player2_avatar, p2avatar);
	} else {
		// Resolve the identities displayed in the Black and White slots.
		QPixmap p1avatar, p2avatar;
		RsGxsId slot1Id, slot2Id;
		if (m_isSpectator) {
			// The watch host and our tunnel identity are not the two players.
			slot1Id = mSpectatorBlackId;
			slot2Id = mSpectatorWhiteId;
		} else if (m_localplayer_turn == 0) {
			// We are black (player 1 slot = us, player 2 slot = remote)
			slot1Id = mOwnGxsId;
			slot2Id = mGxsId;
		} else {
			// We are white (player 1 slot = remote, player 2 slot = us)
			slot1Id = mGxsId;
			slot2Id = mOwnGxsId;
		}

		if (!slot1Id.isNull())
			AvatarDefs::getAvatarFromGxsId(slot1Id, p1avatar);
		if (!slot2Id.isNull())
			AvatarDefs::getAvatarFromGxsId(slot2Id, p2avatar);

		const QSize avatarSize(128, 128);
		auto setGxsAvatar = [&avatarSize](QLabel *label, const QPixmap &avatar) {
			label->setFixedSize(avatarSize);
			label->setAlignment(Qt::AlignCenter);
			label->setScaledContents(false);
			label->setPixmap(avatar.scaled(
			        avatarSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
		};

		setGxsAvatar(m_ui->m_player1_avatar, p1avatar);
		setGxsAvatar(m_ui->m_player2_avatar, p2avatar);
	}

	// Re-apply the final player-panel order after every accessory has been
	// reparented. For Black, the Black/local frame belongs below the board and
	// the White/opponent frame above it.
	if (m_localplayer_turn == 0) {
		m_ui->gridLayout_4->removeWidget(m_ui->frame);
		m_ui->gridLayout_4->removeWidget(m_ui->frame_2);
		m_ui->gridLayout_4->addWidget(m_ui->frame_2, 0, 0);
		m_ui->gridLayout_4->addWidget(m_ui->frame, 5, 0);
		m_ui->gridLayout_4->invalidate();
		m_ui->gridLayout_4->activate();
	}

	//m_ui->m_move_record->setStyleSheet("QLabel {background-color: white;}");
}

void RetroChessWindow::closeEvent(QCloseEvent *event)
{
	if (m_isSpectator) {
		emit spectatorClosed(mGxsId, mGameId);
		QWidget::closeEvent(event);
		return;
	}
	auto gameRunning = [this]() {
		return !m_suppressLeave && m_flag_finished == 0 && !m_gameArchived;
	};
	if (gameRunning() && bothPlayersMoved()) {
		// The question spins a nested event loop: the game may end, or this
		// window may be destroyed, before it is answered.
		QPointer<RetroChessWindow> self(this);
		const bool leave = QMessageBox::question(
		        this, tr("Leave game"),
		        tr("If you leave now, you lose this game. Leave anyway?"),
		        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
		if (!self) return;
		if (!leave) {
			event->ignore();
			return;
		}
	}
	if (gameRunning() && bothPlayersMoved()) {
		// Leaving a running game is a loss. The receipt goes out before the
		// game is archived: the opponent's receipt alone does not count.
		m_flag_finished = 1;
		submitRatedResult(false);
		completeGameHistory(m_localplayer_turn == 1 ? "0-1" : "1-0", ChessEndReason::LocalLeft);
	} else if (!m_gameArchived) {
		m_flag_finished = 1;
		completeGameHistory("*", ChessEndReason::ClosedEarly);
	}
    // send leave message
    if (!m_suppressLeave && mIsGxs) {
        rsRetroChess->player_leave_gxs(this->mGxsId);
    } else if (!m_suppressLeave) {
        rsRetroChess->player_leave(mPeerId);
    }

    emit gameClosed(QString::fromStdString(mPeerId));

    QWidget::closeEvent(event);
}

bool RetroChessWindow::bothPlayersMoved() const
{
	// Counted by the position itself, so it also holds for a restored game.
	return m_fullmoveNumber > 1;
}

qint64 RetroChessWindow::claimAfterMs() const
{
	return m_timeControl.unlimited ? CLAIM_AFTER_UNLIMITED_MS : CLAIM_AFTER_TIMED_MS;
}

void RetroChessWindow::checkOpponentConnection()
{
	if (!rsRetroChess) return;
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const qint64 sinceLastCheck = qMax<qint64>(0, now - m_lastConnectionCheck);
	const qint64 previousCheck = m_lastConnectionCheck;
	m_lastConnectionCheck = now;

	// The resend timer gives up after a minute; a move or claim still waiting
	// is delivered here when the opponent comes back later.
	if (!m_unsentActions.isEmpty() && m_resendTimer && !m_resendTimer->isActive())
		flushUnsentActions();
	if (m_flag_finished != 0) return;

	bool connected = false;
	for (const RsGxsId &id : rsRetroChess->activeGxsTunnels())
		if (id == mGxsId) { connected = true; break; }

	// How long the connection was gone, to answer a claim of the opponent.
	// A long gap between two checks means that this computer was asleep.
	if (!m_outageStarted && sinceLastCheck > SLEEP_GAP_MS) m_outageStarted = previousCheck;
	if (!connected) {
		if (!m_outageStarted) m_outageStarted = now;
	} else if (m_outageStarted) {
		m_lastOutageMs = now - m_outageStarted;
		m_lastOutageEnded = now;
		m_outageStarted = 0;
		// GxsTunnel can drop a move it had accepted but not delivered when it
		// forgets the tunnel. Send it again while the opponent has not
		// answered it; he ignores a move he already has.
		if (turn != m_localplayer_turn && m_unsentActions.isEmpty() && !m_lastMoveAction.isEmpty()
		        && m_lastMoveAction.section(':', 1, 1).toInt() == int(m_boardHistory.size()) - 1) {
			appendDebugEvent(QString("TX repeated after an outage: %1").arg(m_lastMoveAction));
			sendGameAction(m_lastMoveAction);
		}
	}

	// How long we have been waiting for him. Only time that was really spent
	// waiting counts: not while asleep, and not while we are offline ourselves.
	const qint64 step = qMin<qint64>(sinceLastCheck, 2 * CONNECTION_CHECK_MS);
	if (connected) {
		m_opponentGoneMs = 0;
	} else {
		std::list<RsPeerId> online;
		if (rsPeers) rsPeers->getOnlineList(online);
		if (!online.empty()) m_opponentGoneMs += step;
	}

	// His clock is at zero here, but neither a move nor his "timeout" came.
	// While our own move is undelivered his clock is not really running.
	const ChessClockWidget *opponentClock = m_localplayer_turn == 1 ? m_blackClock : m_whiteClock;
	if (!m_timeControl.unlimited && opponentClock && opponentClock->isExpired()
	        && turn != m_localplayer_turn && m_unsentActions.isEmpty())
		m_opponentFlagMs += step;
	else
		m_opponentFlagMs = 0;

	const bool claimable = canClaimWin();
	if (m_claimWinButton && claimable != m_claimWinButton->isVisibleTo(this)) {
		m_claimWinButton->setVisible(claimable);
		if (claimable)
			showGameStatus(tr("Your opponent is not responding. You can claim the win or keep waiting."));
	}
}

bool RetroChessWindow::canClaimWin() const
{
	return mIsGxs && !m_isSpectator && m_flag_finished == 0 && !m_gameArchived
	        && bothPlayersMoved()
	        && (m_opponentGoneMs >= claimAfterMs() || m_opponentFlagMs >= FLAG_GRACE_MS);
}

void RetroChessWindow::claimWin()
{
	if (!canClaimWin()) return;
	QPointer<RetroChessWindow> self(this);
	const bool claim = QMessageBox::question(
	        this, tr("Claim win"), tr("End this game and claim the win?")) == QMessageBox::Yes;
	// The opponent may have come back while the question was open.
	if (!self || !claim || !canClaimWin()) return;
	const ChessEndReason::Code code = m_opponentFlagMs >= FLAG_GRACE_MS
	        ? ChessEndReason::Timeout : ChessEndReason::OpponentDisconnected;
	// Queued until he is reachable. The win is only rated once his side has
	// confirmed it with its own receipt.
	sendGameAction("claim_win");
	m_flag_finished = 1;
	m_suppressLeave = true;
	showGameResultDialog(true, false, code);
	emit gameEnded(QString::fromStdString(mPeerId));
}

bool RetroChessWindow::recentLongOutage() const
{
	// Both sides notice the loss at slightly different times.
	const qint64 needed = claimAfterMs() - 60 * 1000;
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	return (m_outageStarted && now - m_outageStarted >= needed)
	        || (m_lastOutageMs >= needed && now - m_lastOutageEnded <= 10 * 60 * 1000);
}

bool RetroChessWindow::ownClockNearlyExpired() const
{
	const ChessClockWidget *ownClock = m_localplayer_turn == 1 ? m_whiteClock : m_blackClock;
	return !m_timeControl.unlimited && ownClock && turn == m_localplayer_turn
	        && ownClock->remainingMs() <= 10 * 1000;
}

void RetroChessWindow::disOrange()
{
	int i;

	for(i=0; i<max; i++)
		tile[texp[i]/8][texp[i]%8]->tileDisplay();

}

void RetroChessWindow::validate_tile(int row, int col, int c)
{
	Q_UNUSED(c)
	showLivePosition();
	Tile *clickedtile = tile[col][row];
	clickedtile->validate(++count);
}

void RetroChessWindow::initChessBoard()
{
	QVBoxLayout *boardLayout = new QVBoxLayout(m_ui->m_chess_board);
	boardLayout->setContentsMargins(0, 0, 0, 0);
	boardLayout->setSpacing(0);
	m_chessBoard = new ChessBoard(m_ui->m_chess_board);
	boardLayout->addWidget(m_chessBoard);
	QWidget *baseWidget = m_chessBoard;
	m_chessBoard->setStateHandlers(
	        [this]() { return m_position.fen(); },
	        [this](const QString &fen, QString *error) {
			ChessPosition candidate = m_position;
			if (!candidate.loadFen(fen, error) || !loadFen(fen, error)) return false;
			m_position = candidate;
			return true;
		});
	connect(m_chessBoard, &ChessBoard::squareActivated,
	        this, &RetroChessWindow::activateBoardSquare);
	connect(m_chessBoard, &ChessBoard::moveProduced,
	        this, &RetroChessWindow::sendMoveAction);

	int i,j,k = 0;
	const bool flipped = m_flipped;

	//borderDisplay (border size: 552 * 552)
	{
		Border::outline( baseWidget,	0,		0,		0);
		Border::outline( baseWidget,	0,		BOARD_INNER_SIZE,	0);
		Border::outline( baseWidget,	0,		BORDER_SIZE,		1);
		Border::outline( baseWidget,	BOARD_INNER_SIZE,	BORDER_SIZE,		1);
	}

	//Create 64 tiles (allocating memories to the objects of Tile class)
	for(i = 0; i < 8; i++)
	{
		for(j=0; j<8; j++)
		{
			tile[i][j] = new Tile(baseWidget);
			tile[i][j]->setChessWindow( this );
			tile[i][j]->tileColor=(i+j)%2;
			tile[i][j]->piece=0;
			tile[i][j]->row=i;
			tile[i][j]->col=j;
			tile[i][j]->tileNum=k++;
			m_chessBoard->registerSquare(tile[i][j], tile[i][j]->tileNum);
			tile[i][j]->tileDisplay();
			const int displayRow = flipped ? 7 - i : i;
			const int displayCol = flipped ? 7 - j : j;
			tile[i][j]->setGeometry(
			        BORDER_SIZE + displayCol * TILE_SIZE,
			        BORDER_SIZE + displayRow * TILE_SIZE,
			        TILE_SIZE, TILE_SIZE);
			tile[i][j]->resize( TILE_SIZE, TILE_SIZE );
		}
	}

	// Board coordinates use the existing 20-pixel border, so they do not
	// increase the board or window dimensions.
	for (i = 0; i < 8; ++i) {
		const int boardIndex = flipped ? 7 - i : i;
		QLabel *rankLabel = new QLabel(QString::number(8 - boardIndex), baseWidget);
		rankLabel->setProperty("retroChessRankIndex", i);
		rankLabel->setGeometry(0, BORDER_SIZE + i * TILE_SIZE, BORDER_SIZE, TILE_SIZE);
		rankLabel->setAlignment(Qt::AlignCenter);
		rankLabel->setStyleSheet(
		        "QLabel { color: #353525; background: transparent; font-weight: bold; }");
		rankLabel->raise();

		QLabel *fileLabel = new QLabel(QString(QChar('a' + boardIndex)), baseWidget);
		fileLabel->setProperty("retroChessFileIndex", i);
		fileLabel->setGeometry(BORDER_SIZE + i * TILE_SIZE, BOARD_INNER_SIZE, TILE_SIZE, BORDER_SIZE);
		fileLabel->setAlignment(Qt::AlignCenter);
		fileLabel->setStyleSheet(
		        "QLabel { color: #353525; background: transparent; font-weight: bold; }");
		fileLabel->raise();
	}

	for (int b = 0; b < 2; ++b) {
		m_drawBadges[b] = new QLabel(baseWidget);
		m_drawBadges[b]->setAlignment(Qt::AlignCenter);
		m_drawBadges[b]->setText(QString::fromUtf8("½"));
		m_drawBadges[b]->setStyleSheet(
		        "QLabel {"
		        "  background-color: #45433f;"
		        "  color: #ffffff;"
		        "  font-weight: bold;"
		        "  font-size: 13px;"
		        "  border: 1px solid rgba(255, 255, 255, 0.45);"
		        "  border-radius: 11px;"
		        "  min-width: 22px;"
		        "  max-width: 22px;"
		        "  min-height: 22px;"
		        "  max-height: 22px;"
		        "}");
		m_drawBadges[b]->hide();
	}

	m_winnerBadge = new QLabel(baseWidget);
	m_winnerBadge->setAlignment(Qt::AlignCenter);
	m_winnerBadge->setStyleSheet(
	        "QLabel {"
	        "  background-color: #ffffff;"
	        "  color: #2e7d32;"
	        "  font-weight: bold;"
	        "  font-size: 11px;"
	        "  border: 1px solid #a5d6a7;"
	        "  border-radius: 9px;"
	        "  padding: 1px 7px;"
	        "}");
	m_winnerBadge->hide();

	m_loserBadge = new QLabel(baseWidget);
	m_loserBadge->setAlignment(Qt::AlignCenter);
	m_loserBadge->setStyleSheet(
	        "QLabel {"
	        "  background-color: #ffffff;"
	        "  color: #c62828;"
	        "  font-weight: bold;"
	        "  font-size: 11px;"
	        "  border: 1px solid #ef9a9a;"
	        "  border-radius: 9px;"
	        "  padding: 1px 7px;"
	        "}");
	m_loserBadge->hide();

	//white pawns
	for(j=0; j<8; j++)
	{
		tile[1][j]->piece=1;
		tile[1][j]->pieceColor=0;
		tile[1][j]->display('P');
	}

	//black pawns
	for(j=0; j<8; j++)
	{
		tile[6][j]->piece=1;
		tile[6][j]->pieceColor=1;
		tile[6][j]->display('P');
	}

	//white and black remaining elements
	for(j=0; j<8; j++)
	{
		tile[0][j]->piece=1;
		tile[0][j]->pieceColor=0;
		tile[7][j]->piece=1;
		tile[7][j]->pieceColor=1;
	}

	{
		tile[0][0]->display('R');
		tile[0][1]->display('H');
		tile[0][2]->display('B');
		tile[0][3]->display('Q');
		tile[0][4]->display('K');
		tile[0][5]->display('B');
		tile[0][6]->display('H');
		tile[0][7]->display('R');
	}


	{
		tile[7][0]->display('R');
		tile[7][1]->display('H');
		tile[7][2]->display('B');
		tile[7][3]->display('Q');
		tile[7][4]->display('K');
		tile[7][5]->display('B');
		tile[7][6]->display('H');
		tile[7][7]->display('R');
	}

	wR=7;
	wC=4;

	bR=0;
	bC=4;
	recordCurrentPosition();
	recordBoardSnapshot();
	QString positionError;
	if (!m_position.loadFen(currentFen(), &positionError))
		appendDebugEvent("POSITION INIT ERROR: " + positionError);
	baseWidget->setMaximumHeight(QWIDGETSIZE_MAX);
	baseWidget->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
	m_ui->m_chess_board->installEventFilter(this);
	layoutChessBoard();
}

QString RetroChessWindow::activeGameDescription() const
{
	return tr("White: %1 — Black: %2")
	        .arg(QString::fromUtf8(p2name.c_str()), QString::fromUtf8(p1name.c_str()));
}

void RetroChessWindow::activateBoardSquare(int square)
{
	if (square < 0 || square >= 64 || m_flag_finished
	        || m_isSpectator || m_localplayer_turn != turn) return;
	showLivePosition();
	Tile *destination = tile[square / 8][square % 8];
	const int fromTile = count == 1 && click1 ? click1->tileNum : -1;
	const char movedPiece = fromTile >= 0 ? click1->pieceName : 0;
	const bool destinationAttempt = fromTile >= 0 && destination != click1
	        && !(destination->piece && destination->pieceColor == turn);
	if (destinationAttempt) {
		ChessMove candidate;
		candidate.from = fromTile;
		candidate.to = square;
		if (movedPiece == 'P' && (square / 8 == 0 || square / 8 == 7))
			candidate.promotion = 'q';
		QString ruleError;
		if (!m_position.isLegalMove(candidate, &ruleError)) {
			appendDebugEvent(QString("REJECT model move %1: %2 FEN=%3")
			        .arg(candidate.uci(), ruleError, m_position.fen()));
			return;
		}
	}
	QPointer<RetroChessWindow> self(this);
	const bool moved = destination->validate(++count);
	if (!self) return;
	if (moved && fromTile >= 0) {
		const char promotion = movedPiece == 'P' && destination->pieceName != 'P'
		        ? destination->pieceName : '-';
		QString syncError;
		if (!m_position.loadFen(currentFen(), &syncError))
			appendDebugEvent("POSITION SYNC ERROR: " + syncError);
		m_chessBoard->notifyMoveProduced(fromTile, square, promotion);
	} else if (destinationAttempt) {
		appendDebugEvent(QString("REJECT local move tiles %1-%2 FEN=%3")
		        .arg(fromTile).arg(square).arg(currentFen()));
	} else if (count == 1 && click1 == destination) {
		appendDebugEvent(QString("SELECT tile=%1 FEN=%2")
		        .arg(square).arg(currentFen()));
	}
	m_chessBoard->setSelectedSquare(click1 ? click1->tileNum : -1);
}


int RetroChessWindow::chooser(Tile *tile_p)
{
	int flag = 0;
	switch(tile_p->pieceName)
	{
	case 'P':
		flag=validatePawn(tile_p);
		break;

	case 'R':
		flag=validateRook(tile_p);
		break;

	case 'H':
		flag=validateHorse(tile_p);
		break;

	case 'K':
		flag=validateKing(tile_p);
		break;

	case 'Q':
		flag=validateQueen(tile_p);
		break;

	case 'B':
		flag=validateBishop(tile_p);
		break;

	}

	// Piece validators above generate geometric moves. Remove moves which
	// would leave this player's king in check (including unsafe king moves).
	int legalCount = 0;
	for (int i = 0; i < max; ++i)
	{
		const int toRow = texp[i] / 8;
		const int toCol = texp[i] % 8;
		if (isLegalMove(tile_p->row, tile_p->col, toRow, toCol, tile_p->pieceColor))
			texp[legalCount++] = texp[i];
	}
	max = legalCount;
	flag = max > 0;

	orange();

	return flag;
}

//PAWN
int RetroChessWindow::validatePawn(Tile *tile_p)
{
	int row,col;

	row=tile_p->row;
	col=tile_p->col;
	int retVal=0;

	//White Pawn
	if(tile_p->pieceColor)
	{
		if(row-1>=0 && !tile[row-1][col]->piece)
		{
			/*int tnum = tile[row-1][col]->tileNum;
			std::cout << "tile: " << texp[max] << std::endl;
			int a = texp[max];
			texp[max] = tnum;
			max++;*/
			texp[max++]=tile[row-1][col]->tileNum;
			retVal=1;
		}

		if(row==6 && !tile[5][col]->piece && !tile[4][col]->piece)
		{
			texp[max++]=tile[row-2][col]->tileNum;
			retVal=1;
		}

		if(row-1>=0 && col-1>=0)
		{
			if(tile[row-1][col-1]->pieceColor!=tile_p->pieceColor && tile[row-1][col-1]->piece)
			{
				texp[max++]=tile[row-1][col-1]->tileNum;
				retVal=1;
			}
			else if (isEnPassantMove(row, col, row - 1, col - 1, tile_p->pieceColor))
			{
				texp[max++]=tile[row-1][col-1]->tileNum;
				retVal=1;
			}
		}

		if(row-1>=0 && col+1<=7)
		{
			if(tile[row-1][col+1]->pieceColor!=tile_p->pieceColor && tile[row-1][col+1]->piece)
			{
				texp[max++]=tile[row-1][col+1]->tileNum;
				retVal=1;
			}
			else if (isEnPassantMove(row, col, row - 1, col + 1, tile_p->pieceColor))
			{
				texp[max++]=tile[row-1][col+1]->tileNum;
				retVal=1;
			}
		}
	}
	else
	{
		if(row+1<=7 && !tile[row+1][col]->piece)
		{
			texp[max++]=tile[row+1][col]->tileNum;
			retVal=1;
		}

		if(row==1 && !tile[2][col]->piece && !tile[3][col]->piece)
		{
			texp[max++]=tile[row+2][col]->tileNum;
			retVal=1;
		}

		if(row+1<=7 && col-1>=0)
		{
			if(tile[row+1][col-1]->pieceColor!=tile_p->pieceColor && tile[row+1][col-1]->piece)
			{
				texp[max++]=tile[row+1][col-1]->tileNum;
				retVal=1;
			}
			else if (isEnPassantMove(row, col, row + 1, col - 1, tile_p->pieceColor))
			{
				texp[max++]=tile[row+1][col-1]->tileNum;
				retVal=1;
			}
		}

		if(row+1<=7 && col+1<=7)
		{
			if(tile[row+1][col+1]->pieceColor!=tile_p->pieceColor && tile[row+1][col+1]->piece)
			{
				texp[max++]=tile[row+1][col+1]->tileNum;
				retVal=1;
			}
			else if (isEnPassantMove(row, col, row + 1, col + 1, tile_p->pieceColor))
			{
				texp[max++]=tile[row+1][col+1]->tileNum;
				retVal=1;
			}
		}
	}

	return retVal;
}


//ROOK
int RetroChessWindow::validateRook(Tile *tile_p)
{
	int r,c;

	int retVal=0;

	r=tile_p->row;
	c=tile_p->col;
	while(r-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(c++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(c-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}


	return retVal;
}


//HORSE
int RetroChessWindow::validateHorse(Tile *tile_p)
{
	int r,c;
	int retVal=0;

	r=tile_p->row;
	c=tile_p->col;

	if(r-2>=0 && c-1>=0)
	{
		if(tile[r-2][c-1]->pieceColor!=tile_p->pieceColor || !tile[r-2][c-1]->piece)
		{
			texp[max++]=tile[r-2][c-1]->tileNum;
			retVal=1;
		}
	}

	if(r-2>=0 && c+1<=7)
	{
		if(tile[r-2][c+1]->pieceColor!=tile_p->pieceColor || !tile[r-2][c+1]->piece)
		{
			texp[max++]=tile[r-2][c+1]->tileNum;
			retVal=1;
		}
	}

	if(r-1>=0 && c-2>=0)
	{
		if(tile[r-1][c-2]->pieceColor!=tile_p->pieceColor || !tile[r-1][c-2]->piece)
		{
			texp[max++]=tile[r-1][c-2]->tileNum;
			retVal=1;
		}
	}

	if(r-1>=0 && c+2<=7)
	{
		if(tile[r-1][c+2]->pieceColor!=tile_p->pieceColor || !tile[r-1][c+2]->piece)
		{
			texp[max++]=tile[r-1][c+2]->tileNum;
			retVal=1;
		}
	}

	if(r+2<=7 && c+1<=7)
	{
		if(tile[r+2][c+1]->pieceColor!=tile_p->pieceColor || !tile[r+2][c+1]->piece)
		{
			texp[max++]=tile[r+2][c+1]->tileNum;
			retVal=1;
		}
	}

	if(r+2<=7 && c-1>=0)
	{
		if(tile[r+2][c-1]->pieceColor!=tile_p->pieceColor || !tile[r+2][c-1]->piece)
		{
			texp[max++]=tile[r+2][c-1]->tileNum;
			retVal=1;
		}
	}

	if(r+1<=7 && c-2>=0)
	{
		if(tile[r+1][c-2]->pieceColor!=tile_p->pieceColor || !tile[r+1][c-2]->piece)
		{
			texp[max++]=tile[r+1][c-2]->tileNum;
			retVal=1;
		}
	}

	if(r+1<=7 && c+2<=7)
	{
		if(tile[r+1][c+2]->pieceColor!=tile_p->pieceColor || !tile[r+1][c+2]->piece)
		{
			texp[max++]=tile[r+1][c+2]->tileNum;
			retVal=1;
		}
	}

	return retVal;
}


//KING
int RetroChessWindow::validateKing(Tile *tile_p)
{
	int r,c;
	int retVal=0;

	r=tile_p->row;
	c=tile_p->col;

	if(r-1>=0)
	{
		if(!tile[r-1][c]->piece || tile[r-1][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r-1][c]->tileNum;
			retVal=1;
		}
	}

	if(r+1<=7)
	{
		if(!tile[r+1][c]->piece || tile[r+1][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r+1][c]->tileNum;
			retVal=1;
		}
	}

	if(c-1>=0)
	{
		if(!tile[r][c-1]->piece || tile[r][c-1]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c-1]->tileNum;
			retVal=1;
		}
	}

	if(c+1<=7)
	{
		if(!tile[r][c+1]->piece || tile[r][c+1]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c+1]->tileNum;
			retVal=1;
		}
	}

	if(r-1>=0 && c-1>=0)
	{
		if(!tile[r-1][c-1]->piece || tile[r-1][c-1]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r-1][c-1]->tileNum;
			retVal=1;
		}
	}

	if(r-1>=0 && c+1<=7)
	{
		if(!tile[r-1][c+1]->piece || tile[r-1][c+1]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r-1][c+1]->tileNum;
			retVal=1;
		}
	}

	if(r+1<=7 && c-1>=0)
	{
		if(!tile[r+1][c-1]->piece || tile[r+1][c-1]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r+1][c-1]->tileNum;
			retVal=1;
		}
	}

	if(r+1<=7 && c+1<=7)
	{
		if(!tile[r+1][c+1]->piece || tile[r+1][c+1]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r+1][c+1]->tileNum;
			retVal=1;
		}
	}

	if (canCastle(tile_p->pieceColor, false))
	{
		texp[max++] = tile[r][2]->tileNum;
		retVal = 1;
	}
	if (canCastle(tile_p->pieceColor, true))
	{
		texp[max++] = tile[r][6]->tileNum;
		retVal = 1;
	}

	return retVal;
}


//QUEEN
int RetroChessWindow::validateQueen(Tile *tile_p)
{
	int r,c;

	int retVal=0;

	r=tile_p->row;
	c=tile_p->col;
	while(r-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(c++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(c-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r-->0 && c++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r-->0 && c-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r++<7 && c++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r++<7 && c-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}


	return retVal;
}

//BISHOP
int RetroChessWindow::validateBishop(Tile *tile_p)
{
	int r,c;
	int retVal=0;

	r=tile_p->row;
	c=tile_p->col;
	while(r-->0 && c++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r-->0 && c-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r++<7 && c++<7)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	r=tile_p->row;
	c=tile_p->col;
	while(r++<7 && c-->0)
	{
		if(!tile[r][c]->piece)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
		}

		else if(tile[r][c]->pieceColor==tile_p->pieceColor)
			break;

		else if(tile[r][c]->pieceColor!=tile_p->pieceColor)
		{
			texp[max++]=tile[r][c]->tileNum;
			retVal=1;
			break;
		}
	}

	return retVal;
}

// seems like "check" method is check "King"'s status in current situation. (alive or done)
// for help player to make decition to keep "King" alive.
int RetroChessWindow::check(Tile *tile_p)
{
	Q_UNUSED(tile_p)
	return isKingInCheck(turn) ? 1 : 0;
}

bool RetroChessWindow::isSquareAttacked(int row, int col, int attackingColor) const
{
	auto clearPath = [this](int fromRow, int fromCol, int toRow, int toCol) {
		const int rowStep = (toRow > fromRow) - (toRow < fromRow);
		const int colStep = (toCol > fromCol) - (toCol < fromCol);
		for (int r = fromRow + rowStep, c = fromCol + colStep;
		     r != toRow || c != toCol; r += rowStep, c += colStep)
			if (tile[r][c]->piece) return false;
		return true;
	};

	for (int r = 0; r < 8; ++r)
		for (int c = 0; c < 8; ++c)
		{
			const Tile *source = tile[r][c];
			if (!source->piece || source->pieceColor != attackingColor) continue;
			const int dr = row - r;
			const int dc = col - c;
			const int adr = qAbs(dr);
			const int adc = qAbs(dc);
			switch (source->pieceName)
			{
			case 'P':
				if (dr == (attackingColor ? -1 : 1) && adc == 1) return true;
				break;
			case 'H':
				if ((adr == 2 && adc == 1) || (adr == 1 && adc == 2)) return true;
				break;
			case 'K':
				if (qMax(adr, adc) == 1) return true;
				break;
			case 'B':
				if (adr == adc && adr && clearPath(r, c, row, col)) return true;
				break;
			case 'R':
				if (((dr == 0) != (dc == 0)) && clearPath(r, c, row, col)) return true;
				break;
			case 'Q':
				if (((adr == adc && adr) || ((dr == 0) != (dc == 0)))
				        && clearPath(r, c, row, col)) return true;
				break;
			}
		}
	return false;
}

bool RetroChessWindow::isKingInCheck(int color) const
{
	for (int r = 0; r < 8; ++r)
		for (int c = 0; c < 8; ++c)
			if (tile[r][c]->piece && tile[r][c]->pieceColor == color
			        && tile[r][c]->pieceName == 'K')
				return isSquareAttacked(r, c, 1 - color);
	return true; // A malformed position without a king cannot continue.
}

bool RetroChessWindow::isEnPassantMove(
		int fromRow, int fromCol, int toRow, int toCol, int color) const
{
	if (m_enPassantPawnTile < 0 || toRow < 0 || toRow > 7 || toCol < 0 || toCol > 7)
		return false;
	const int direction = color ? -1 : 1;
	if (toRow - fromRow != direction || qAbs(toCol - fromCol) != 1
	        || tile[toRow][toCol]->piece)
		return false;
	const Tile *vulnerablePawn = tile[fromRow][toCol];
	return vulnerablePawn->tileNum == m_enPassantPawnTile
	        && vulnerablePawn->piece && vulnerablePawn->pieceName == 'P'
	        && vulnerablePawn->pieceColor != color;
}

void RetroChessWindow::updateEnPassantTarget(int fromTile, int toTile, char movedPiece)
{
	const int fromRow = fromTile / 8;
	const int toRow = toTile / 8;
	m_enPassantPawnTile = movedPiece == 'P' && qAbs(toRow - fromRow) == 2
	        ? toTile : -1;
}

bool RetroChessWindow::canCastle(int color, bool kingSide) const
{
	const int row = color ? 7 : 0;
	const int side = kingSide ? 1 : 0;
	const int rookCol = kingSide ? 7 : 0;
	const int step = kingSide ? 1 : -1;
	const int throughCol = 4 + step;
	const int destinationCol = 4 + 2 * step;

	if (m_kingMoved[color] || m_rookMoved[color][side]) return false;
	const Tile *king = tile[row][4];
	const Tile *rook = tile[row][rookCol];
	if (!king->piece || king->pieceName != 'K' || king->pieceColor != color
	        || !rook->piece || rook->pieceName != 'R' || rook->pieceColor != color)
		return false;

	for (int col = 4 + step; col != rookCol; col += step)
		if (tile[row][col]->piece) return false;

	const int opponent = 1 - color;
	return !isSquareAttacked(row, 4, opponent)
	        && !isSquareAttacked(row, throughCol, opponent)
	        && !isSquareAttacked(row, destinationCol, opponent);
}

bool RetroChessWindow::isCastlingMove(
		int fromRow, int fromCol, int toRow, int toCol, int color) const
{
	return fromRow == (color ? 7 : 0) && toRow == fromRow && fromCol == 4
	        && (toCol == 2 || toCol == 6) && canCastle(color, toCol == 6);
}

void RetroChessWindow::performCastlingRookMove(int row, bool kingSide)
{
	Tile *rookFrom = tile[row][kingSide ? 7 : 0];
	Tile *rookTo = tile[row][kingSide ? 5 : 3];
	rookTo->piece = 1;
	rookTo->pieceColor = rookFrom->pieceColor;
	rookTo->pieceName = 'R';
	rookFrom->piece = 0;
	rookFrom->display('R');
	rookFrom->tileDisplay();
	rookTo->display('R');
	rookTo->tileDisplay();
}

void RetroChessWindow::updateCastlingRights(
		int fromTile, int toTile, char movedPiece,
		char capturedPiece, int capturedColor)
{
	const int fromRow = fromTile / 8;
	const int fromCol = fromTile % 8;
	const int movedColor = tile[toTile / 8][toTile % 8]->pieceColor;
	if (movedPiece == 'K')
		m_kingMoved[movedColor] = true;
	else if (movedPiece == 'R') {
		if (fromRow == 0 && (fromCol == 0 || fromCol == 7))
			m_rookMoved[0][fromCol == 7 ? 1 : 0] = true;
		else if (fromRow == 7 && (fromCol == 0 || fromCol == 7))
			m_rookMoved[1][fromCol == 7 ? 1 : 0] = true;
	}

	if (capturedPiece == 'R') {
		const int toRow = toTile / 8;
		const int toCol = toTile % 8;
		if (toRow == (capturedColor ? 7 : 0) && (toCol == 0 || toCol == 7))
			m_rookMoved[capturedColor][toCol == 7 ? 1 : 0] = true;
	}
}

char RetroChessWindow::promotionChoiceForPawn(int color)
{
	if (color == m_localplayer_turn && RetroChessSettings::alwaysPromoteToQueen())
		return 'Q';
	if (color != m_localplayer_turn) {
		const char choice = m_pendingPromotionChoice;
		m_pendingPromotionChoice = 0;
		return choice == 'Q' || choice == 'R' || choice == 'B' || choice == 'H'
		        ? choice : 'Q';
	}

	// Deliberately parentless: exec() is application-modal anyway, and a
	// stack-allocated child would be double-destroyed if this window got
	// deleted while the nested event loop below is running.
	QDialog dialog;
	dialog.setWindowTitle(tr("Pawn promotion"));
	QVBoxLayout layout(&dialog);
	layout.addWidget(new QLabel(tr("Promote pawn to:"), &dialog));

	QComboBox choices(&dialog);
	choices.setIconSize(QSize(36, 36));
	choices.setMinimumWidth(220);
	const QChar colorCode = color ? 'w' : 'b';
	auto addChoice = [&choices, colorCode](const QString &name, QChar resourceCode, char gameCode) {
		choices.addItem(
		        QIcon(RetroChessSettings::pieceResource(colorCode, resourceCode)),
		        name, QString(QChar(gameCode)));
	};
	addChoice(tr("Queen"), 'Q', 'Q');
	addChoice(tr("Rook"), 'R', 'R');
	addChoice(tr("Bishop"), 'B', 'B');
	addChoice(tr("Knight"), 'N', 'H');
	layout.addWidget(&choices);

	QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout.addWidget(&buttons);

	char choice = 'Q';
	QPointer<RetroChessWindow> self(this);
	if (dialog.exec() == QDialog::Accepted)
		choice = choices.currentData().toString().at(0).toLatin1();
	// Network slots processed by the nested loop may have destroyed this
	// window. The promotion choice now travels inside the move action, so
	// nothing must be sent from here.
	if (!self)
		return 'Q';
	return choice;
}

bool RetroChessWindow::isPseudoLegalMove(
		int fromRow, int fromCol, int toRow, int toCol, int color) const
{
	if (fromRow < 0 || fromRow > 7 || fromCol < 0 || fromCol > 7
	        || toRow < 0 || toRow > 7 || toCol < 0 || toCol > 7
	        || (fromRow == toRow && fromCol == toCol)) return false;
	const Tile *source = tile[fromRow][fromCol];
	const Tile *target = tile[toRow][toCol];
	if (!source->piece || source->pieceColor != color
	        || (target->piece && target->pieceColor == color)
	        || (target->piece && target->pieceName == 'K')) return false;

	const int dr = toRow - fromRow;
	const int dc = toCol - fromCol;
	const int adr = qAbs(dr);
	const int adc = qAbs(dc);
	auto clearPath = [this](int fr, int fc, int tr, int tc) {
		const int rs = (tr > fr) - (tr < fr);
		const int cs = (tc > fc) - (tc < fc);
		for (int r = fr + rs, c = fc + cs; r != tr || c != tc; r += rs, c += cs)
			if (tile[r][c]->piece) return false;
		return true;
	};

	switch (source->pieceName)
	{
	case 'P': {
		const int direction = color ? -1 : 1;
		const int startRow = color ? 6 : 1;
		if (dc == 0 && !target->piece && dr == direction) return true;
		if (dc == 0 && !target->piece && fromRow == startRow && dr == 2 * direction
		        && !tile[fromRow + direction][fromCol]->piece) return true;
		return adc == 1 && dr == direction
		        && (target->piece || isEnPassantMove(fromRow, fromCol, toRow, toCol, color));
	}
	case 'H': return (adr == 2 && adc == 1) || (adr == 1 && adc == 2);
	case 'K': return qMax(adr, adc) == 1
	        || isCastlingMove(fromRow, fromCol, toRow, toCol, color);
	case 'B': return adr == adc && adr && clearPath(fromRow, fromCol, toRow, toCol);
	case 'R': return ((dr == 0) != (dc == 0)) && clearPath(fromRow, fromCol, toRow, toCol);
	case 'Q': return ((adr == adc && adr) || ((dr == 0) != (dc == 0)))
	                 && clearPath(fromRow, fromCol, toRow, toCol);
	default: return false;
	}
}

bool RetroChessWindow::isLegalMove(
		int fromRow, int fromCol, int toRow, int toCol, int color)
{
	if (!isPseudoLegalMove(fromRow, fromCol, toRow, toCol, color)) return false;
	Tile *source = tile[fromRow][fromCol];
	Tile *target = tile[toRow][toCol];
	const int targetPiece = target->piece;
	const int targetColor = target->pieceColor;
	const char targetName = target->pieceName;
	const int sourcePiece = source->piece;
	const int sourceColor = source->pieceColor;
	const char sourceName = source->pieceName;
	Tile *enPassantPawn = nullptr;
	int enPassantPiece = 0;
	int enPassantColor = 0;
	char enPassantName = 0;
	if (sourceName == 'P' && isEnPassantMove(fromRow, fromCol, toRow, toCol, color)) {
		enPassantPawn = tile[fromRow][toCol];
		enPassantPiece = enPassantPawn->piece;
		enPassantColor = enPassantPawn->pieceColor;
		enPassantName = enPassantPawn->pieceName;
		enPassantPawn->piece = 0;
	}

	source->piece = 0;
	target->piece = 1;
	target->pieceColor = sourceColor;
	target->pieceName = sourceName;
	const bool legal = !isKingInCheck(color);
	source->piece = sourcePiece;
	source->pieceColor = sourceColor;
	source->pieceName = sourceName;
	target->piece = targetPiece;
	target->pieceColor = targetColor;
	target->pieceName = targetName;
	if (enPassantPawn) {
		enPassantPawn->piece = enPassantPiece;
		enPassantPawn->pieceColor = enPassantColor;
		enPassantPawn->pieceName = enPassantName;
	}
	return legal;
}

bool RetroChessWindow::hasAnyLegalMove(int color)
{
	for (int fromRow = 0; fromRow < 8; ++fromRow)
		for (int fromCol = 0; fromCol < 8; ++fromCol)
			if (tile[fromRow][fromCol]->piece && tile[fromRow][fromCol]->pieceColor == color)
				for (int toRow = 0; toRow < 8; ++toRow)
					for (int toCol = 0; toCol < 8; ++toCol)
						if (isLegalMove(fromRow, fromCol, toRow, toCol, color)) return true;
	return false;
}

bool RetroChessWindow::isDeadPosition() const
{
	int bishops = 0;
	int knights = 0;
	int bishopSquareColor = -1;

	for (int row = 0; row < 8; ++row) {
		for (int col = 0; col < 8; ++col) {
			const Tile *square = tile[row][col];
			if (!square->piece || square->pieceName == 'K') continue;

			switch (square->pieceName) {
			case 'B': {
				++bishops;
				const int color = (row + col) % 2;
				if (bishopSquareColor < 0)
					bishopSquareColor = color;
				else if (bishopSquareColor != color)
					return false;
				break;
			}
			case 'H':
				++knights;
				break;
			default:
				// A pawn, rook or queen always leaves mating material.
				return false;
			}
		}
	}

	// K vs K, K+B vs K, and K+N vs K.
	if (bishops + knights <= 1) return true;

	// With no knights and every bishop confined to the same square color,
	// neither side can ever mate (including positions with promoted bishops).
	return knights == 0 && bishops > 0;
}

QString RetroChessWindow::currentPositionKey()
{
	QString key;
	key.reserve(80);
	for (int row = 0; row < 8; ++row) {
		for (int col = 0; col < 8; ++col) {
			const Tile *square = tile[row][col];
			if (!square->piece) {
				key += '.';
				continue;
			}
			QChar piece(square->pieceName);
			key += square->pieceColor ? piece.toUpper() : piece.toLower();
		}
	}

	key += turn ? " w " : " b ";
	key += !m_kingMoved[1] && !m_rookMoved[1][1] ? 'K' : '-';
	key += !m_kingMoved[1] && !m_rookMoved[1][0] ? 'Q' : '-';
	key += !m_kingMoved[0] && !m_rookMoved[0][1] ? 'k' : '-';
	key += !m_kingMoved[0] && !m_rookMoved[0][0] ? 'q' : '-';
	key += ' ';

	// En-passant changes the position only when it gives the side to move an
	// actual legal move; otherwise the available moves are identical.
	int enPassantDestination = -1;
	if (m_enPassantPawnTile >= 0) {
		const int pawnRow = m_enPassantPawnTile / 8;
		const int pawnCol = m_enPassantPawnTile % 8;
		const int destinationRow = pawnRow + (turn ? -1 : 1);
		for (int offset : {-1, 1}) {
			const int fromCol = pawnCol + offset;
			if (fromCol < 0 || fromCol > 7 || destinationRow < 0 || destinationRow > 7)
				continue;
			const Tile *candidate = tile[pawnRow][fromCol];
			if (candidate->piece && candidate->pieceName == 'P'
			        && candidate->pieceColor == turn
			        && isLegalMove(pawnRow, fromCol, destinationRow, pawnCol, turn)) {
				enPassantDestination = destinationRow * 8 + pawnCol;
				break;
			}
		}
	}
	key += enPassantDestination < 0 ? "-" : QString::number(enPassantDestination);
	return key;
}

void RetroChessWindow::recordCurrentPosition()
{
	const QString key = currentPositionKey();
	m_positionOccurrences.insert(key, m_positionOccurrences.value(key) + 1);
}

bool RetroChessWindow::canClaimThreefoldRepetition()
{
	return m_positionOccurrences.value(currentPositionKey()) >= 3;
}

void RetroChessWindow::updateHalfmoveClock(char movedPiece, bool capture)
{
	m_halfmoveClock = movedPiece == 'P' || capture ? 0 : m_halfmoveClock + 1;
}

bool RetroChessWindow::canClaimFiftyMoveRule() const
{
	return m_halfmoveClock >= 100;
}

void RetroChessWindow::highlightCheckedKing(int color)
{
	for (int row = 0; row < 8; ++row)
		for (int col = 0; col < 8; ++col)
		{
			Tile *king = tile[row][col];
			if (!king->piece || king->pieceColor != color || king->pieceName != 'K')
				continue;

			const int kingTile = king->tileNum;
			if (m_checkedKingTile >= 0 && m_checkedKingTile != kingTile)
				tile[m_checkedKingTile / 8][m_checkedKingTile % 8]->tileDisplay();
			m_checkedKingTile = kingTile;

			const RetroChessBoardTheme theme = RetroChessSettings::boardTheme();
			const QColor squareColor = king->tileColor ? theme.dark : theme.light;
			king->setStyleSheet(QString(
			        "QLabel { background: qradialgradient("
			        "cx:0.5, cy:0.5, radius:0.68, fx:0.5, fy:0.5, "
			        "stop:0 rgba(255, 30, 30, 245), "
			        "stop:0.42 rgba(238, 45, 45, 220), "
			        "stop:0.72 rgba(220, 65, 65, 105), "
			        "stop:1 %1); }").arg(squareColor.name()));
			return;
		}
}

void RetroChessWindow::clearKingCheckHighlight()
{
	if (m_checkedKingTile < 0) return;
	tile[m_checkedKingTile / 8][m_checkedKingTile % 8]->tileDisplay();
	m_checkedKingTile = -1;
	// If the restored king square is part of the latest move, preserve that
	// theme-specific last-move highlight.
	drawLastMove();
}

void RetroChessWindow::orange()
{
	const RetroChessBoardTheme theme = RetroChessSettings::boardTheme();
	for (int i = 0; i < max; ++i)
	{
		Tile *destination = tile[texp[i] / 8][texp[i] % 8];
		const QColor square = destination->tileColor ? theme.dark : theme.light;
		QColor marker("#3f8148");
		marker.setAlpha(180);

		QString gradient;
		if (destination->piece)
		{
			// A broad, soft outer ring keeps the captured piece fully visible.
			QColor captureMarker("#7aaa62");
			captureMarker.setAlpha(120);
			gradient = QString(
			        "qradialgradient(cx:0.5, cy:0.5, radius:0.80, fx:0.5, fy:0.5, "
			        "stop:0 %1, stop:0.62 %1, stop:0.64 %2, "
			        "stop:0.95 %2, stop:0.97 %1, stop:1 %1)")
			        .arg(square.name(), captureMarker.name(QColor::HexArgb));
		}
		else
		{
			// Empty legal squares use a small translucent destination dot.
			gradient = QString(
			        "qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5, "
			        "stop:0 %1, stop:0.36 %1, stop:0.38 %2, stop:1 %2)")
			        .arg(marker.name(QColor::HexArgb), square.name());
		}
		destination->setStyleSheet(QString("QLabel { background: %1; }").arg(gradient));
	}
}

void RetroChessWindow::recordLastMove(int tile_num)
{
    this->m_last_move_que.push_back(tile_num);
}

void RetroChessWindow::refreshBoardTheme()
{
	for (int index = 0; index < m_move_history.size(); ++index) {
		const int column = index % 2 + 1;
		m_moveTable->setItem(index / 2, column, createMoveTableItem(m_move_history[index], column == 1));
	}
	const QColor borderColor = RetroChessSettings::boardTheme().dark.lighter(135);
	const QString borderStyle = QString(
	        "QLabel { background-color: %1; color: black; }")
	        .arg(borderColor.name());
	const QList<QLabel*> labels = findChildren<QLabel*>();
	for (QLabel *label : labels)
		if (label->property("retroChessBoardBorder").toBool())
			label->setStyleSheet(borderStyle);

	for (int row = 0; row < 8; ++row)
		for (int column = 0; column < 8; ++column)
			if (tile[row][column])
				tile[row][column]->tileDisplay();

	if (!m_boardHistory.isEmpty() && m_viewedHistoryPly >= 0)
		showHistoryPly(m_viewedHistoryPly);
	else {
		drawLastMove();
		updateCapturedPiecesDisplay();
	}
}

void RetroChessWindow::closeForRematch()
{
    m_suppressLeave = true;
    close();
}

void RetroChessWindow::showGameResultDialog(
        bool localWon, bool draw, ChessEndReason::Code code, const QString &message)
{
    // A resignation and an agreed draw have their own, friendlier texts below.
    const QString reason = !message.isEmpty() ? message
            : (code == ChessEndReason::Resignation || code == ChessEndReason::Agreement
                       ? QString() : ChessEndReason::text(code));

    if (m_whiteClock) m_whiteClock->stopClock();
    if (m_blackClock) m_blackClock->stopClock();

    if (m_resultPopupShown)
        return;
    m_resultPopupShown = true;

    if (m_isSpectator) {
        if (RetroChessSettings::gameResultSoundEnabled()) {
            QMediaPlayer *resultSound = draw ? soundPlayer(m_drawSound, "qrc:/sound/Draw.mp3", 80)
                                             : soundPlayer(m_victorySound, "qrc:/sound/victory.mp3", 80);
            if (resultSound) {
                resultSound->stop();
                resultSound->setPosition(0);
                resultSound->play();
            }
        }
        QDialog *dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(tr("Game over"));
        dialog->setModal(true);
        dialog->setMinimumWidth(390);
        dialog->setStyleSheet(
            "QDialog { background: #282725; color: white; }"
            "QLabel#resultTitle { font-size: 25px; font-weight: bold; color: white; background: transparent; }"
            "QLabel#resultText { font-size: 15px; color: #d6d6d6; background: transparent; }"
            "QPushButton { min-height: 38px; padding: 4px 22px; font-size: 15px; "
            "background: #3a3937; color: white; border: 1px solid #555; border-radius: 5px; }"
            "QPushButton:hover { background: #4b7f2b; }"
            "QPushButton:disabled { color: #888; background: #333; }");

        QVBoxLayout *layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(24, 20, 24, 20);
        layout->setSpacing(14);

        QLabel *title = new QLabel(draw ? tr("Draw") : tr("Game over"), dialog);
        title->setObjectName("resultTitle");
        title->setAlignment(Qt::AlignCenter);
        QLabel *messageLabel = new QLabel(!reason.isEmpty() ? reason : (draw ? tr("The game ended in a draw.") : tr("The game is over.")), dialog);
        messageLabel->setObjectName("resultText");
        messageLabel->setAlignment(Qt::AlignCenter);
        layout->addWidget(title);
        layout->addWidget(messageLabel);

        QHBoxLayout *buttons = new QHBoxLayout;
        QPushButton *closeButton = new QPushButton(tr("Close"), dialog);
        buttons->addWidget(closeButton);
        layout->addLayout(buttons);

        connect(closeButton, &QPushButton::clicked, dialog, &QDialog::close);
        dialog->show();
        return;
    }

	submitRatedResult(localWon, draw);
	const int winningColor = localWon ? m_localplayer_turn : 1 - m_localplayer_turn;
	completeGameHistory(
	        draw ? "1/2-1/2" : (winningColor == 1 ? "1-0" : "0-1"), code, message);
	if (RetroChessSettings::gameResultSoundEnabled()) {
		QMediaPlayer *resultSound = draw ? soundPlayer(m_drawSound, "qrc:/sound/Draw.mp3", 80)
		        : (localWon ? soundPlayer(m_victorySound, "qrc:/sound/victory.mp3", 80)
		                    : soundPlayer(m_defeatSound, "qrc:/sound/Defeat.mp3", 80));
		if (resultSound) {
			resultSound->stop();
			resultSound->setPosition(0);
			resultSound->play();
		}
	}

    QDialog *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Game over"));
    dialog->setModal(true);
    dialog->setMinimumWidth(390);
    dialog->setStyleSheet(
        "QDialog { background: #282725; color: white; }"
        "QLabel#resultTitle { font-size: 25px; font-weight: bold; color: white; background: transparent; }"
        "QLabel#resultText { font-size: 15px; color: #d6d6d6; background: transparent; }"
        "QPushButton { min-height: 38px; padding: 4px 22px; font-size: 15px; "
        "background: #3a3937; color: white; border: 1px solid #555; border-radius: 5px; }"
        "QPushButton:hover { background: #4b7f2b; }"
        "QPushButton:disabled { color: #888; background: #333; }");

    QVBoxLayout *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(14);

    QLabel *title = new QLabel(draw ? tr("Draw") : (localWon ? tr("You won!") : tr("You lost")), dialog);
    title->setObjectName("resultTitle");
    title->setAlignment(Qt::AlignCenter);
    QLabel *messageLabel = new QLabel(!reason.isEmpty() ? reason : (draw ? tr("The game ended in a draw.")
                                      : (localWon ? tr("Congratulations — the game is over.")
                                                  : tr("The game is over. Ready for another one?"))), dialog);
    messageLabel->setObjectName("resultText");
    messageLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);
    layout->addWidget(messageLabel);

    QHBoxLayout *buttons = new QHBoxLayout;
    QPushButton *lobbyButton = new QPushButton(tr("Chess lobby"), dialog);
    QPushButton *rematchButton = new QPushButton(tr("Rematch"), dialog);
    buttons->addWidget(lobbyButton);
    buttons->addWidget(rematchButton);
    layout->addLayout(buttons);

    connect(lobbyButton, &QPushButton::clicked, this, [this, dialog]() {
        dialog->close();
        close();
    });
    connect(rematchButton, &QPushButton::clicked, this, [this, dialog]() {
        dialog->close();
        if (mIsGxs)
            emit rematchRequested(mGxsId, m_localplayer_turn);
        else
            emit rematchRequestedPeer(QString::fromStdString(mPeerId), m_localplayer_turn);
    });
    dialog->show();
}

void RetroChessWindow::showSpectatorResult(
        const QString &result, const QString &reason, ChessEndReason::Code code)
{
    m_flag_finished = 1;
    m_suppressLeave = true;
    QString winnerName;
    if (result == "1-0")
        winnerName = QString::fromUtf8(p2name.c_str());
    else if (result == "0-1")
        winnerName = QString::fromUtf8(p1name.c_str());

    // Store the result as a completed game so the board badges and result bar
    // are rendered in spectator mode too.
    completeGameHistory(result, code, reason);

    QString message;
    bool isDraw = (result == "1/2-1/2");
    if (result == "1-0")
        message = tr("%1 won the game %2").arg(winnerName,
                !reason.isEmpty() ? reason : QString());
    else if (result == "0-1")
        message = tr("%1 won the game %2").arg(winnerName,
                !reason.isEmpty() ? reason : QString());
    else if (isDraw)
        message = !reason.isEmpty() ? tr("Draw: %1").arg(reason) : tr("Draw");
    else
        message = !reason.isEmpty() ? reason : tr("Game ended");

    m_ui->m_status_bar->setText(message);
    m_ui->m_status_bar->show();
    showGameResultDialog(false, isDraw, code, message);
}

void RetroChessWindow::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	layoutChessBoard();
	if (!m_boardHistory.isEmpty() && m_viewedHistoryPly >= 0)
		updateCapturedPiecesForPly(m_viewedHistoryPly);
	else
		updateCapturedPiecesDisplay();
}

bool RetroChessWindow::eventFilter(QObject *watched, QEvent *event)
{
	if (m_ui && (watched == m_ui->m_player1_name || watched == m_ui->m_player2_name)
	        && (event->type() == QEvent::Resize || event->type() == QEvent::Show
	            || event->type() == QEvent::FontChange
	            || event->type() == QEvent::StyleChange))
		updatePlayerNameLabel(static_cast<QLabel *>(watched));
	if (m_ui && watched == m_ui->m_chess_board && event->type() == QEvent::Resize)
		layoutChessBoard();
	return QWidget::eventFilter(watched, event);
}

void RetroChessWindow::layoutChessBoard()
{
	if (!m_ui || !m_chessBoard || !tile[0][0]) return;
	QWidget *board = m_chessBoard;
	QWidget *boardContainer = m_ui->m_chess_board;
	const QMargins margins = m_ui->gridLayout->contentsMargins();
	const int panelSpacing = 2 * m_ui->gameAreaLayout->spacing();
	const int availableBoardWidth = width() - margins.left() - margins.right()
	        - PLAYER_PANEL_WIDTH - MOVES_PANEL_WIDTH - panelSpacing;
	const int availableSide = qMax(
	        BOARD_FULL_SIZE,
	        qMin(availableBoardWidth, m_ui->gameArea->height()));
	// Do not use setFixedWidth()/setFixedSize() here. Enlarging a fixed size while
	// maximized propagates into the top-level minimum size hint and prevents the
	// window from returning to its original restored geometry.
	boardContainer->setMinimumSize(BOARD_FULL_SIZE, BOARD_FULL_SIZE);
	boardContainer->setMaximumSize(availableSide, availableSide);
	board->setMinimumSize(BOARD_FULL_SIZE, BOARD_FULL_SIZE);
	board->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
	board->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	const int actualAvailableSide = qMin(board->width(), board->height());
	const int tileSize = qMax(1, (actualAvailableSide - 2 * BORDER_SIZE) / 8);
	const int boardSide = 2 * BORDER_SIZE + 8 * tileSize;
	const int offsetX = (board->width() - boardSide) / 2;
	const int offsetY = (board->height() - boardSide) / 2;
	const bool flipped = m_flipped;

	for (int row = 0; row < 8; ++row)
		for (int col = 0; col < 8; ++col) {
			Tile *square = tile[row][col];
			const int displayRow = flipped ? 7 - row : row;
			const int displayCol = flipped ? 7 - col : col;
			square->setGeometry(
			        offsetX + BORDER_SIZE + displayCol * tileSize,
			        offsetY + BORDER_SIZE + displayRow * tileSize,
			        tileSize, tileSize);
			if (square->piece) square->display(square->pieceName);
		}

	const QList<QLabel*> labels = board->findChildren<QLabel*>(
	        QString(), Qt::FindDirectChildrenOnly);
	for (QLabel *label : labels) {
		const QString side = label->property("retroChessBorderSide").toString();
		if (side == "top")
			label->setGeometry(offsetX, offsetY, boardSide, BORDER_SIZE);
		else if (side == "bottom")
			label->setGeometry(offsetX, offsetY + BORDER_SIZE + 8 * tileSize,
			                   boardSide, BORDER_SIZE);
		else if (side == "left")
			label->setGeometry(offsetX, offsetY + BORDER_SIZE, BORDER_SIZE, 8 * tileSize);
		else if (side == "right")
			label->setGeometry(offsetX + BORDER_SIZE + 8 * tileSize,
			                   offsetY + BORDER_SIZE, BORDER_SIZE, 8 * tileSize);

		const QVariant rankIndex = label->property("retroChessRankIndex");
		if (rankIndex.isValid())
			label->setGeometry(offsetX, offsetY + BORDER_SIZE + rankIndex.toInt() * tileSize,
			                   BORDER_SIZE, tileSize);
		const QVariant fileIndex = label->property("retroChessFileIndex");
		if (fileIndex.isValid())
			label->setGeometry(offsetX + BORDER_SIZE + fileIndex.toInt() * tileSize,
			                   offsetY + BORDER_SIZE + 8 * tileSize, tileSize, BORDER_SIZE);
	}
	updateEndGameBadges(m_viewedHistoryPly);
}

void RetroChessWindow::recordBoardSnapshot(int fromTile, int toTile)
{
	QString position;
	position.reserve(64);
	for (int row = 0; row < 8; ++row)
		for (int col = 0; col < 8; ++col) {
			const Tile *square = tile[row][col];
			if (!square->piece) position += '.';
			else {
				QChar piece(square->pieceName);
				position += square->pieceColor ? piece.toUpper() : piece.toLower();
			}
		}
	m_boardHistory.push_back(position);
	m_boardHistoryMoves.push_back(qMakePair(fromTile, toTile));
	m_viewedHistoryPly = m_boardHistory.size() - 1;
	updateHistoryControls();
	emit sessionStateChanged(currentFen(), sessionMoveSequence(), fromTile, toTile, moveHistory());
}

QString RetroChessWindow::sessionFen() const
{
	return currentFen();
}

uint32_t RetroChessWindow::sessionMoveSequence() const
{
	return m_boardHistory.isEmpty()
	        ? 0u : static_cast<uint32_t>(m_boardHistory.size() - 1);
}

bool RetroChessWindow::restoreSessionPosition(
        const QString &fen, uint32_t moveSequence,
        const QStringList &moves, QString *error)
{
	if (!m_position.loadFen(fen, error) || !loadFen(fen, error)) return false;
	m_boardHistory.clear();
	m_boardHistoryMoves.clear();
	recordBoardSnapshot();
	// Only the latest FEN is persisted. Preserve the protocol sequence so the
	// next verified remote move is not rejected after restart.
	while (sessionMoveSequence() < moveSequence) {
		m_boardHistory.push_back(m_boardHistory.constLast());
		m_boardHistoryMoves.push_back(qMakePair(-1, -1));
	}
	m_viewedHistoryPly = m_boardHistory.size() - 1;
	updateHistoryControls();
	updateEndGameBadges(m_viewedHistoryPly);
	if (!moves.isEmpty()) {
		setMoveHistory(moves);
	}
	if (!m_isSpectator) {
		emit sessionStateChanged(currentFen(), sessionMoveSequence(), lastMoveFrom(), lastMoveTo(), moveHistory());
		showGameStatus(tr("Interrupted game restored"));
	} else if (moveSequence > 0) {
		const bool wasCapture = !moves.isEmpty() && moves.last().contains('x');
		playMoveSound(wasCapture);
	}
	return true;
}

bool RetroChessWindow::restoreSessionPosition(
        const QString &fen, uint32_t moveSequence, QString *error)
{
	return restoreSessionPosition(fen, moveSequence, QStringList(), error);
}

void RetroChessWindow::showHistoryPly(int ply)
{
	if (m_boardHistory.isEmpty()) return;
	ply = qBound(0, ply, m_boardHistory.size() - 1);
	m_viewedHistoryPly = ply;
	const QString &position = m_boardHistory.at(ply);
	for (int index = 0; index < 64; ++index) {
		const QChar encoded = position.at(index);
		Tile *square = tile[index / 8][index % 8];
		square->tileDisplay();
		square->displayPosition(encoded != '.', encoded.toUpper().toLatin1(), encoded.isUpper());
	}

	const QPair<int, int> move = m_boardHistoryMoves.at(ply);
	if (move.first >= 0) tile[move.first / 8][move.first % 8]->displayLastMove();
	if (move.second >= 0) tile[move.second / 8][move.second % 8]->displayLastMove();

	if (ply == 0) m_moveTable->clearSelection();
	else {
		const int row = (ply - 1) / 2;
		const int column = (ply - 1) % 2 + 1;
		if (QTableWidgetItem *item = m_moveTable->item(row, column)) {
			m_moveTable->setCurrentItem(item);
			m_moveTable->scrollToItem(item);
		}
	}
	updateHistoryControls();
	updateCapturedPiecesForPly(ply);
	updateEndGameBadges(ply);
}

void RetroChessWindow::showLivePosition()
{
	if (!m_boardHistory.isEmpty()) showHistoryPly(m_boardHistory.size() - 1);
}

void RetroChessWindow::updateHistoryControls()
{
	const int latest = m_boardHistory.size() - 1;
	const bool canGoBack = latest >= 0 && m_viewedHistoryPly > 0;
	const bool canGoForward = latest >= 0 && m_viewedHistoryPly < latest;
	if (m_historyFirstButton) m_historyFirstButton->setEnabled(canGoBack);
	if (m_historyPreviousButton) m_historyPreviousButton->setEnabled(canGoBack);
	if (m_historyNextButton) m_historyNextButton->setEnabled(canGoForward);
	if (m_historyLatestButton) m_historyLatestButton->setEnabled(canGoForward);
}

void RetroChessWindow::recordMove(
		int fromTile, int toTile, char pieceName, bool capture, char promotion)
{
	auto squareName = [](int tileNumber) {
		const QChar file('a' + tileNumber % 8);
		const QChar rank('8' - tileNumber / 8);
		return QString(file) + QString(rank);
	};

	QString notation;
	if (pieceName == 'K' && qAbs(toTile % 8 - fromTile % 8) == 2) {
		notation = toTile % 8 == 6 ? "O-O" : "O-O-O";
	} else {
		if (pieceName != 'P') notation += QChar(pieceName == 'H' ? 'N' : pieceName);
		notation += squareName(fromTile);
		notation += capture ? "x" : "-";
		notation += squareName(toTile);
		if (promotion)
			notation += QString("=%1").arg(QChar(promotion == 'H' ? 'N' : promotion));
	}
	m_move_history.push_back(notation);

	const int row = (m_move_history.size() - 1) / 2;
	if (m_moveTable->rowCount() <= row) {
		m_moveTable->insertRow(row);
		auto *numItem = new QTableWidgetItem(QString::number(row + 1));
		numItem->setTextAlignment(Qt::AlignCenter);
		m_moveTable->setItem(row, 0, numItem);
		m_moveTable->setRowHeight(row, 24);
	}
	const int column = (m_move_history.size() % 2) ? 1 : 2;
	m_moveTable->setItem(row, column, createMoveTableItem(notation, column == 1));
	m_moveTable->scrollToBottom();
}

void RetroChessWindow::recordCapturedPiece(char pieceName, int pieceColor)
{
	if (pieceColor == 0) {
		m_capturedBlack.append(QChar(pieceName));
	} else {
		m_capturedWhite.append(QChar(pieceName));
	}
	updateCapturedPiecesDisplay();
}

int RetroChessWindow::calculatePiecePoints(const QString &pieces)
{
	int points = 0;
	for (const QChar ch : pieces) {
		switch (ch.toUpper().toLatin1()) {
		case 'P': points += 1; break;
		case 'B': points += 3; break;
		case 'H': case 'N': points += 3; break;
		case 'R': points += 5; break;
		case 'Q': points += 9; break;
		default: break;
		}
	}
	return points;
}

void RetroChessWindow::updateCapturedPiecesDisplay()
{
	renderCapturedDisplays(m_capturedBlack, m_capturedWhite);
}

void RetroChessWindow::updateCapturedPiecesForPly(int ply)
{
	if (m_boardHistory.isEmpty() || ply >= m_boardHistory.size() - 1) {
		updateCapturedPiecesDisplay();
		return;
	}

	const QString &position = m_boardHistory.at(ply);
	int pW = 8, rW = 2, nW = 2, bW = 2, qW = 1;
	int pB = 8, rB = 2, nB = 2, bB = 2, qB = 1;
	for (int i = 0; i < 64 && i < position.length(); ++i) {
		switch (position.at(i).toLatin1()) {
		case 'P': --pW; break;
		case 'R': --rW; break;
		case 'N': case 'H': --nW; break;
		case 'B': --bW; break;
		case 'Q': --qW; break;
		case 'p': --pB; break;
		case 'r': --rB; break;
		case 'n': case 'h': --nB; break;
		case 'b': --bB; break;
		case 'q': --qB; break;
		}
	}

	QString capturedW;
	for (int i = 0; i < qMax(0, pW); ++i) capturedW += 'P';
	for (int i = 0; i < qMax(0, bW); ++i) capturedW += 'B';
	for (int i = 0; i < qMax(0, nW); ++i) capturedW += 'H';
	for (int i = 0; i < qMax(0, rW); ++i) capturedW += 'R';
	for (int i = 0; i < qMax(0, qW); ++i) capturedW += 'Q';

	QString capturedB;
	for (int i = 0; i < qMax(0, pB); ++i) capturedB += 'P';
	for (int i = 0; i < qMax(0, bB); ++i) capturedB += 'B';
	for (int i = 0; i < qMax(0, nB); ++i) capturedB += 'H';
	for (int i = 0; i < qMax(0, rB); ++i) capturedB += 'R';
	for (int i = 0; i < qMax(0, qB); ++i) capturedB += 'Q';

	renderCapturedDisplays(capturedB, capturedW);
}

void RetroChessWindow::renderCapturedDisplays(
		const QString &capturedBlack, const QString &capturedWhite)
{
	if (!m_capturedBlackLabel || !m_capturedWhiteLabel) return;

	const bool opponentIsBlack = (m_localplayer_turn == 1);

	// Opponent tray is at top (m_capturedBlackLabel)
	// Local player tray is at bottom (m_capturedWhiteLabel)
	const QString &opponentPieces = opponentIsBlack ? capturedWhite : capturedBlack;
	const bool opponentPiecesAreWhite = opponentIsBlack;

	const QString &localPieces = opponentIsBlack ? capturedBlack : capturedWhite;
	const bool localPiecesAreWhite = !opponentIsBlack;

	const int whitePoints = calculatePiecePoints(capturedBlack);
	const int blackPoints = calculatePiecePoints(capturedWhite);

	int opponentAdvantage = 0;
	int localAdvantage = 0;
	if (opponentIsBlack) {
		if (blackPoints > whitePoints) opponentAdvantage = blackPoints - whitePoints;
		if (whitePoints > blackPoints) localAdvantage = whitePoints - blackPoints;
	} else {
		if (whitePoints > blackPoints) opponentAdvantage = whitePoints - blackPoints;
		if (blackPoints > whitePoints) localAdvantage = blackPoints - whitePoints;
	}

	const int w = m_capturedBlackLabel->width() > 30
	        ? m_capturedBlackLabel->width()
	        : (MOVES_PANEL_WIDTH - 12);
	const int h = 28;
	const qreal dpr = m_capturedBlackLabel->devicePixelRatioF();

	if (opponentPieces.isEmpty()) {
		m_capturedBlackLabel->clear();
		m_capturedBlackLabel->setToolTip(QString());
	} else {
		m_capturedBlackLabel->setPixmap(renderCapturedStrip(
		        opponentPieces, opponentAdvantage, opponentPiecesAreWhite, w, h, dpr));
		const int pts = calculatePiecePoints(opponentPieces);
		m_capturedBlackLabel->setToolTip(
		        tr("Pieces captured by opponent (%1 %2)")
		                .arg(pts)
		                .arg(pts == 1 ? tr("point") : tr("points")));
	}

	if (localPieces.isEmpty()) {
		m_capturedWhiteLabel->clear();
		m_capturedWhiteLabel->setToolTip(QString());
	} else {
		m_capturedWhiteLabel->setPixmap(renderCapturedStrip(
		        localPieces, localAdvantage, localPiecesAreWhite, w, h, dpr));
		const int pts = calculatePiecePoints(localPieces);
		m_capturedWhiteLabel->setToolTip(
		        tr("Pieces captured by you (%1 %2)")
		                .arg(pts)
		                .arg(pts == 1 ? tr("point") : tr("points")));
	}
}

QPixmap RetroChessWindow::renderCapturedStrip(
		const QString &capturedPieces,
		int advantage,
		bool isWhitePieces,
		int targetWidth,
		int targetHeight,
		qreal dpr)
{
	if (dpr <= 0.0) dpr = 1.0;
	if (targetWidth < 30) targetWidth = MOVES_PANEL_WIDTH - 12;
	if (targetHeight < 20) targetHeight = 28;

	const int physW = qMax(1, qRound(targetWidth * dpr));
	const int physH = qMax(1, qRound(targetHeight * dpr));
	QPixmap pixmap(physW, physH);
	pixmap.fill(Qt::transparent);
	pixmap.setDevicePixelRatio(dpr);

	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);

	// Background is completely transparent to match the window frame seamlessly

	// Render advantage text (+N) if applicable
	int advWidth = 0;
	if (advantage > 0) {
		const QString advText = QString("+%1").arg(advantage);
		QFont font = painter.font();
		font.setPointSize(9);
		font.setBold(true);
		painter.setFont(font);
		QFontMetrics fm(font);
		advWidth = fm.horizontalAdvance(advText);

		const int advX = targetWidth - advWidth - 2;
		painter.setPen(QColor(85, 85, 85));
		painter.drawText(QRect(advX, 0, advWidth, targetHeight), Qt::AlignVCenter | Qt::AlignRight, advText);
	}

	struct Group {
		char type;
		int count;
	};
	QVector<Group> groups;
	const char order[] = {'P', 'B', 'H', 'R', 'Q', 'K'};
	for (char p : order) {
		int cnt = 0;
		if (p == 'H') {
			cnt = capturedPieces.count('H') + capturedPieces.count('h')
			        + capturedPieces.count('N') + capturedPieces.count('n');
		} else {
			cnt = capturedPieces.count(p) + capturedPieces.count(QChar(p).toLower());
		}
		if (cnt > 0) groups.append({p, cnt});
	}

	if (groups.isEmpty()) {
		painter.end();
		return pixmap;
	}

	double pieceSize = 18.0;
	if (targetHeight < 24) pieceSize = targetHeight - 4;
	const double posY = (targetHeight - pieceSize) / 2.0;
	const double startX = 2.0;
	const double maxX = advantage > 0 ? (targetWidth - advWidth - 4) : (targetWidth - 2);
	const double availableWidth = qMax(10.0, maxX - startX);

	double pawnStep = 5.5;
	double pieceStep = 6.5;
	double groupGap = 4.0;

	double totalNeeded = 0.0;
	for (int i = 0; i < groups.size(); ++i) {
		if (i > 0) totalNeeded += groupGap;
		const auto &g = groups[i];
		const double step = (g.type == 'P') ? pawnStep : pieceStep;
		totalNeeded += pieceSize + (g.count - 1) * step;
	}

	if (totalNeeded > availableWidth && totalNeeded > 0.0) {
		const double factor = availableWidth / totalNeeded;
		pawnStep *= factor;
		pieceStep *= factor;
		groupGap *= factor;
		if (factor < 0.85) {
			pieceSize = qMax(13.0, pieceSize * (0.5 + 0.5 * factor));
		}
	}

	auto getStyledPiece = [&](char type, double size) -> QPixmap {
		const QChar pieceCode = (type == 'H') ? 'N' : type;
		const int pSize = qMax(1, qRound(size * dpr));
		// Cached render (the strip is redrawn on every move and resize).
		QPixmap basePix = RetroChessSettings::piecePixmap(isWhitePieces ? 'w' : 'b', pieceCode, QSize(pSize, pSize));
		basePix.setDevicePixelRatio(dpr);
		return basePix;
	};

	double curX = startX;
	for (int i = 0; i < groups.size(); ++i) {
		const auto &g = groups[i];
		const double step = (g.type == 'P') ? pawnStep : pieceStep;
		QPixmap piecePix = getStyledPiece(g.type, pieceSize);

		for (int c = 0; c < g.count; ++c) {
			painter.drawPixmap(QPointF(curX, posY), piecePix);
			if (c < g.count - 1) curX += step;
		}
		curX += pieceSize + groupGap;
	}

	painter.end();
	return pixmap;
}

void RetroChessWindow::updateEndGameBadges(int ply)
{
	if (!m_drawBadges[0] || !m_drawBadges[1] || !m_winnerBadge || !m_loserBadge || !m_resultBar) return;

	const bool isFinalPly = (!m_boardHistory.isEmpty() && ply == m_boardHistory.size() - 1 && m_gameArchived);
	if (!isFinalPly) {
		for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->hide();
		if (m_winnerBadge) m_winnerBadge->hide();
		if (m_loserBadge) m_loserBadge->hide();
		if (m_resultBar) m_resultBar->hide();
		return;
	}

	const bool isDraw = m_gameResult.contains("1/2") || m_gameResult.toLower().contains("draw");

	auto positionCornerBadge = [this](QLabel *badge, int row, int col) {
		if (!badge || row < 0 || col < 0 || row > 7 || col > 7) return;
		Tile *square = tile[row][col];
		if (!square) return;
		const int bx = square->x() + square->width() - 22 - 2;
		const int by = square->y() + 2;
		badge->setGeometry(bx, by, 22, 22);
		badge->raise();
		badge->show();
	};

	auto positionCenterBadge = [this](QLabel *badge, int row, int col) {
		if (!badge || row < 0 || col < 0 || row > 7 || col > 7) return;
		Tile *square = tile[row][col];
		if (!square) return;
		badge->adjustSize();
		int bx = square->x() + (square->width() - badge->width()) / 2;
		int by = square->y() - badge->height() / 2;
		if (by < 2) by = square->y() + 2;
		badge->move(bx, by);
		badge->raise();
		badge->show();
	};

	const QString &position = m_boardHistory.at(ply);
	const int whiteKing = position.indexOf('K');
	const int blackKing = position.indexOf('k');

	if (isDraw) {
		if (m_winnerBadge) m_winnerBadge->hide();
		if (m_loserBadge) m_loserBadge->hide();

		if (whiteKing >= 0 && m_drawBadges[0])
			positionCornerBadge(m_drawBadges[0], whiteKing / 8, whiteKing % 8);
		if (blackKing >= 0 && m_drawBadges[1])
			positionCornerBadge(m_drawBadges[1], blackKing / 8, blackKing % 8);

		QString explanation;
		if (m_gameEndCode == ChessEndReason::Stalemate) {
			explanation = tr("A draw by stalemate occurs when the player whose turn it is has no legal moves, but their king is not in check.");
			for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->setToolTip(tr("Stalemate (½)"));
		} else if (m_gameEndCode == ChessEndReason::ThreefoldRepetition
		        || m_gameEndCode == ChessEndReason::FivefoldRepetition) {
			explanation = tr("A draw by repetition occurs when the same position appears three times in the game with the same player to move and the same possible moves.");
			for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->setToolTip(tr("Draw by repetition (½)"));
		} else if (m_gameEndCode == ChessEndReason::FiftyMoveRule
		        || m_gameEndCode == ChessEndReason::SeventyFiveMoveRule) {
			explanation = tr("A draw by the 50-move rule occurs when no capture has been made and no pawn has been moved in the last 50 moves.");
			for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->setToolTip(tr("Draw by 50-move rule (½)"));
		} else if (m_gameEndCode == ChessEndReason::DeadPosition) {
			explanation = tr("A draw occurs when neither player has sufficient material to checkmate the opponent King.");
			for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->setToolTip(tr("Draw by insufficient material (½)"));
		} else if (m_gameEndCode == ChessEndReason::Agreement) {
			explanation = tr("Draw agreed by mutual agreement between both players.");
			for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->setToolTip(tr("Draw by agreement (½)"));
		} else {
			explanation = tr("The game ended in a draw.");
			for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->setToolTip(tr("Draw (½)"));
		}

		if (m_resultBar) {
			m_resultTextLabel->setText(m_gameResult.isEmpty() ? "1/2-1/2" : m_gameResult);
			m_resultTextLabel->setToolTip(explanation);
			m_resultInfoIcon->setToolTip(explanation);
			m_resultBar->show();
		}
	} else {
		for (int b = 0; b < 2; ++b) if (m_drawBadges[b]) m_drawBadges[b]->hide();

		int winnerColor = -1;
		if (m_gameResult.contains("1-0")) winnerColor = 1;
		else if (m_gameResult.contains("0-1")) winnerColor = 0;

		if (winnerColor >= 0 && whiteKing >= 0 && blackKing >= 0) {
			const int winnerSquare = (winnerColor == 1) ? whiteKing : blackKing;
			const int loserSquare = (winnerColor == 1) ? blackKing : whiteKing;

			QString loserText = tr("Defeat");
			switch (m_gameEndCode) {
			case ChessEndReason::Checkmate:
				loserText = tr("Checkmate");
				break;
			case ChessEndReason::Resignation:
				loserText = tr("Resigned");
				break;
			case ChessEndReason::Timeout:
				loserText = tr("Time out");
				break;
			case ChessEndReason::OpponentLeft:
			case ChessEndReason::LocalLeft:
			case ChessEndReason::OpponentAborted:
			case ChessEndReason::OpponentDisconnected:
			case ChessEndReason::LocalDisconnected:
				loserText = tr("Abandoned");
				break;
			default:
				break;
			}

			m_winnerBadge->setText(tr("Winner"));
			m_loserBadge->setText(loserText);
			positionCenterBadge(m_winnerBadge, winnerSquare / 8, winnerSquare % 8);
			positionCenterBadge(m_loserBadge, loserSquare / 8, loserSquare % 8);

			if (m_resultBar) {
				m_resultTextLabel->setText(m_gameResult);
				const QString explanation = m_gameEndReason.isEmpty() ? tr("Game ended") : m_gameEndReason;
				m_resultTextLabel->setToolTip(explanation);
				m_resultInfoIcon->setToolTip(explanation);
				m_resultBar->show();
			}
		}
	}
}

QMediaPlayer *RetroChessWindow::soundPlayer(QMediaPlayer *&player, const char *source, int volumePercent)
{
	if (player) return player;
	player = new RetroChessSoundPlayer(this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	player->setAudioOutput(new QAudioOutput(player));
	player->audioOutput()->setVolume(volumePercent / 100.0f);
	player->setSource(QUrl(QString::fromLatin1(source)));
#else
	player->setMedia(QUrl(QString::fromLatin1(source)));
	player->setVolume(volumePercent);
#endif
	return player;
}

void RetroChessWindow::playMoveSound(bool capture)
{
	if (capture ? !RetroChessSettings::captureSoundEnabled()
	            : !RetroChessSettings::moveSoundEnabled()) return;
	QMediaPlayer *player = capture ? soundPlayer(m_captureSound, "qrc:/sound/Capture.mp3", 70)
	                               : soundPlayer(m_moveSound, "qrc:/sound/Move.mp3", 70);
	if (!player)
		return;
	player->stop();
	player->setPosition(0);
	player->play();
}

static QString chessSquareName(int tileNumber)
{
	if (tileNumber < 0 || tileNumber >= 64) return QStringLiteral("??");
	return QString(QChar('a' + tileNumber % 8)) + QString::number(8 - tileNumber / 8);
}

QString RetroChessWindow::currentFen() const
{
	QString placement;
	for (int row = 0; row < 8; ++row) {
		int empty = 0;
		for (int col = 0; col < 8; ++col) {
			const Tile *square = tile[row][col];
			if (!square->piece) {
				++empty;
				continue;
			}
			if (empty) {
				placement += QString::number(empty);
				empty = 0;
			}
			QChar piece(square->pieceName == 'H' ? 'N' : square->pieceName);
			placement += square->pieceColor ? piece.toUpper() : piece.toLower();
		}
		if (empty) placement += QString::number(empty);
		if (row != 7) placement += '/';
	}

	QString castling;
	auto hasPiece = [this](int row, int col, char name, int color) {
		const Tile *square = tile[row][col];
		return square->piece && square->pieceName == name && square->pieceColor == color;
	};
	if (!m_kingMoved[1] && !m_rookMoved[1][1]
	        && hasPiece(7, 4, 'K', 1) && hasPiece(7, 7, 'R', 1)) castling += 'K';
	if (!m_kingMoved[1] && !m_rookMoved[1][0]
	        && hasPiece(7, 4, 'K', 1) && hasPiece(7, 0, 'R', 1)) castling += 'Q';
	if (!m_kingMoved[0] && !m_rookMoved[0][1]
	        && hasPiece(0, 4, 'K', 0) && hasPiece(0, 7, 'R', 0)) castling += 'k';
	if (!m_kingMoved[0] && !m_rookMoved[0][0]
	        && hasPiece(0, 4, 'K', 0) && hasPiece(0, 0, 'R', 0)) castling += 'q';
	if (castling.isEmpty()) castling = "-";

	QString enPassant = "-";
	if (m_enPassantPawnTile >= 0) {
		const Tile *pawn = tile[m_enPassantPawnTile / 8][m_enPassantPawnTile % 8];
		if (pawn->piece && pawn->pieceName == 'P') {
			const int targetRow = pawn->row + (pawn->pieceColor ? 1 : -1);
			enPassant = QString(QChar('a' + pawn->col)) + QString::number(8 - targetRow);
		}
	}
	return QString("%1 %2 %3 %4 %5 %6").arg(
	        placement, turn ? "w" : "b", castling, enPassant,
	        QString::number(m_halfmoveClock), QString::number(m_fullmoveNumber));
}

QString RetroChessWindow::positionHash() const
{
	return ChessDebugWidget::hashFen(currentFen());
}

void RetroChessWindow::appendDebugEvent(const QString &event)
{
	if (m_debugWidget) m_debugWidget->appendEvent(event);
	// Piece selections are only useful in the per-game Debug window.
	if (mIsGxs && !event.startsWith("SELECT "))
		CHESS_WINLOG(event.toStdString());
}

void RetroChessWindow::sendMoveAction(int fromTile, int toTile, char promotion)
{
	const int sequence = m_boardHistory.size() - 1;
	const QString hash = positionHash();
	const QString move = chessSquareName(fromTile) + chessSquareName(toTile)
	        + (promotion == '-' ? QString() : QString(QChar(promotion)).toLower());
	appendDebugEvent(QString("TX move %1 sequence=%2 hash=%3 FEN=%4")
	        .arg(move).arg(sequence).arg(hash, currentFen()));
	if (m_whiteClock && m_blackClock && !m_timeControl.unlimited) {
		m_lastMoveAction = QString("move:%1:%2:%3:%4:%5:%6:%7")
		        .arg(sequence).arg(fromTile).arg(toTile).arg(QChar(promotion)).arg(hash)
		        .arg(m_whiteClock->remainingMs()).arg(m_blackClock->remainingMs());
	} else {
		m_lastMoveAction = QString("move:%1:%2:%3:%4:%5")
		        .arg(sequence).arg(fromTile).arg(toTile).arg(QChar(promotion)).arg(hash);
	}
	sendGameAction(m_lastMoveAction);
}

bool RetroChessWindow::loadFen(const QString &fen, QString *error)
{
	const QStringList fields = fen.simplified().split(' ');
	if (fields.size() != 6) {
		if (error) *error = tr("FEN must contain exactly six fields.");
		return false;
	}
	const QStringList ranks = fields.at(0).split('/');
	if (ranks.size() != 8 || (fields.at(1) != "w" && fields.at(1) != "b")) {
		if (error) *error = tr("Invalid board or side-to-move field.");
		return false;
	}

	struct FenPiece { int row; int col; char name; int color; };
	QVector<FenPiece> pieces;
	int kings[2] = {0, 0};
	for (int row = 0; row < 8; ++row) {
		int col = 0;
		for (const QChar encoded : ranks.at(row)) {
			if (encoded.isDigit()) {
				const int empty = encoded.digitValue();
				if (empty < 1 || empty > 8) col = 99;
				else col += empty;
				continue;
			}
			const QChar upper = encoded.toUpper();
			if (col >= 8 || !QString("KQRBNP").contains(upper)) { col = 99; break; }
			const char name = upper == 'N' ? 'H' : upper.toLatin1();
			const int color = encoded.isUpper() ? 1 : 0;
			pieces.push_back({row, col++, name, color});
			if (name == 'K') ++kings[color];
		}
		if (col != 8) {
			if (error) *error = tr("Every FEN rank must contain eight squares.");
			return false;
		}
	}
	if (kings[0] != 1 || kings[1] != 1) {
		if (error) *error = tr("FEN must contain exactly one king of each color.");
		return false;
	}
	bool halfOk = false, fullOk = false;
	const int halfmove = fields.at(4).toInt(&halfOk);
	const int fullmove = fields.at(5).toInt(&fullOk);
	if (!halfOk || !fullOk || halfmove < 0 || fullmove < 1) {
		if (error) *error = tr("Invalid FEN move counters.");
		return false;
	}

	for (int row = 0; row < 8; ++row)
		for (int col = 0; col < 8; ++col) {
			tile[row][col]->piece = 0;
			tile[row][col]->pieceName = 0;
			tile[row][col]->display(0);
			tile[row][col]->tileDisplay();
		}
	for (const FenPiece &piece : pieces) {
		Tile *square = tile[piece.row][piece.col];
		square->piece = 1;
		square->pieceName = piece.name;
		square->pieceColor = piece.color;
		square->display(piece.name);
	}
	turn = fields.at(1) == "w" ? 1 : 0;
	const QString rights = fields.at(2);
	m_kingMoved[1] = !rights.contains('K') && !rights.contains('Q');
	m_kingMoved[0] = !rights.contains('k') && !rights.contains('q');
	m_rookMoved[1][1] = !rights.contains('K');
	m_rookMoved[1][0] = !rights.contains('Q');
	m_rookMoved[0][1] = !rights.contains('k');
	m_rookMoved[0][0] = !rights.contains('q');
	m_enPassantPawnTile = -1;
	if (fields.at(3) != "-") {
		const QString ep = fields.at(3).toLower();
		if (ep.size() != 2 || ep.at(0) < 'a' || ep.at(0) > 'h'
		        || (ep.at(1) != '3' && ep.at(1) != '6')) {
			if (error) *error = tr("Invalid FEN en-passant square.");
			return false;
		}
		const int targetCol = ep.at(0).toLatin1() - 'a';
		const int targetRow = 8 - ep.at(1).digitValue();
		const int pawnRow = targetRow + (turn ? 1 : -1);
		Tile *pawn = tile[pawnRow][targetCol];
		if (pawn->piece && pawn->pieceName == 'P' && pawn->pieceColor != turn)
			m_enPassantPawnTile = pawn->tileNum;
	}
	m_halfmoveClock = halfmove;
	m_fullmoveNumber = fullmove;
	m_flag_finished = 0;
	m_desynchronized = false;
	count = max = 0;
	click1 = nullptr;
	m_move_history.clear();
	m_moveTable->setRowCount(0);
	m_capturedBlack.clear();
	m_capturedWhite.clear();
	updateCapturedPiecesDisplay();
	m_positionOccurrences.clear();
	m_boardHistory.clear();
	m_boardHistoryMoves.clear();
	clearLastMove();
	recordCurrentPosition();
	recordBoardSnapshot();
	m_gameArchived = false;
	m_gameResult.clear();
	m_gameEndReason.clear();
	m_gameEndCode = ChessEndReason::Unknown;
	updateEndGameBadges(0);
	playerTurnNotice();
	return true;
}

void RetroChessWindow::showChessDebugWindow()
{
	if (!m_debugWidget) return;
	m_debugWidget->refresh();
	m_debugWidget->show();
	m_debugWidget->raise();
	m_debugWidget->activateWindow();
}

void RetroChessWindow::updateDebugWindow()
{
	if (m_debugWidget) m_debugWidget->refresh();
}

void RetroChessWindow::stopForDesynchronization(const QString &reason)
{
	if (m_isSpectator) {
		std::cerr << "Chess (Spectator): Desynchronization event ignored: "
		          << reason.toStdString() << std::endl;
		return;
	}
	if (m_desynchronized) return;
	m_desynchronized = true;
	m_flag_finished = 7;
	completeGameHistory("*", ChessEndReason::OutOfSync, tr("Boards out of sync: %1").arg(reason));
	appendDebugEvent("DESYNC: " + reason + " Local FEN=" + currentFen());
	showGameStatus(tr("Boards are out of sync — game paused"));
	QMessageBox::critical(this, tr("Chess synchronization error"),
	        tr("Boards are out of sync and the game has been paused.\n\n%1\n\n"
	           "Open Debug to save the report.").arg(reason));
}

bool RetroChessWindow::sendGameAction(const QString &action)
{
	// Moves are already logged as "TX move" by sendMoveAction().
	if (mIsGxs && !action.startsWith("move:"))
		CHESS_WINLOG("TX action " << action.toStdString());
	if (mIsGxs) {
		// Never overtake actions that are still waiting to be resent: the peer
		// checks move sequence numbers and would report a desynchronization.
		if (!m_unsentActions.isEmpty()) {
			queueUnsentAction(action);
			return false;
		}
		if (rsRetroChess->sendGameActionGxs(mGxsId, action.toStdString()))
			return true;
		queueUnsentAction(action);
		return false;
	} else {
		QVariantMap map;
		map.insert("type", "game_action");
		map.insert("action", action);
		rsRetroChess->qvm_msg_peer(RsPeerId(mPeerId), map);
	}
	return true;
}

void RetroChessWindow::queueUnsentAction(const QString &action)
{
	m_unsentActions.append(action);
	appendDebugEvent(QString("TX queued, no tunnel to opponent: %1").arg(action));
	if (action != "claim_win")
		showGameStatus(tr("Connection to your opponent was lost. Your move will be resent when it is back."));
	if (!m_resendTimer) {
		m_resendTimer = new QTimer(this);
		m_resendTimer->setInterval(1500);
		connect(m_resendTimer, &QTimer::timeout, this, &RetroChessWindow::flushUnsentActions);
	}
	if (!m_resendTimer->isActive()) {
		m_resendAttempts = 0;
		m_resendTimer->start();
	}
}

void RetroChessWindow::flushUnsentActions()
{
	while (!m_unsentActions.isEmpty()) {
		if (!rsRetroChess->sendGameActionGxs(mGxsId, m_unsentActions.first().toStdString())) {
			// About a minute: stop polling, keep the queue. From then on
			// checkOpponentConnection() retries.
			if (++m_resendAttempts == 40) {
				m_resendTimer->stop();
				if (!m_flag_finished) showGameStatus(tr("Could not reach your opponent. The last move has not been delivered."));
			}
			return;
		}
		appendDebugEvent(QString("TX resent: %1").arg(m_unsentActions.first()));
		m_unsentActions.removeFirst();
	}
	m_resendTimer->stop();
	if (!m_flag_finished) showGameStatus(tr("Connection to your opponent is back."));
}

void RetroChessWindow::showGameStatus(const QString &status)
{
	m_ui->m_status_bar->setText(status);
	m_ui->m_status_bar->show();
}

void RetroChessWindow::applyGameAction(const QString &action, bool remote)
{
	// Moves are logged as "RX move" / "SYNC OK" / "DESYNC" further down.
	if (mIsGxs && !action.startsWith("move:"))
		CHESS_WINLOG((remote ? "RX action " : "LOCAL action ") << action.toStdString()
		             << (m_flag_finished ? " (game already finished)" : ""));
	if (action.startsWith("move:")) {
		if (!remote || m_flag_finished || (!m_isSpectator && turn == m_localplayer_turn)) return;
		const QStringList parts = action.split(':');
		const bool timedPacket = parts.size() == 8;
		const bool verifiedPacket = parts.size() == 6 || timedPacket;
		const bool legacyPacket = parts.size() == 4;
		bool sequenceOk = legacyPacket;
		bool fromOk = false, toOk = false;
		const int sequence = verifiedPacket ? parts.at(1).toInt(&sequenceOk) : -1;
		const int fromIndex = verifiedPacket ? 2 : 1;
		const int toIndex = verifiedPacket ? 3 : 2;
		const int promotionIndex = verifiedPacket ? 4 : 3;
		const int fromTile = (verifiedPacket || legacyPacket)
		        ? parts.at(fromIndex).toInt(&fromOk) : -1;
		const int toTile = (verifiedPacket || legacyPacket)
		        ? parts.at(toIndex).toInt(&toOk) : -1;
		const char promotion = (verifiedPacket || legacyPacket)
		        && !parts.at(promotionIndex).isEmpty()
		        ? parts.at(promotionIndex).at(0).toLatin1() : '-';
		if (!verifiedPacket && !legacyPacket) {
			stopForDesynchronization(tr("Malformed move packet"));
			return;
		}
		if (verifiedPacket && (!sequenceOk || sequence != m_boardHistory.size())) {
			if (sequenceOk && sequence < m_boardHistory.size()) {
				// Move has already been applied (e.g. duplicate packet from opponent or relay).
				// Silently drop without raising an error.
				return;
			}
			if (m_isSpectator) {
				// In spectator mode, do not halt on skipped/misordered packet;
				// the next FEN watch_state snapshot will synchronize the board.
				std::cerr << "Chess (Spectator): Sequence mismatch (expected "
				          << m_boardHistory.size() << " but got " << sequence << "), ignoring." << std::endl;
				return;
			}
			stopForDesynchronization(tr("Expected move sequence %1 but received %2")
			        .arg(m_boardHistory.size()).arg(sequence));
			return;
		}
		if (!fromOk || !toOk || fromTile < 0 || fromTile >= 64
		        || toTile < 0 || toTile >= 64) {
			stopForDesynchronization(tr("Move packet contains an invalid square"));
			return;
		}

		Tile *source = tile[fromTile / 8][fromTile % 8];
		if (!source->piece || source->pieceColor != turn) {
			stopForDesynchronization(tr("Received move %1%2 for the wrong piece or turn")
			        .arg(chessSquareName(fromTile), chessSquareName(toTile)));
			return;
		}
		ChessMove modelMove;
		modelMove.from = fromTile;
		modelMove.to = toTile;
		if (promotion != '-')
			modelMove.promotion = promotion == 'H'
			        ? 'n' : QChar(promotion).toLower().toLatin1();
		QString modelError;
		if (!m_position.isLegalMove(modelMove, &modelError)) {
			stopForDesynchronization(tr("Received move %1 is rejected by ChessPosition: %2")
			        .arg(modelMove.uci(), modelError));
			return;
		}
		appendDebugEvent(QString("RX move %1%2 sequence=%3 remoteHash=%4")
		        .arg(chessSquareName(fromTile), chessSquareName(toTile))
		        .arg(verifiedPacket ? QString::number(sequence) : "legacy")
		        .arg(verifiedPacket ? parts.at(5) : "unavailable"));
		if (promotion == 'Q' || promotion == 'R' || promotion == 'B' || promotion == 'H')
			m_pendingPromotionChoice = promotion;
		else
			m_pendingPromotionChoice = 0;

		if (click1) click1->tileDisplay();
		disOrange();
		click1 = nullptr;
		max = 0;
		count = 0;
		source->validate(++count);
		const bool moved = tile[toTile / 8][toTile % 8]->validate(++count);
		if (!moved) {
			if (click1) click1->tileDisplay();
			disOrange();
			click1 = nullptr;
			max = 0;
			count = 0;
			m_pendingPromotionChoice = 0;
			stopForDesynchronization(tr("Received move %1%2 is illegal in the local position")
			        .arg(chessSquareName(fromTile), chessSquareName(toTile)));
			return;
		}
		if (!m_position.loadFen(currentFen(), &modelError)) {
			stopForDesynchronization(tr("ChessPosition could not synchronize: %1")
			        .arg(modelError));
			return;
		}
		if (verifiedPacket) {
			const QString localHash = positionHash();
			const QString remoteHash = parts.at(5);
			if (localHash != remoteHash) {
				stopForDesynchronization(tr("Position hash differs after move %1: local %2, remote %3")
				        .arg(sequence).arg(localHash, remoteHash));
				return;
			}
			appendDebugEvent(QString("SYNC OK sequence=%1 hash=%2 FEN=%3")
			        .arg(sequence).arg(localHash, currentFen()));
		} else {
			appendDebugEvent("Legacy move accepted without sequence/hash verification");
		}
		if (timedPacket && m_whiteClock && m_blackClock) {
			bool okW = false, okB = false;
			const qint64 wMs = parts.at(6).toLongLong(&okW);
			const qint64 bMs = parts.at(7).toLongLong(&okB);
			if (okW && okB) {
				// The remote clock values are only a display hint. A player's
				// own clock is never overwritten by the peer, otherwise
				// "...:0:0" would make the local side flag itself and lose.
				// The opponent's clock is accepted, but clamped so it can
				// neither go below zero nor gain more than one increment
				// (plus latency tolerance) over what we measured locally.
				constexpr qint64 kLatencyToleranceMs = 10000;
				auto clamped = [this](const ChessClockWidget *localView, qint64 reported) {
					const qint64 upper = localView->remainingMs()
					        + m_timeControl.incrementMs() + kLatencyToleranceMs;
					return qBound<qint64>(0, reported, upper);
				};
				if (m_isSpectator) {
					m_whiteClock->syncTo(clamped(m_whiteClock, wMs));
					m_blackClock->syncTo(clamped(m_blackClock, bMs));
				} else if (m_localplayer_turn == 1) {
					m_blackClock->syncTo(clamped(m_blackClock, bMs));
				} else {
					m_whiteClock->syncTo(clamped(m_whiteClock, wMs));
				}
			}
		}
		return;
	}
	if (action.startsWith("promotion:")) {
		const char choice = action.size() > 10 ? action.at(10).toLatin1() : 'Q';
		if (choice == 'Q' || choice == 'R' || choice == 'B' || choice == 'H')
			m_pendingPromotionChoice = choice;
		return;
	}
	if (action == "draw_repetition") {
		if (!canClaimThreefoldRepetition()) return;
		m_flag_finished = 1;
		m_suppressLeave = true;
		showGameResultDialog(false, true, ChessEndReason::ThreefoldRepetition);
		emit gameEnded(QString::fromStdString(mPeerId));
		return;
	}
	if (action == "draw_fifty_move") {
		if (!canClaimFiftyMoveRule()) return;
		m_flag_finished = 1;
		m_suppressLeave = true;
		showGameResultDialog(false, true, ChessEndReason::FiftyMoveRule);
		emit gameEnded(QString::fromStdString(mPeerId));
		return;
	}
	if (action == "draw_offer" && remote) {
		if (m_isSpectator) {
			m_ui->m_status_bar->setText(tr("Draw offered by a player"));
			m_ui->m_status_bar->show();
			return;
		}
		// The question box spins a nested event loop; other network slots may
		// destroy this window meanwhile (rematch accept, close). Do not touch
		// any member after exec without checking.
		QPointer<RetroChessWindow> self(this);
		const bool accepted = QMessageBox::question(
		        this, tr("Draw offer"), tr("Your opponent offers a draw. Accept?"),
		        QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes;
		if (!self)
			return;
		sendGameAction(accepted ? "draw_accept" : "draw_decline");
		if (accepted) applyGameAction("draw_accept", false);
		return;
	}
	if (action == "draw_decline") {
		m_drawOfferPending = false;
		const QString declinedText = tr("Draw offer declined");
		m_ui->m_status_bar->setText(declinedText);
		m_ui->m_status_bar->show();
		QTimer::singleShot(3500, this, [this, declinedText]() {
			if (m_ui->m_status_bar->text() == declinedText)
				m_ui->m_status_bar->hide();
		});
		return;
	}
	if (action == "rematch_decline") {
		m_rematchRequested = false;
		m_ui->m_status_bar->setText(tr("Rematch request declined"));
		m_ui->m_status_bar->show();
		return;
	}
	if (m_flag_finished) return;

	if (action == "abort") {
		m_flag_finished = 1;
		m_suppressLeave = true;
		if (m_isSpectator) {
			showSpectatorResult("*", tr("Game aborted"));
			return;
		}
		if (remote && bothPlayersMoved()
		        && !(m_localplayer_turn == 0 && turn == 1 && m_fullmoveNumber == 2)) {
			// Too late for an abort (older versions still allow it): the
			// opponent gave up. The exception above is our first move with
			// Black crossing White's abort.
			showGameResultDialog(true, false, ChessEndReason::OpponentAborted);
			emit gameEnded(QString::fromStdString(mPeerId));
			return;
		}
		m_ui->m_status_bar->setText(remote ? tr("Opponent aborted the game") : tr("Game aborted"));
		m_ui->m_status_bar->show();
		completeGameHistory("*", remote ? ChessEndReason::OpponentAborted : ChessEndReason::Aborted);
		emit gameEnded(QString::fromStdString(mPeerId));
	} else if (action == "claim_win" && remote) {
		if (m_isSpectator) {
			showSpectatorResult("*", tr("Game ended"));
			return;
		}
		// The opponent has ended the game either way. It is only our loss if
		// we saw the connection loss, or our clock running out, ourselves.
		const bool ranOutOfTime = ownClockNearlyExpired();
		const bool confirmed = bothPlayersMoved() && (ranOutOfTime || recentLongOutage());
		appendDebugEvent(QString("Opponent claims the win: %1")
		        .arg(confirmed ? "confirmed" : "not confirmed"));
		m_flag_finished = 1;
		m_suppressLeave = true;
		if (confirmed) {
			showGameResultDialog(false, false, ranOutOfTime
			        ? ChessEndReason::Timeout : ChessEndReason::LocalDisconnected);
		} else {
			completeGameHistory("*", ChessEndReason::UnconfirmedClaim);
			showGameStatus(ChessEndReason::text(ChessEndReason::UnconfirmedClaim));
		}
		emit gameEnded(QString::fromStdString(mPeerId));
	} else if (action == "resign") {
		m_flag_finished = 1;
		m_suppressLeave = true;
		if (m_isSpectator) {
			showSpectatorResult("*", tr("Player resigned"));
			return;
		}
		showGameResultDialog(remote, false, ChessEndReason::Resignation);
		emit gameEnded(QString::fromStdString(mPeerId));
	} else if (action == "draw_accept") {
		// A remote draw_accept is only valid as the answer to an offer that this
		// side actually sent. Spectators only relay what the players did.
		if (remote && !m_isSpectator && !m_drawOfferPending) {
			appendDebugEvent("Ignored draw_accept without a pending draw offer");
			return;
		}
		m_drawOfferPending = false;
		m_flag_finished = 1;
		m_suppressLeave = true;
		if (m_isSpectator) {
			showSpectatorResult("1/2-1/2", ChessEndReason::text(ChessEndReason::Agreement),
			                    ChessEndReason::Agreement);
			return;
		}
		showGameResultDialog(false, true, ChessEndReason::Agreement);
		emit gameEnded(QString::fromStdString(mPeerId));
	} else if (action == "timeout") {
		m_flag_finished = 1;
		m_suppressLeave = true;
		if (m_whiteClock) m_whiteClock->stopClock();
		if (m_blackClock) m_blackClock->stopClock();
		if (m_isSpectator) {
			showSpectatorResult("*", tr("Time out"));
			return;
		}
		showGameResultDialog(remote, false, ChessEndReason::Timeout);
		emit gameEnded(QString::fromStdString(mPeerId));
	}
}

void RetroChessWindow::drawLastMove()
{
    // draw last move
    for( QQueue<int>::iterator it = this->m_last_move_que.begin();
         it != this->m_last_move_que.end();
         ++it)
    {
        int tile_num = *it;
        tile[ tile_num / 8][ tile_num % 8]->displayLastMove();
    }
}

void RetroChessWindow::clearLastMove()
{
    while( !this->m_last_move_que.empty())
    {
        int tile_num = this->m_last_move_que.front();
        this->m_last_move_que.pop_front();

        tile[ tile_num / 8][ tile_num % 8]->tileDisplay();	// revoery tile's background color
    }	// clear the last move queue
}

void RetroChessWindow::setLastMove(int fromTile, int toTile)
{
    clearLastMove();
    if (fromTile >= 0 && fromTile < 64)
        recordLastMove(fromTile);
    if (toTile >= 0 && toTile < 64)
        recordLastMove(toTile);
    drawLastMove();
    if (!m_boardHistoryMoves.isEmpty() && fromTile >= 0 && toTile >= 0) {
        m_boardHistoryMoves.last() = qMakePair(fromTile, toTile);
    }
}

int RetroChessWindow::lastMoveFrom() const
{
    if (m_last_move_que.size() >= 2)
        return m_last_move_que.at(0);
    return -1;
}

int RetroChessWindow::lastMoveTo() const
{
    if (m_last_move_que.size() >= 2)
        return m_last_move_que.at(1);
    return -1;
}

void RetroChessWindow::setMoveHistory(const QStringList &moves)
{
	m_move_history.clear();
	m_moveTable->setRowCount(0);
	for (int i = 0; i < moves.size(); ++i) {
		const QString &notation = moves.at(i);
		m_move_history.push_back(notation);
		const int row = i / 2;
		if (m_moveTable->rowCount() <= row) {
			m_moveTable->insertRow(row);
			auto *numItem = new QTableWidgetItem(QString::number(row + 1));
			numItem->setTextAlignment(Qt::AlignCenter);
			m_moveTable->setItem(row, 0, numItem);
			m_moveTable->setRowHeight(row, 24);
		}
		const int column = (i % 2 == 0) ? 1 : 2;
		m_moveTable->setItem(row, column, createMoveTableItem(notation, column == 1));
	}
	m_moveTable->scrollToBottom();
}

// 0: ongoing, 1: black win, 2: white win, 3: stalemate, 4: dead position,
// 5: fivefold repetition, 6: 75-move rule
int RetroChessWindow::resultJudge()
{
	if (isDeadPosition()) {
		clearKingCheckHighlight();
		showGameResultDialog(false, true, ChessEndReason::DeadPosition);
		return 4;
	}

	if (hasAnyLegalMove(turn)) {
		// FIDE 9.6 draws are automatic. They are checked only after confirming
		// that the last move did not produce checkmate or stalemate.
		if (m_positionOccurrences.value(currentPositionKey()) >= 5) {
			clearKingCheckHighlight();
			showGameResultDialog(false, true, ChessEndReason::FivefoldRepetition);
			return 5;
		}
		if (m_halfmoveClock >= 150) {
			clearKingCheckHighlight();
			showGameResultDialog(false, true, ChessEndReason::SeventyFiveMoveRule);
			return 6;
		}
		if (isKingInCheck(turn)) {
			highlightCheckedKing(turn);
			showGameStatus(tr("Check"));
		} else {
			clearKingCheckHighlight();
			if (m_ui->m_status_bar->text() == tr("Check")) m_ui->m_status_bar->hide();
		}
		return 0;
	}

	if (!isKingInCheck(turn)) {
		clearKingCheckHighlight();
		showGameResultDialog(false, true, ChessEndReason::Stalemate);
		return 3;
	}

	const int winningColor = 1 - turn;
	highlightCheckedKing(turn);
	QLabel *blackResult = m_ui->m_player1_result;
	QLabel *whiteResult = m_ui->m_player2_result;
	blackResult->setText(winningColor == 0 ? tr("Win") : tr("Defeat"));
	whiteResult->setText(winningColor == 1 ? tr("Win") : tr("Defeat"));
	blackResult->setStyleSheet(winningColor == 0 ? "QLabel {color: green;}" : "QLabel {color: red;}");
	whiteResult->setStyleSheet(winningColor == 1 ? "QLabel {color: green;}" : "QLabel {color: red;}");
	blackResult->setVisible(true);
	whiteResult->setVisible(true);
	showGameResultDialog(m_localplayer_turn == winningColor, false, ChessEndReason::Checkmate);
	return winningColor == 0 ? 1 : 2;
}

void RetroChessWindow::showPlayerLeaveMsg()
{
	const bool counts = bothPlayersMoved();
	if (counts) submitRatedResult(true);
	// Stop all local interaction as soon as the opponent leaves.
	m_flag_finished = 1;
	completeGameHistory(
	        !counts ? "*" : (m_localplayer_turn == 1 ? "1-0" : "0-1"),
	        ChessEndReason::OpponentLeft);
    QString name;
    if (mIsGxs) {
        // Resolve GXS nickname
        RsIdentityDetails details;
        if (rsIdentity->getIdDetails(mGxsId, details)) {
            name = QString::fromUtf8(details.mNickname.c_str());
        } else {
            name = tr("Distant Friend");
        }
    } else {
        // Resolve Peer name
        name = QString::fromStdString(rsPeers->getPeerName(RsPeerId(mPeerId)));
    }

    QString status_msg = name + tr(" has left");
    m_ui->m_status_bar->setText(status_msg);
    m_ui->m_status_bar->setVisible(true);
}

void RetroChessWindow::completeGameHistory(
        const QString &result, ChessEndReason::Code code, const QString &message)
{
	if (m_gameArchived) return;
	const QString reason = message.isEmpty() ? ChessEndReason::text(code) : message;
	if (m_whiteClock) m_whiteClock->stopClock();
	if (m_blackClock) m_blackClock->stopClock();
	if (m_claimWinButton) m_claimWinButton->hide();
	m_gameArchived = true;
	m_gameResult = result;
	m_gameEndReason = reason;
	m_gameEndCode = code;
	if (mIsGxs)
		CHESS_WINLOG("END game=" << mGameId.toStdString() << " result=" << result.toStdString()
		             << " reason=" << reason.toStdString() << " moves=" << m_move_history.size());
	updateEndGameBadges(m_boardHistory.size() - 1);
	emit gameReadyForHistory();
}

ChessGameRecord RetroChessWindow::historyRecord() const
{
	ChessGameRecord game;
	game.startedAt = m_gameStartedAt;
	game.endedAt = QDateTime::currentDateTimeUtc();
	game.whitePlayer = QString::fromUtf8(p2name.c_str());
	game.blackPlayer = QString::fromUtf8(p1name.c_str());
	if (mIsGxs) {
		const RsGxsId whiteId = m_localplayer_turn == 1 ? mOwnGxsId : mGxsId;
		const RsGxsId blackId = m_localplayer_turn == 0 ? mOwnGxsId : mGxsId;
		game.whiteGxsId = QString::fromStdString(whiteId.toStdString());
		game.blackGxsId = QString::fromStdString(blackId.toStdString());
	} else {
		game.whitePeerId = QString::fromStdString(p2id.toStdString());
		game.blackPeerId = QString::fromStdString(p1id.toStdString());
	}
	game.result = m_gameResult;
	game.reason = m_gameEndReason;
	game.reasonCode = m_gameEndCode;
	game.moves = m_move_history;
	game.positions = QStringList(m_boardHistory.begin(), m_boardHistory.end());
	return game;
}

void RetroChessWindow::submitRatedResult(bool localWon, bool draw)
{
	if (!mIsGxs || m_resultSubmitted || mGameId.isEmpty() || mOwnGxsId.isNull()
        || (m_gameArchived && m_gameResult == "*")) return;
	m_resultSubmitted = true;
	const bool localIsWhite = m_localplayer_turn == 1;
	const RsGxsId white = localIsWhite ? mOwnGxsId : mGxsId;
	const RsGxsId black = localIsWhite ? mGxsId : mOwnGxsId;
	QString result = "1/2-1/2";
	if (!draw) result = (localWon == localIsWhite) ? "1-0" : "0-1";
	emit ratedResult(mGameId, white, black, result);
}

void RetroChessWindow::playerTurnNotice()
{
	QLabel *opponentStatus = m_localplayer_turn == 0
	        ? m_ui->m_player2_result : m_ui->m_player1_result;
	QLabel *localStatus = m_localplayer_turn == 0
	        ? m_ui->m_player1_result : m_ui->m_player2_result;
	const bool localTurn = turn == m_localplayer_turn;

	opponentStatus->setText(tr("Opponent's turn"));
	localStatus->setText(localTurn ? tr("Your turn") : tr("Waiting for opponent"));
	opponentStatus->setStyleSheet("QLabel { font-size: 13px; color: #555; }");
	localStatus->setStyleSheet(localTurn
	        ? "QLabel { font-size: 13px; color: green; font-weight: bold; }"
	        : "QLabel { font-size: 13px; color: #777; }");
	opponentStatus->setVisible(!localTurn);
	localStatus->show();

	if (m_abortButton) {
		const bool canAbort = !bothPlayersMoved();
		m_abortButton->setEnabled(canAbort);
		m_abortButton->setToolTip(canAbort ? tr("Abort game")
		        : tr("You can only abort until both players have moved. Use Resign instead."));
	}

	if (m_whiteClock && m_blackClock && !m_timeControl.unlimited) {
		if (m_flag_finished != 0) {
			m_whiteClock->stopClock();
			m_blackClock->stopClock();
		} else if (turn == 1) {
			m_blackClock->pauseClock();
			m_whiteClock->startClock();
		} else {
			m_whiteClock->pauseClock();
			m_blackClock->startClock();
		}
	}
}

void RetroChessWindow::setTimeControl(const ChessTimeControl &tc)
{
	m_timeControl = tc;
	setupClocks();
	playerTurnNotice();
}

void RetroChessWindow::setLeaderboard(RetroChessLeaderboard *leaderboard)
{
	if (mLeaderboard == leaderboard) return;
	mLeaderboard = leaderboard;
	refreshPlayerRatings();
	// Keep the displayed rating current as games get recorded, same as the
	// leaderboard table itself.
	if (mLeaderboard)
		connect(mLeaderboard, &RetroChessLeaderboard::changed,
		        this, &RetroChessWindow::refreshPlayerRatings);
}

void RetroChessWindow::refreshPlayerRatings()
{
	if (!mLeaderboard || !m_ui) return;

	auto ratingTextFor = [this](const RsGxsId &id) -> QString {
		if (id.isNull()) return QString();
		RetroChessLeaderboard::Player p;
		if (!mLeaderboard->getPlayer(id, p)) return QString();
		return QString::number(qRound(p.rating));
	};

	// Rich hover tooltip (avatar + Rating/RD/Games + id), same as the available-players
	// list. Left at the plain-name tooltip initAccessories() already set for a legacy
	// (non-GXS) identity, which has no leaderboard entry to show.
	auto applyTooltip = [this](QLabel *label, const RsGxsId &id) {
		if (id.isNull()) return;
		RetroChessLeaderboard::Player p;
		if (!mLeaderboard->getPlayer(id, p))
			p = RetroChessLeaderboard::Player(); // not yet rated: show the 1500/350/0 defaults
		QPixmap avatar;
		AvatarDefs::getAvatarFromGxsId(id, avatar);
		label->setToolTip(RetroChessLeaderboard::playerTooltipHtml(
		        label->property("chessFullName").toString(),
		        QString::fromStdString(id.toStdString()), avatar, p));
	};

	m_ui->m_player1_name->setProperty("chessRatingText", ratingTextFor(mPlayer1GxsId));
	m_ui->m_player2_name->setProperty("chessRatingText", ratingTextFor(mPlayer2GxsId));
	updatePlayerNameLabel(m_ui->m_player1_name);
	updatePlayerNameLabel(m_ui->m_player2_name);
	applyTooltip(m_ui->m_player1_name, mPlayer1GxsId);
	applyTooltip(m_ui->m_player2_name, mPlayer2GxsId);
}

void RetroChessWindow::setupClocks()
{
	if (m_timeControl.unlimited) {
		if (m_whiteClock) m_whiteClock->hide();
		if (m_blackClock) m_blackClock->hide();
		return;
	}
	if (!m_whiteClock) {
		m_whiteClock = new ChessClockWidget(m_ui->frame_2);
		m_ui->gridLayout_3->addWidget(m_whiteClock, 5, 0, 1, 2);
		connect(m_whiteClock, &ChessClockWidget::expired, this, [this]() {
			onClockExpired(1);
		});
	}
	if (!m_blackClock) {
		m_blackClock = new ChessClockWidget(m_ui->frame);
		m_ui->gridLayout_2->addWidget(m_blackClock, 4, 0, 1, 2);
		connect(m_blackClock, &ChessClockWidget::expired, this, [this]() {
			onClockExpired(0);
		});
	}
	m_whiteClock->setTotalMs(m_timeControl.initialMs());
	m_whiteClock->setIncrementMs(m_timeControl.incrementMs());
	m_blackClock->setTotalMs(m_timeControl.initialMs());
	m_blackClock->setIncrementMs(m_timeControl.incrementMs());
	m_whiteClock->show();
	m_blackClock->show();
}

void RetroChessWindow::onClockExpired(int color)
{
	if (m_flag_finished != 0 || m_isSpectator) return;
	if (m_localplayer_turn == color) {
		sendGameAction("timeout");
		applyGameAction("timeout", false);
	}
}
