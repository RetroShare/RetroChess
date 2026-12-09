/*******************************************************************************
 * interface/rsRetroChess.h                                                    *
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
/* this is a simple class to make it easy for any part of the plugin to call its services */
// interface class for p3RetroChess service

#pragma once

#include <stdint.h>
#include <ctime>
#include <string>
#include <list>
#include <map>
#include <vector>
#include <retroshare/rstypes.h>
#include <retroshare/rschats.h>  // for ChatId
#include <retroshare/rsgxstunnel.h>

#include <QVariantMap>
#include <QString>
#include <QByteArray>

#include "gui/ChessTimeControl.h"

struct RsRetroChessGameSession
{
	RsRetroChessGameSession() = default;
	QString endpointId;
	QString localIdentityId;
	bool gxs = false;
	int localColor = 0;
	QString fen;
	uint32_t moveSequence = 0;
	int lastFromTile = -1;
	int lastToTile = -1;
	QStringList moveHistory;
	bool interrupted = false;
	QString gameId;
	ChessTimeControl timeControl;
};

struct RsRetroChessAvailablePeer
{
	RsRetroChessAvailablePeer() = default;
	RsRetroChessAvailablePeer(
	        const QString &id, bool isGxs, bool ready)
	    : endpointId(id), gxs(isGxs), tunnelReady(ready) {}
	QString endpointId;
	bool gxs = false;
	bool tunnelReady = false;
	// Presence is confirmed by a versioned chess reply, never by tunnel state alone.
	bool savedContact = false;
	QString status = "unknown";
	time_t lastSeen = 0;
	QString opponentId;
	QString opponentName;
	QString gameId;
	bool seeking = false;
	/// Time control advertised when seeking is true.
	ChessTimeControl timeControl;
	// A game of another kind this peer is playing ("backgammon"), from its
	// presence reply: opponent identity, match id, "Backgammon, 3 points".
	QString otherGame;
	QString otherOpponentId;
	QString otherGameId;
	QString otherGameDescription;
};

// Debug window (gui/RetroChessDebugDialog, Contacts tab): one entry per
// chess contact and per identity we have a tunnel, game or invitation with.
struct RsRetroChessDebugPeer
{
	RsGxsId id;
	RsGxsId ownId;                // our identity used with this peer, if known
	bool contact = false;         // in the chess contact list (presence checks)
	std::string presence;         // "available", "playing", "offline"...
	unsigned int failures = 0;    // presence probes in a row without answer
	bool dormant = false;         // too many failures: checked rarely
	bool yielding = false;        // waiting for the peer to open the tunnel
	int64_t lastSeenAgo = -1;     // seconds, -1: never
	int64_t nextProbeIn = 0;      // seconds
	int64_t replyDueIn = 0;       // seconds until the current probe times out
	RsGxsTunnelId tunnel;
	std::string tunnelRole;       // "active", "pending", "probe"
	std::string activity;         // "game, invite sent"...
};

class RsRetroChess ;
extern RsRetroChess *rsRetroChess;
 
static const uint32_t CONFIG_TYPE_RetroChess_PLUGIN 		= 0xe001 ;

class RsRetroChess
{
	public:

    virtual void player_leave(std::string peer_id) = 0;
    virtual void qvm_msg_peer(RsPeerId peerID, QVariantMap data) = 0;
	virtual void str_msg_peer(RsPeerId peerID, QString strdata) = 0;
	virtual void raw_msg_peer(RsPeerId peerID, std::string msg) = 0;
	virtual bool hasInviteFrom(RsPeerId peerID) = 0;
	virtual bool hasInviteTo(RsPeerId peerID) = 0;
	virtual void acceptedInvite(RsPeerId peerID) = 0;
	virtual void clearInvite(RsPeerId peerID) = 0;
	virtual void gotInvite(RsPeerId peerID) = 0;
	virtual void sendInvite(RsPeerId peerID) = 0;

	// New GXSID & Tunneling methods
	virtual void player_leave_gxs(const RsGxsId &gxs_id) = 0;
	virtual void requestGxsTunnel(const RsGxsId &gxsId) = 0;
	virtual void sendGxsInvite(const RsGxsId &gxsId) = 0;
	virtual bool sendInviteToGxs(const RsGxsId &gxsId, bool joinOpenGame = false) = 0;
	virtual bool isJoinRequestFromGxs(const RsGxsId &gxsId) = 0;
	virtual bool hasInviteToGxs(const RsGxsId &gxsId) = 0;
	virtual bool cancelInviteToGxs(const RsGxsId &gxsId) = 0;
	//virtual void addChessFriend(const RsGxsId &gxsId) = 0;
	virtual void acceptedInviteGxs(const RsGxsId &gxsId) = 0;
	virtual bool rejectedInviteGxs(const RsGxsId &gxsId) = 0;
	virtual void clearInviteGxs(const RsGxsId &gxsId) = 0;
	virtual bool hasInviteFromGxs(const RsGxsId &gxsId) = 0;
	virtual QString gameIdForPeer(const RsGxsId &gxsId) = 0;
	virtual void startNewGameIdForPeer(const RsGxsId &gxsId) = 0;
	virtual RsGxsId ownGxsIdForPeer(const RsGxsId &gxsId) = 0;
	virtual bool sendRematchGxs(const RsGxsId &gxsId, int localColor) = 0;
	virtual bool sendGameActionGxs(const RsGxsId &gxsId, const std::string &action) = 0;
	virtual void registerGameSession(const RsRetroChessGameSession &session) = 0;
	virtual void updateGameSession(
	        const QString &endpointId, const QString &fen,
	        uint32_t moveSequence, int lastFromTile = -1, int lastToTile = -1,
	        const QStringList &moveHistory = QStringList()) = 0;
	virtual void unregisterGameSession(const QString &endpointId) = 0;
	virtual std::vector<RsRetroChessGameSession> gameSessions() = 0;
	virtual std::vector<RsRetroChessAvailablePeer> availableChessPeers() = 0;
	virtual bool addChessContact(const RsGxsId &id) = 0;
	virtual void removeChessContact(const RsGxsId &id) = 0;
	// Forget the presence backoff and re-check every chess contact soon
	// ("Check now" button). Contacts are only dialed while turtle is up.
	virtual void recheckChessContacts() {}
	virtual std::list<RsGxsId> chessIdentities() = 0;
	virtual RsGxsId preferredChessIdentity() = 0;
	virtual void setChessIdentities(const std::list<RsGxsId> &ids, const RsGxsId &preferred) = 0;
	virtual bool chessBusy() = 0;
	virtual void setChessBusy(bool busy) = 0;
	// A game of another kind is being played ("backgammon"; empty: none).
	// Presence replies then say "playing" and carry it in other_* fields,
	// which older versions ignore, never as a chess opponent or game id (no
	// chess game to watch). Not saved.
	virtual void setOtherGame(const QString &game, const QString &opponentId,
	                          const QString &gameId, const QString &description) = 0;

	// Send invite via an *existing* distant chat tunnel (the right approach for distant chat)
	virtual bool sendInvite_chat(const ChatId &chatId) = 0;

	// Leaderboard data exchange over GXS tunnels
	virtual bool sendLeaderboardDataGxs(const RsGxsId &gxsId, const QByteArray &data) = 0;
	virtual void broadcastLeaderboardDataGxs(const QByteArray &data) = 0;
	virtual std::vector<RsGxsId> activeGxsTunnels() = 0;

	// Spectator / Live Chess Watching over GXS tunnels
	virtual bool sendWatchRequestGxs(const RsGxsId &hostPlayerId, const QString &gameKey) = 0;
	virtual void sendWatchLeaveGxs(const RsGxsId &hostPlayerId, const QString &gameKey) = 0;
	// Connected spectators hosted locally for the game against this opponent.
	virtual std::vector<RsGxsId> gameSpectators(const RsGxsId &opponent)
	{ (void)opponent; return {}; }

	virtual ChessTimeControl timeControlForPeer(const RsGxsId &gxsId) { (void)gxsId; return ChessTimeControl{}; }
	virtual void setLobbySeek(bool active, const ChessTimeControl &tc, int side = 2) = 0;
	virtual int gameSideForPeer(const RsGxsId &id, int fallback) { (void)id; return fallback; }
	virtual void setTimeControlForPeer(const RsGxsId &gxsId, const ChessTimeControl &tc) { (void)gxsId; (void)tc; }

	// Tunnel debug tracing: logs every tunnel request, status change, close
	// and packet to stderr and <account dir>/retrochess_tunnels.log.
	// Chess activity log (retrochess_activity.log): see services/RetroChessTunnelDebug.h.
	virtual void setTunnelDebugEnabled(bool enabled) { (void)enabled; }
	virtual bool tunnelDebugEnabled() { return false; }
	// Core statistics for tunnels currently tracked by RetroChess. Shared tunnels
	// include traffic from other clients; byte totals include tunnel management.
	virtual bool tunnelTraffic(std::vector<RsGxsTunnelService::GxsTunnelInfo> &infos)
	{ infos.clear(); return false; }
	// Snapshot for the debug window: contacts, games and invitations per peer,
	// and what RetroChess uses each of its tunnels for.
	virtual bool debugPeers(std::vector<RsRetroChessDebugPeer> &peers,
	                        std::map<RsGxsTunnelId, std::string> &tunnelRoles)
	{ peers.clear(); tunnelRoles.clear(); return false; }
};


