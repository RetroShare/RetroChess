/*******************************************************************************
 * gui/ChessGameHistory.h                                                     *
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

#ifndef CHESSGAMEHISTORY_H
#define CHESSGAMEHISTORY_H

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

// Why a game ended. The code is stored in the history file; the text shown
// for it is translated when it is displayed, so nothing may depend on the text.
namespace ChessEndReason
{
enum Code {
	Unknown,
	Checkmate,
	Resignation,
	Timeout,
	OpponentLeft,
	LocalLeft,
	OpponentAborted,
	Aborted,
	ClosedEarly,
	OpponentDisconnected,
	LocalDisconnected,
	UnconfirmedClaim,
	OutOfSync,
	Stalemate,
	ThreefoldRepetition,
	FivefoldRepetition,
	FiftyMoveRule,
	SeventyFiveMoveRule,
	DeadPosition,
	Agreement
};

QString id(Code code);           // for the history file, never translated
Code fromId(const QString &id);
QString text(Code code);         // translated; empty for Unknown and OutOfSync
// For games saved before the code existed: English, or the current language.
Code fromText(const QString &reason);
}

struct ChessGameRecord
{
	QString id;
	QDateTime startedAt;
	QDateTime endedAt;
	QString whitePlayer;
	QString blackPlayer;
	QString whiteGxsId;
	QString blackGxsId;
	QString whitePeerId;
	QString blackPeerId;
	QString result;
	QString reason; // text as shown when the game ended; see reasonText()
	ChessEndReason::Code reasonCode = ChessEndReason::Unknown;
	// The reason in the current language, or the saved text without a code.
	QString reasonText() const;
	QStringList moves;
	QStringList positions;
};

class ChessGameHistory
{
public:
	// Newest first. Served from an in-memory copy; the file is only parsed
	// again when it changed on disk (size or modification time).
	static QVector<ChessGameRecord> games();
	// Increases whenever the content returned by games() may have changed.
	// Lets callers rebuild data derived from the history only when needed.
	static quint64 revision();
	static bool addGame(const ChessGameRecord &game);
	static bool removeGame(const QString &id);
	static bool removeGames(const QStringList &ids);
	static QString toPgn(const ChessGameRecord &game);
};

#endif // CHESSGAMEHISTORY_H
