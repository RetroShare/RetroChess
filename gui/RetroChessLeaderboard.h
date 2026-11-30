/*******************************************************************************
 * gui/RetroChessLeaderboard.h                                                 *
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

#pragma once

#include <QObject>
#include <QDateTime>
#include <QMap>
#include <QSet>
#include <QString>
#include <QByteArray>
#include <QElapsedTimer>
#include <retroshare/rstypes.h>

class QTableWidget;
class QJsonObject;
class QTimer;
class QPixmap;
struct ChatMessage;

class RetroChessLeaderboard : public QObject
{
	Q_OBJECT
public:
	// Chess: Glicko-2 per game. Backgammon: the FIBS formula per match, by
	// match length (Backgammon and Long Nardy share it). Each kind has its own
	// file and its own message types, so the two never mix, and versions
	// without Backgammon drop its messages.
	enum class Kind { Chess, Backgammon };

	struct Player {
		RsGxsId id;
		QString name;
		double rating = 1500.0;
		double rd = 350.0;
		double volatility = 0.06;
		int wins = 0, draws = 0, losses = 0;
		QDateTime lastPlayed;
		// Backgammon (FIBS): the sum of the lengths of all rated matches.
		// New players' ratings move faster until it reaches 400.
		int experience = 0;
		bool fibs = false;
		int games() const { return wins + draws + losses; }
		bool provisional() const { return fibs ? experience < 400 : (games() < 10 || rd > 110.0); }
	};

	explicit RetroChessLeaderboard(QObject *parent = nullptr, Kind kind = Kind::Chess);
	Kind kind() const { return mKind; }
	~RetroChessLeaderboard() override;
	void submitResult(const QString &gameId, const RsGxsId &white,
	                  const RsGxsId &black, const QString &result);
	// Backgammon: a match to `length` points, result "1-0" (white won) or "0-1".
	void submitMatchResult(const QString &gameId, const RsGxsId &white,
	                       const RsGxsId &black, const QString &result, int length);
	void receiveResult(const RsGxsId &signer, const QString &gameId,
	                   const RsGxsId &white, const RsGxsId &black,
	                   const QString &result, qint64 finishedAt);
	void populate(QTableWidget *table) const;
	bool getPlayer(const RsGxsId &id, Player &player) const;
	// Rich HTML hover tooltip (avatar + Rating/RD/Games + identity id), shared between
	// the available-players list and the in-game player name labels.
	static QString playerTooltipHtml(
	        const QString &name, const QString &endpointId, const QPixmap &avatar,
	        const Player &player);

public slots:
	void handleTunnelData(const RsGxsId &sender, const QByteArray &data);
	void handleTunnelReady(const RsGxsId &peerId);
	void synchronizeTunnels();

signals:
	void changed();

private:
	struct Receipt {
		QString gameId, white, black, result, signer;
		qint64 finishedAt = 0;
		// Backgammon only: the match length (part of the receipt, sent and
		// saved). 0 for chess.
		int length = 0;
		// Local insertion order (saved in the leaderboard file, not sent as
		// receipt data). Used for incremental sync: a peer only asks for
		// receipts with a sequence number above the last one it got from us.
		quint64 seq = 0;
		// Peer we learned this receipt from (saved in the leaderboard file):
		// never echoed back to it by the sync.
		QString learnedFrom;
		Receipt() = default;
		Receipt(const QString &g, const QString &w, const QString &b,
		        const QString &r, const QString &s, qint64 f)
		    : gameId(g), white(w), black(b), result(r), signer(s), finishedAt(f) {}
	};
	// sender is the authenticated GXS identity of the tunnel peer the receipt
	// arrived from (null for none). Returns true when the receipt was accepted
	// into mReceipts; see the trust rules in RetroChessLeaderboard.cpp.
	bool consumeReceipt(const Receipt &receipt, const RsGxsId &sender);
	// Inserts into mReceipts and assigns the next sync sequence number.
	void storeReceipt(const QString &key, Receipt receipt, const RsGxsId &from = RsGxsId());
	void recompute();
	void recomputeFibs(const QList<Receipt> &confirmed);
	// This kind's message type, e.g. "leaderboard_receipt" or
	// "backgammon_leaderboard_receipt" for suffix "receipt".
	QString messageType(const char *suffix) const;
	QString filePath() const;
	// The receipt as sent and saved (without the local sync fields).
	QJsonObject receiptJson(const Receipt &r) const;
	Receipt receiptFromJson(const QJsonObject &o) const;
	// Receipts often arrive in bursts (a sync answer is many packets of 10
	// receipts, and every accepted receipt is gossiped on). Saving the whole
	// file and recomputing every rating for each one froze the GUI for
	// seconds. Changes are marked here and committed once per burst.
	// ratingsChanged=false: only the "already sent" set changed (save only).
	void scheduleCommit(bool ratingsChanged = true);
	void commitChanges();
	void load();
	void save() const;
	void broadcastReceipt(const Receipt &receipt, const RsGxsId &excludePeer = RsGxsId());
	// request: the peer's leaderboard_sync_req ("epoch"/"since" select an incremental answer).
	void sendSyncToPeer(const RsGxsId &peerId, const QJsonObject &request);
	void sendSyncRequest(const RsGxsId &peerId);
	QString canonicalKey(const Receipt &r) const;
	bool validResult(const QString &result) const;
	bool validLength(int length) const;

	const Kind mKind;
	QMap<QString, Receipt> mReceipts;
	// Receipts relayed by peers other than their signer. They only become part
	// of mReceipts once enough distinct peers reported them.
	QMap<QString, Receipt> mPending;
	QMap<QString, QSet<QString>> mWitnesses;
	QMap<QString, Player> mPlayers;
	QSet<QString> mGossipedReceipts;
	QTimer *mSyncTimer;
	QTimer *mCommitTimer;
	bool mSaveNeeded = false;
	bool mRecomputeNeeded = false;
	QElapsedTimer mSyncClock;
	QMap<RsGxsId, qint64> mLastSyncRequest;
	QMap<RsGxsId, qint64> mLastSyncResponse;      // any answer to a peer
	QMap<RsGxsId, qint64> mLastFullSyncResponse;  // full-history answers only

	// Incremental sync. mSyncEpoch identifies our sequence numbering. It is
	// random for a new leaderboard file and then kept (saved with the file);
	// a peer quoting another epoch gets a full sync once.
	QString mSyncEpoch;
	quint64 mNextSeq = 0;
	struct SyncCursor { QString epoch; quint64 seq = 0; };
	// Per peer: the last epoch/sequence we received from its sync answers (saved).
	QMap<RsGxsId, SyncCursor> mSyncCursors;
};
