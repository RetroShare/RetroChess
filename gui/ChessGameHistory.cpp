/*******************************************************************************
 * gui/ChessGameHistory.cpp                                                   *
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

#include "ChessGameHistory.h"

#include "gui/settings/rsharesettings.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <retroshare/rsinit.h>

namespace
{
struct EndReasonEntry { ChessEndReason::Code code; const char *id; const char *text; };

// The texts are in the RetroChessWindow context, where they were first used.
const EndReasonEntry END_REASONS[] = {
	{ChessEndReason::Checkmate, "checkmate", QT_TRANSLATE_NOOP("RetroChessWindow", "by checkmate")},
	{ChessEndReason::Resignation, "resignation", QT_TRANSLATE_NOOP("RetroChessWindow", "Resignation")},
	{ChessEndReason::Timeout, "timeout", QT_TRANSLATE_NOOP("RetroChessWindow", "on time")},
	{ChessEndReason::OpponentLeft, "opponent_left", QT_TRANSLATE_NOOP("RetroChessWindow", "Opponent left the game")},
	{ChessEndReason::LocalLeft, "local_left", QT_TRANSLATE_NOOP("RetroChessWindow", "You left the game")},
	{ChessEndReason::OpponentAborted, "opponent_aborted", QT_TRANSLATE_NOOP("RetroChessWindow", "Opponent aborted")},
	{ChessEndReason::Aborted, "aborted", QT_TRANSLATE_NOOP("RetroChessWindow", "Game aborted")},
	{ChessEndReason::ClosedEarly, "closed_early", QT_TRANSLATE_NOOP("RetroChessWindow", "Game window closed before completion")},
	{ChessEndReason::OpponentDisconnected, "opponent_disconnected", QT_TRANSLATE_NOOP("RetroChessWindow", "Opponent lost the connection")},
	{ChessEndReason::LocalDisconnected, "local_disconnected", QT_TRANSLATE_NOOP("RetroChessWindow", "You lost the connection")},
	{ChessEndReason::UnconfirmedClaim, "unconfirmed_claim", QT_TRANSLATE_NOOP("RetroChessWindow", "Your opponent claimed the win, but this could not be confirmed. The game is not rated.")},
	{ChessEndReason::OutOfSync, "out_of_sync", nullptr}, // the saved text has the details
	{ChessEndReason::Stalemate, "stalemate", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw by stalemate")},
	{ChessEndReason::ThreefoldRepetition, "threefold_repetition", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw by threefold repetition")},
	{ChessEndReason::FivefoldRepetition, "fivefold_repetition", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw by fivefold repetition")},
	{ChessEndReason::FiftyMoveRule, "fifty_move_rule", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw by the 50-move rule")},
	{ChessEndReason::SeventyFiveMoveRule, "seventy_five_move_rule", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw by the 75-move rule")},
	{ChessEndReason::DeadPosition, "dead_position", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw by dead position")},
	{ChessEndReason::Agreement, "agreement", QT_TRANSLATE_NOOP("RetroChessWindow", "Draw agreed")}
};

const char *HISTORY_KEY = "GameHistory";
const int MAX_SAVED_GAMES = 500;

QString historyFilePath()
{
	const std::string accDir = RsAccounts::AccountDirectory();
	if (accDir.empty()) {
		return QString();
	}
	return QString::fromUtf8(accDir.c_str()) + "/retrochess_history.json";
}

QJsonArray stringsToJson(const QStringList &values)
{
	QJsonArray result;
	for (const QString &value : values) result.append(value);
	return result;
}

QStringList stringsFromJson(const QJsonArray &values)
{
	QStringList result;
	for (const QJsonValue &value : values) result.append(value.toString());
	return result;
}

QJsonObject toJson(const ChessGameRecord &game)
{
	QJsonObject object;
	object["id"] = game.id;
	object["started"] = game.startedAt.toString(Qt::ISODateWithMs);
	object["ended"] = game.endedAt.toString(Qt::ISODateWithMs);
	object["white"] = game.whitePlayer;
	object["black"] = game.blackPlayer;
	object["whiteGxsId"] = game.whiteGxsId;
	object["blackGxsId"] = game.blackGxsId;
	object["whitePeerId"] = game.whitePeerId;
	object["blackPeerId"] = game.blackPeerId;
	object["result"] = game.result;
	object["reason"] = game.reason;
	if (game.reasonCode != ChessEndReason::Unknown)
		object["reasonCode"] = ChessEndReason::id(game.reasonCode);
	object["moves"] = stringsToJson(game.moves);
	object["positions"] = stringsToJson(game.positions);
	return object;
}

ChessGameRecord fromJson(const QJsonObject &object)
{
	ChessGameRecord game;
	game.id = object["id"].toString();
	game.startedAt = QDateTime::fromString(object["started"].toString(), Qt::ISODateWithMs);
	if (!game.startedAt.isValid())
		game.startedAt = QDateTime::fromString(object["started"].toString(), Qt::ISODate);
	if (!game.startedAt.isValid())
		game.startedAt = QDateTime::fromString(object["started"].toString());
	game.endedAt = QDateTime::fromString(object["ended"].toString(), Qt::ISODateWithMs);
	if (!game.endedAt.isValid())
		game.endedAt = QDateTime::fromString(object["ended"].toString(), Qt::ISODate);
	if (!game.endedAt.isValid())
		game.endedAt = QDateTime::fromString(object["ended"].toString());
	game.whitePlayer = object["white"].toString();
	game.blackPlayer = object["black"].toString();
	game.whiteGxsId = object["whiteGxsId"].toString();
	game.blackGxsId = object["blackGxsId"].toString();
	game.whitePeerId = object["whitePeerId"].toString();
	game.blackPeerId = object["blackPeerId"].toString();
	game.result = object["result"].toString();
	game.reason = object["reason"].toString();
	game.reasonCode = ChessEndReason::fromId(object["reasonCode"].toString());
	if (game.reasonCode == ChessEndReason::Unknown)
		game.reasonCode = ChessEndReason::fromText(game.reason);
	game.moves = stringsFromJson(object["moves"].toArray());
	game.positions = stringsFromJson(object["positions"].toArray());
	return game;
}

QVector<ChessGameRecord> parseGamesJson(const QJsonDocument &document)
{
	QVector<ChessGameRecord> result;
	QJsonArray array;
	if (document.isArray()) {
		array = document.array();
	} else if (document.isObject()) {
		array = document.object().value("games").toArray();
	} else {
		return result;
	}

	for (const QJsonValue &value : array) {
		if (!value.isObject()) continue;
		ChessGameRecord game = fromJson(value.toObject());
		if (!game.id.isEmpty() && !game.positions.isEmpty()) result.append(game);
	}
	return result;
}

// In-memory copy of the history. games() used to read and parse the whole
// file (up to 500 games with every position) on each call, and it is called
// from the leaderboard for every player name lookup. GUI thread only.
struct HistoryCache {
	bool valid = false;
	QString path;
	qint64 size = -1;
	QDateTime modified;
	QVector<ChessGameRecord> games;
	quint64 revision = 0;
};

HistoryCache &cache()
{
	static HistoryCache instance;
	return instance;
}

void setCache(const QString &path, const QVector<ChessGameRecord> &games)
{
	HistoryCache &c = cache();
	c.path = path;
	c.games = games;
	c.valid = true;
	const QFileInfo info(path);
	c.size = info.exists() ? info.size() : -1;
	c.modified = info.exists() ? info.lastModified() : QDateTime();
	++c.revision;
}

bool cacheIsCurrent(const QString &path)
{
	const HistoryCache &c = cache();
	if (!c.valid || c.path != path) return false;
	const QFileInfo info(path);
	if (!info.exists()) return c.size < 0;
	return info.size() == c.size && info.lastModified() == c.modified;
}

bool saveGames(const QVector<ChessGameRecord> &games)
{
	QJsonArray array;
	for (const ChessGameRecord &game : games) array.append(toJson(game));

	const QString filePath = historyFilePath();
	if (!filePath.isEmpty()) {
		QJsonObject root;
		root["version"] = 1;
		root["games"] = array;

		QSaveFile saveFile(filePath);
		if (saveFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			// Compact: the file is only read by this plugin, and indentation
			// made it (and every save) considerably larger.
			saveFile.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
			if (saveFile.commit()) {
				setCache(filePath, games);
				return true;
			}
			saveFile.cancelWriting();
		}
	}

	// Fallback to Settings if account directory is unavailable
	Settings->setValueToGroup(
	        "RetroChess", HISTORY_KEY,
	        QJsonDocument(array).toJson(QJsonDocument::Compact));
	Settings->sync();
	cache().valid = false;   // served from Settings: re-read next time
	++cache().revision;
	return true;
}
}

quint64 ChessGameHistory::revision()
{
	return cache().revision;
}

QString ChessEndReason::id(Code code)
{
	for (const EndReasonEntry &entry : END_REASONS)
		if (entry.code == code) return QString::fromLatin1(entry.id);
	return QString();
}

ChessEndReason::Code ChessEndReason::fromId(const QString &id)
{
	for (const EndReasonEntry &entry : END_REASONS)
		if (id == QLatin1String(entry.id)) return entry.code;
	return Unknown;
}

QString ChessEndReason::text(Code code)
{
	for (const EndReasonEntry &entry : END_REASONS)
		if (entry.code == code && entry.text)
			return QCoreApplication::translate("RetroChessWindow", entry.text);
	return QString();
}

ChessEndReason::Code ChessEndReason::fromText(const QString &reason)
{
	if (reason.isEmpty()) return Unknown;
	for (const EndReasonEntry &entry : END_REASONS)
		if (entry.text && (reason == QLatin1String(entry.text)
		        || reason == QCoreApplication::translate("RetroChessWindow", entry.text)))
			return entry.code;
	// An agreed draw used to be saved as just "Draw".
	if (reason == QLatin1String("Draw")
	        || reason == QCoreApplication::translate("RetroChessWindow", "Draw"))
		return Agreement;
	return Unknown;
}

QString ChessGameRecord::reasonText() const
{
	const QString translated = ChessEndReason::text(reasonCode);
	return translated.isEmpty() ? reason : translated;
}

QVector<ChessGameRecord> ChessGameHistory::games()
{
	const QString filePath = historyFilePath();
	if (!filePath.isEmpty() && cacheIsCurrent(filePath)) return cache().games;
	if (!filePath.isEmpty() && QFile::exists(filePath)) {
		QFile file(filePath);
		if (file.open(QIODevice::ReadOnly)) {
			const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
			const QVector<ChessGameRecord> parsed = parseGamesJson(document);
			file.close();
			setCache(filePath, parsed);
			return parsed;
		}
	}

	// Check legacy data in Settings
	const QByteArray encoded = Settings->valueFromGroup(
	        "RetroChess", HISTORY_KEY, QByteArray()).toByteArray();
	if (!encoded.isEmpty()) {
		const QJsonDocument document = QJsonDocument::fromJson(encoded);
		const QVector<ChessGameRecord> migrated = parseGamesJson(document);
		if (!migrated.isEmpty()) {
			if (!filePath.isEmpty()) {
				saveGames(migrated);
				Settings->remove(QString("RetroChess/%1").arg(HISTORY_KEY));
				Settings->sync();
			}
			return migrated;
		}
	}

	// No history yet: remember that too, so later calls do not re-read Settings.
	if (!filePath.isEmpty() && !QFile::exists(filePath)) setCache(filePath, {});
	return {};
}

bool ChessGameHistory::addGame(const ChessGameRecord &value)
{
	ChessGameRecord game = value;
	if (game.id.isEmpty())
		game.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	QVector<ChessGameRecord> all = games();
	all.prepend(game);
	while (all.size() > MAX_SAVED_GAMES) all.removeLast();
	return saveGames(all);
}

bool ChessGameHistory::removeGames(const QStringList &ids)
{
	if (ids.isEmpty()) return false;
	const QSet<QString> idSet(ids.begin(), ids.end());
	QVector<ChessGameRecord> all = games();
	const int oldSize = all.size();
	all.erase(std::remove_if(all.begin(), all.end(),
	        [&idSet](const ChessGameRecord &game) { return idSet.contains(game.id); }),
	        all.end());
	if (all.size() != oldSize)
		return saveGames(all);
	return false;
}

bool ChessGameHistory::removeGame(const QString &id)
{
	return removeGames(QStringList{id});
}

QString ChessGameHistory::toPgn(const ChessGameRecord &game)
{
	QString pgn = QString("[Event \"RetroChess game\"]\n"
	                      "[Date \"%1\"]\n[White \"%2\"]\n"
	                      "[Black \"%3\"]\n[Result \"%4\"]\n\n")
	        .arg(game.startedAt.date().toString("yyyy.MM.dd"),
	             game.whitePlayer, game.blackPlayer, game.result);
	for (int index = 0; index < game.moves.size(); ++index) {
		if (!(index % 2)) pgn += QString::number(index / 2 + 1) + ". ";
		pgn += game.moves[index] + ' ';
	}
	return pgn + game.result + '\n';
}
